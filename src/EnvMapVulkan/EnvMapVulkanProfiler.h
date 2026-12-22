#pragma once

#include "RHI/RHIDevice.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>


/**
 * Frame profiler of SceneEnvMapVulkan: what the GPU does in a frame, pass by pass, and how long it takes.
 *
 * The renderer marks the parts of its frame with scopes (BeginScope / EndScope, nested): "Sun Shadows" with a scope per
 * cascade, "Scene" with "Opaque Meshes", "Water Surface" and so on. For each scope the GPU measures its time (an RHI timer
 * query), and the CPU counts what was recorded in it: draw calls, triangles and render passes (CountDraw,
 * CountRenderPass). A top-level scope also gets the GPU's pipeline statistics (RHI::PipelineStatisticsQuery, where the GPU
 * has them): vertices, vertex and fragment shader invocations, primitives that reached the rasterizer. A scope is also a
 * marker of the command list (RenderDoc, the validation layer's messages).
 *
 * The GPU runs the frame after it was recorded, so its results are read a few frames later, without waiting (the
 * queries are polled; FrameSlots, more than the frames in flight): the panel shows the last finished frame. Each slot has
 * its own queries and its own record of the scopes.
 *
 * Rules: a top-level scope begins and ends outside a render pass (a pipeline statistics query can't span one partially),
 * and every scope ends in the command list it began in.
 */
class EnvMapVulkanProfiler
{
public:
	// Pipeline statistics of a top-level scope, in the order Vulkan writes them (see StatisticFlags)
	enum Statistic
	{
		InputVertices = 0,       // vertices read by the input assembler
		InputPrimitives,         // primitives (triangles, lines) assembled
		VertexShaderInvocations,
		ClippingInvocations,     // primitives that reached the clipping stage
		ClippingPrimitives,      // primitives that left it (after culling and clipping): what was rasterized
		FragmentShaderInvocations,
		StatisticCount
	};

	struct ScopeResult
	{
		std::string Name;
		const char* Description = nullptr; // what the pass does (the panel's tooltip)
		int Depth = 0;                     // 0: top level
		double GpuMs = 0.0;                // this frame's
		double SmoothedGpuMs = 0.0;        // averaged over the last frames (steadier to read)
		uint32_t Draws = 0;                // draw calls recorded in it (with its children)
		uint64_t Triangles = 0;
		uint32_t RenderPasses = 0;
		uint32_t TargetWidth = 0;          // the size of its last render pass's target (0: none)
		uint32_t TargetHeight = 0;
		bool HasStatistics = false;
		std::array<uint64_t, StatisticCount> Statistics{};
	};

	struct FrameResults
	{
		uint64_t FrameNumber = 0;
		bool Valid = false;          // timestamps are supported and this frame's were read
		double GpuMs = 0.0;          // from the first timestamp to the last
		double SmoothedGpuMs = 0.0;
		uint32_t Draws = 0;          // in the whole frame
		uint64_t Triangles = 0;
		uint32_t RenderPasses = 0;
		std::vector<ScopeResult> Scopes; // in recording order (a parent before its children)
	};

	static constexpr uint32_t HistorySize = 240;

	static void Init();
	static void Shutdown();

	// The start and the end of a frame's recording (the first and last command of the frame's command list; outside
	// render passes). BeginFrame reads the results of the frame that last used the next slot, then starts it again.
	static void BeginFrame(RHI::CommandList* commandList);
	static void EndFrame(RHI::CommandList* commandList);

	// statistics: false for a top-level scope whose draws aren't counted (the window's user interface)
	static void BeginScope(RHI::CommandList* commandList, const std::string& name, const char* description = nullptr, bool statistics = true);
	static void EndScope(RHI::CommandList* commandList);

	// Counted in the innermost open scope (and its parents)
	static void CountDraw(uint64_t triangles);
	static void CountRenderPass(uint32_t width, uint32_t height);

	static const FrameResults& GetResults() { return s_Results; }

	// CPU: the time between frames (what the frame rate is made of: recording, the GPU's work, waiting, the UI)
	static double GetCpuFrameMs() { return s_CpuFrameMs; }
	static double GetSmoothedCpuFrameMs() { return s_SmoothedCpuFrameMs; }
	static double GetFps() { return s_SmoothedCpuFrameMs > 0.0 ? 1000.0 / s_SmoothedCpuFrameMs : 0.0; }
	// The last HistorySize frames, oldest first (ms)
	static const std::array<float, HistorySize>& GetCpuHistory() { return s_CpuHistory; }
	static const std::array<float, HistorySize>& GetGpuHistory() { return s_GpuHistory; }
	static uint32_t GetHistoryOffset() { return s_HistoryOffset; } // where the oldest value is

	static bool IsSupported() { return s_TimestampsSupported; }
	static bool AreStatisticsSupported() { return s_StatisticsSupported; }

	// A scope that ends at the end of the C++ block it is declared in
	class Scope
	{
	public:
		Scope(RHI::CommandList* commandList, const std::string& name, const char* description = nullptr, bool statistics = true)
			: m_CommandList(commandList)
		{
			BeginScope(commandList, name, description, statistics);
		}
		~Scope() { EndScope(m_CommandList); }
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;

	private:
		RHI::CommandList* m_CommandList;
	};

private:
	// A scope as recorded (its queries are read when the frame is finished)
	struct RecordedScope
	{
		std::string Name;
		const char* Description = nullptr;
		int Depth = 0;
		int Parent = -1;
		int TimerQuery = -1;        // of the slot's timer queries (-1: none)
		int StatisticsQuery = -1;   // of the slot's pipeline statistics queries (top level only, while there are free ones)
		uint32_t Draws = 0;
		uint64_t Triangles = 0;
		uint32_t RenderPasses = 0;
		uint32_t TargetWidth = 0;
		uint32_t TargetHeight = 0;
	};

	struct FrameSlot
	{
		RHI::TimerQueryHandle FrameTimer;                         // the whole frame
		std::vector<RHI::TimerQueryHandle> Timers;                // made as more are needed, kept
		std::vector<RHI::PipelineStatisticsQueryHandle> Statistics;
		std::vector<RecordedScope> Scopes;
		uint32_t TimersUsed = 0;
		uint32_t StatisticsUsed = 0;
		uint64_t FrameNumber = 0;
		bool Recorded = false; // holds a recorded frame whose results weren't read yet
	};

	static void ReadSlot(FrameSlot& slot);
	static double Smooth(const std::string& key, double value);

	static constexpr uint32_t FrameSlots = 4;            // a slot's frame is done when the slot comes around (frames in flight: at most 2)
	static constexpr uint32_t MaxTimers = 256;           // per frame: one per scope
	static constexpr uint32_t MaxStatisticsQueries = 32; // per frame: one per top-level scope

	static inline std::vector<FrameSlot> s_Slots;      // FrameSlots, used in turn
	static inline FrameSlot* s_Recording = nullptr;   // the slot of the frame being recorded
	static inline std::vector<int> s_OpenScopes;      // indices into s_Recording->Scopes, innermost last
	static inline uint64_t s_FrameNumber = 0;
	static inline bool s_TimestampsSupported = false;
	static inline bool s_StatisticsSupported = false;

	static FrameResults s_Results;
	static inline std::unordered_map<std::string, double> s_Smoothed;

	static inline std::chrono::steady_clock::time_point s_LastFrameStart;
	static inline bool s_HasLastFrameStart = false;
	static inline double s_CpuFrameMs = 0.0;
	static inline double s_SmoothedCpuFrameMs = 0.0;
	static inline std::array<float, HistorySize> s_CpuHistory{};
	static inline std::array<float, HistorySize> s_GpuHistory{};
	static inline uint32_t s_HistoryOffset = 0;
};
