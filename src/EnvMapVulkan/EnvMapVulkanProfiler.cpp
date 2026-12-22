#include "EnvMapVulkanProfiler.h"


#include "Core/Application.h"
#include "Core/Log.h"

#include <algorithm>
#include <cstdio>
#include <unordered_map>


// --frame-stats: every pass's GPU time and counts added up over the frames after the warmup, logged at shutdown (what the
// Stats panel shows, for an unattended run: where a frame's time goes)
namespace
{
	struct PassTotal
	{
		std::string Name;
		int Depth = 0;
		double GpuMs = 0.0, MaxGpuMs = 0.0;
		double Draws = 0.0, Triangles = 0.0;
		double FragmentInvocations = 0.0, Rasterized = 0.0; // a top level pass's pipeline statistics
		uint64_t Frames = 0, StatisticsFrames = 0;
	};
	struct RunTotals
	{
		std::vector<PassTotal> Passes;              // in the order they first appeared
		std::unordered_map<std::string, size_t> ByPath;
		double GpuMs = 0.0, CpuMs = 0.0, Draws = 0.0, Triangles = 0.0;
		uint64_t Frames = 0;
		std::chrono::steady_clock::time_point Start = std::chrono::steady_clock::now();
	};
	RunTotals s_RunTotals;

	bool CollectingRunTotals()
	{
		const float warmup = Application::Get()->GetCommandLine().FrameStatsWarmup;
		return warmup >= 0.0f && std::chrono::duration<float>(std::chrono::steady_clock::now() - s_RunTotals.Start).count() >= warmup;
	}
}

EnvMapVulkanProfiler::FrameResults EnvMapVulkanProfiler::s_Results;

void EnvMapVulkanProfiler::Init()
{
	RHI::Device* device = RHI::GetDevice();
	s_TimestampsSupported = device->QueryFeatureSupport(RHI::Feature::TimerQueries);
	s_StatisticsSupported = device->QueryFeatureSupport(RHI::Feature::PipelineStatistics);
	s_Slots.assign(FrameSlots, FrameSlot());
	Log::GetLogger()->info("Profiler: GPU timer queries {0}, pipeline statistics {1}", s_TimestampsSupported ? "supported" : "NOT supported",
		s_StatisticsSupported ? "supported" : "NOT supported");
}

void EnvMapVulkanProfiler::Shutdown()
{
	if (s_RunTotals.Frames > 0)
	{
		const double frames = (double)s_RunTotals.Frames;
		Log::GetLogger()->info("Profiler: {0} frames: GPU {1:.2f} ms a frame on average, CPU (frame to frame) {2:.2f} ms; {3:.0f} draw calls, {4:.0f} triangles",
			s_RunTotals.Frames, s_RunTotals.GpuMs / frames, s_RunTotals.CpuMs / frames, s_RunTotals.Draws / frames, s_RunTotals.Triangles / frames);
		for (const PassTotal& pass : s_RunTotals.Passes)
		{
			const double n = (double)std::max<uint64_t>(pass.Frames, 1);
			const double statisticsFrames = (double)std::max<uint64_t>(pass.StatisticsFrames, 1);
			char statistics[128] = "";
			if (pass.StatisticsFrames > 0)
			{
				snprintf(statistics, sizeof(statistics), ", %.0f primitives rasterized, %.0f fragment shader invocations", pass.Rasterized / statisticsFrames,
					pass.FragmentInvocations / statisticsFrames);
			}
			Log::GetLogger()->info("Profiler: {0}{1}: {2:.3f} ms (at most {3:.3f}), {4:.0f} draws, {5:.0f} triangles{6}{7}", std::string(2 * pass.Depth, ' '),
				pass.Name, pass.GpuMs / n, pass.MaxGpuMs, pass.Draws / n, pass.Triangles / n, statistics,
				pass.Frames < s_RunTotals.Frames ? " (in " + std::to_string(pass.Frames) + " frames)" : std::string());
		}
	}
	s_Slots.clear(); // (the queries: freed after the frames in flight)
	s_Recording = nullptr;
	s_OpenScopes.clear();
}

double EnvMapVulkanProfiler::Smooth(const std::string& key, double value)
{
	// An exponential moving average: about the last 20 frames
	auto it = s_Smoothed.find(key);
	if (it == s_Smoothed.end())
	{
		s_Smoothed[key] = value;
		return value;
	}
	it->second += (value - it->second) * 0.05;
	return it->second;
}

// The results of the frame recorded in the slot (done on the GPU: the slot came around after more frames than are in
// flight; a query that isn't ready counts as not measured)
void EnvMapVulkanProfiler::ReadSlot(FrameSlot& slot)
{
	RHI::Device* device = RHI::GetDevice();
	auto elapsedMs = [device](RHI::TimerQuery* query) -> double
	{
		return query && device->PollTimerQuery(query) ? (double)device->GetTimerQueryTime(query) * 1000.0 : 0.0;
	};

	FrameResults results;
	results.FrameNumber = slot.FrameNumber;
	results.Valid = slot.FrameTimer && device->PollTimerQuery(slot.FrameTimer.Get());
	results.GpuMs = elapsedMs(slot.FrameTimer.Get());
	results.SmoothedGpuMs = Smooth("#frame", results.GpuMs);
	results.Scopes.reserve(slot.Scopes.size());
	std::vector<std::string> paths(slot.Scopes.size());
	for (size_t i = 0; i < slot.Scopes.size(); i++)
	{
		const RecordedScope& recorded = slot.Scopes[i];
		paths[i] = (recorded.Parent >= 0 ? paths[recorded.Parent] + "/" : std::string()) + recorded.Name;

		ScopeResult scope;
		scope.Name = recorded.Name;
		scope.Description = recorded.Description;
		scope.Depth = recorded.Depth;
		scope.GpuMs = recorded.TimerQuery >= 0 ? elapsedMs(slot.Timers[recorded.TimerQuery].Get()) : 0.0;
		scope.SmoothedGpuMs = Smooth(paths[i], scope.GpuMs);
		scope.Draws = recorded.Draws;
		scope.Triangles = recorded.Triangles;
		scope.RenderPasses = recorded.RenderPasses;
		scope.TargetWidth = recorded.TargetWidth;
		scope.TargetHeight = recorded.TargetHeight;
		RHI::PipelineStatistics statistics;
		if (recorded.StatisticsQuery >= 0 && device->PollPipelineStatisticsQuery(slot.Statistics[recorded.StatisticsQuery].Get(), statistics))
		{
			scope.HasStatistics = true;
			scope.Statistics = { statistics.InputVertices, statistics.InputPrimitives, statistics.VertexShaderInvocations, statistics.ClippingInvocations,
				statistics.ClippingPrimitives, statistics.FragmentShaderInvocations };
		}
		if (recorded.Depth == 0)
		{
			results.Draws += recorded.Draws;
			results.Triangles += recorded.Triangles;
			results.RenderPasses += recorded.RenderPasses;
		}
		results.Scopes.push_back(std::move(scope));
	}
	if (results.Valid && CollectingRunTotals())
	{
		s_RunTotals.Frames++;
		s_RunTotals.GpuMs += results.GpuMs;
		s_RunTotals.CpuMs += s_CpuFrameMs;
		s_RunTotals.Draws += results.Draws;
		s_RunTotals.Triangles += (double)results.Triangles;
		for (size_t i = 0; i < results.Scopes.size(); i++)
		{
			const ScopeResult& scope = results.Scopes[i];
			auto found = s_RunTotals.ByPath.find(paths[i]);
			if (found == s_RunTotals.ByPath.end())
			{
				found = s_RunTotals.ByPath.emplace(paths[i], s_RunTotals.Passes.size()).first;
				PassTotal pass;
				pass.Name = scope.Name;
				pass.Depth = scope.Depth;
				s_RunTotals.Passes.push_back(pass);
			}
			PassTotal& pass = s_RunTotals.Passes[found->second];
			pass.Frames++;
			pass.GpuMs += scope.GpuMs;
			pass.MaxGpuMs = std::max(pass.MaxGpuMs, scope.GpuMs);
			pass.Draws += scope.Draws;
			pass.Triangles += (double)scope.Triangles;
			if (scope.HasStatistics)
			{
				pass.StatisticsFrames++;
				pass.Rasterized += (double)scope.Statistics[ClippingPrimitives];
				pass.FragmentInvocations += (double)scope.Statistics[FragmentShaderInvocations];
			}
		}
	}
	s_Results = std::move(results);

	s_GpuHistory[(s_HistoryOffset + HistorySize - 1) % HistorySize] = (float)s_Results.GpuMs;
	slot.Recorded = false;
}

void EnvMapVulkanProfiler::BeginFrame(RHI::CommandList* commandList)
{
	// CPU frame time: from the start of the last frame's recording to this one's
	const auto now = std::chrono::steady_clock::now();
	if (s_HasLastFrameStart)
	{
		s_CpuFrameMs = std::chrono::duration<double, std::milli>(now - s_LastFrameStart).count();
		s_SmoothedCpuFrameMs = s_SmoothedCpuFrameMs > 0.0 ? s_SmoothedCpuFrameMs + (s_CpuFrameMs - s_SmoothedCpuFrameMs) * 0.05 : s_CpuFrameMs;
		s_CpuHistory[s_HistoryOffset] = (float)s_CpuFrameMs;
		s_GpuHistory[s_HistoryOffset] = s_GpuHistory[(s_HistoryOffset + HistorySize - 1) % HistorySize]; // until this frame's is read
		s_HistoryOffset = (s_HistoryOffset + 1) % HistorySize;
	}
	s_LastFrameStart = now;
	s_HasLastFrameStart = true;

	if (s_Slots.empty())
	{
		return;
	}
	FrameSlot& slot = s_Slots[s_FrameNumber % s_Slots.size()];
	if (slot.Recorded)
	{
		ReadSlot(slot);
	}

	// A new frame in the slot: its queries reset (by the CPU: the GPU is done with them)
	RHI::Device* device = RHI::GetDevice();
	for (uint32_t i = 0; i < slot.TimersUsed; i++)
	{
		device->ResetTimerQuery(slot.Timers[i].Get());
	}
	for (uint32_t i = 0; i < slot.StatisticsUsed; i++)
	{
		device->ResetPipelineStatisticsQuery(slot.Statistics[i].Get());
	}
	slot.Scopes.clear();
	slot.TimersUsed = 0;
	slot.StatisticsUsed = 0;
	slot.FrameNumber = ++s_FrameNumber;
	if (s_TimestampsSupported)
	{
		if (!slot.FrameTimer)
		{
			slot.FrameTimer = device->CreateTimerQuery();
		}
		else
		{
			device->ResetTimerQuery(slot.FrameTimer.Get());
		}
		if (slot.FrameTimer)
		{
			commandList->BeginTimerQuery(slot.FrameTimer.Get());
		}
	}
	s_Recording = &slot;
	s_OpenScopes.clear();
}

void EnvMapVulkanProfiler::EndFrame(RHI::CommandList* commandList)
{
	if (!s_Recording)
	{
		return;
	}
	while (!s_OpenScopes.empty())
	{
		Log::GetLogger()->warn("Profiler: scope '{0}' was not ended", s_Recording->Scopes[s_OpenScopes.back()].Name);
		EndScope(commandList);
	}
	if (s_Recording->FrameTimer)
	{
		commandList->EndTimerQuery(s_Recording->FrameTimer.Get());
	}
	s_Recording->Recorded = true;
	s_Recording = nullptr;
}

void EnvMapVulkanProfiler::BeginScope(RHI::CommandList* commandList, const std::string& name, const char* description, bool statistics)
{
	if (!s_Recording)
	{
		return;
	}
	FrameSlot& slot = *s_Recording;
	RHI::Device* device = RHI::GetDevice();
	RecordedScope scope;
	scope.Name = name;
	scope.Description = description;
	scope.Parent = s_OpenScopes.empty() ? -1 : s_OpenScopes.back();
	scope.Depth = (int)s_OpenScopes.size();
	commandList->BeginMarker(name.c_str());
	if (s_TimestampsSupported && slot.TimersUsed < MaxTimers)
	{
		if (slot.TimersUsed == slot.Timers.size())
		{
			slot.Timers.push_back(device->CreateTimerQuery());
		}
		if (RHI::TimerQuery* timer = slot.Timers[slot.TimersUsed].Get())
		{
			scope.TimerQuery = (int)slot.TimersUsed++;
			commandList->BeginTimerQuery(timer);
		}
	}
	if (statistics && scope.Depth == 0 && s_StatisticsSupported && slot.StatisticsUsed < MaxStatisticsQueries)
	{
		if (slot.StatisticsUsed == slot.Statistics.size())
		{
			slot.Statistics.push_back(device->CreatePipelineStatisticsQuery());
		}
		if (RHI::PipelineStatisticsQuery* query = slot.Statistics[slot.StatisticsUsed].Get())
		{
			scope.StatisticsQuery = (int)slot.StatisticsUsed++;
			commandList->BeginPipelineStatisticsQuery(query);
		}
	}
	slot.Scopes.push_back(std::move(scope));
	s_OpenScopes.push_back((int)slot.Scopes.size() - 1);
}

void EnvMapVulkanProfiler::EndScope(RHI::CommandList* commandList)
{
	if (!s_Recording || s_OpenScopes.empty())
	{
		return;
	}
	FrameSlot& slot = *s_Recording;
	const RecordedScope& scope = slot.Scopes[s_OpenScopes.back()];
	if (scope.StatisticsQuery >= 0)
	{
		commandList->EndPipelineStatisticsQuery(slot.Statistics[scope.StatisticsQuery].Get());
	}
	if (scope.TimerQuery >= 0)
	{
		commandList->EndTimerQuery(slot.Timers[scope.TimerQuery].Get());
	}
	commandList->EndMarker();
	s_OpenScopes.pop_back();
}

void EnvMapVulkanProfiler::CountDraw(uint64_t triangles)
{
	if (!s_Recording)
	{
		return;
	}
	for (int index : s_OpenScopes)
	{
		s_Recording->Scopes[index].Draws++;
		s_Recording->Scopes[index].Triangles += triangles;
	}
}

void EnvMapVulkanProfiler::CountRenderPass(uint32_t width, uint32_t height)
{
	if (!s_Recording)
	{
		return;
	}
	for (int index : s_OpenScopes)
	{
		RecordedScope& scope = s_Recording->Scopes[index];
		scope.RenderPasses++;
		scope.TargetWidth = width;
		scope.TargetHeight = height;
	}
}
