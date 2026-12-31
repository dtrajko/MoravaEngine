#pragma once

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>


/**
 * Compute work outside the frame that can take long (an environment map's cubes), given to the GPU in short parts.
 *
 * Why: the system gives the GPU's work a time limit. Windows restarts the graphics driver when the GPU doesn't answer for 2 s,
 * and the device is lost: the game ends (RHI/DeviceLost.h). What a graphics card does in a quarter of a second takes that
 * long when it is slowed to a ninth by heat or a weak power supply, as on a laptop with a GTX 1060 (2026-12-31).
 *
 * A dispatch over the layers of a square image, 8 x 8 threads a group, is cut into rectangles of thread groups. Each part is a
 * submission of its own, waited for and measured: the next one gets as much work as fits TargetMs at that speed. The first is
 * small, whatever the GPU, and a part grows at most four times over the one before. Another pipeline starts small again: a
 * sample of it can cost many times more. A shader run this way adds
 * Constants::First to its gl_GlobalInvocationID.
 */
class LongCompute
{
public:
	// The shaders' draw constants. Roughness comes first: the old OpenGL renderer sets it as the program's first uniform
	struct Constants
	{
		float Roughness = 0.0f;
		float Padding[3] = {};
		glm::ivec4 First = glm::ivec4(0); // xy = the part's first texel, z = its first layer
	};

	struct Work
	{
		RHI::ComputePipeline* Pipeline = nullptr;
		RHI::BindingSet* Set = nullptr;
		uint32_t Size = 0;            // texels along each side
		uint32_t Layers = 6;
		uint32_t SamplesPerTexel = 1; // about how much a texel costs: the measure the parts are cut by
		float Roughness = 0.0f;
	};

	struct Result
	{
		uint32_t Parts = 0;
		double TotalMs = 0.0;   // the GPU's time, with the wait for its answer
		double LongestMs = 0.0; // the longest part's
	};

	static constexpr double TargetMs = 20.0; // a hundredth of Windows' limit

	// beginPart, endPart: recorded around each part's commands (textures left in the state others expect them in)
	LongCompute(std::function<void(RHI::CommandList*)> beginPart, std::function<void(RHI::CommandList*)> endPart);

	void Run(const Work& work);
	// Short commands between two works (mips), in a part of their own
	void Record(std::function<void(RHI::CommandList*)> commands);
	// The last part done on the GPU
	Result Finish();

	// The rectangle of thread groups that comes next: whole layers, else whole rows of one, else a piece of a row; at most
	// maxGroups, at least one. next: groups done so far, moved on by it
	struct Piece
	{
		glm::uvec3 First = glm::uvec3(0);
		glm::uvec3 Count = glm::uvec3(0);
	};
	static Piece TakePiece(uint64_t& next, uint32_t groupsPerSide, uint32_t layers, uint64_t maxGroups);

	// Every group is in one piece, and in one only, for made-up sizes (logs a failure)
	static bool SelfTest();

private:
	void Submit();

	std::function<void(RHI::CommandList*)> m_BeginPart, m_EndPart;
	std::vector<std::function<void(RHI::CommandList*)>> m_Commands; // the open part's
	uint64_t m_PartSamples = 0;
	uint64_t m_Budget;                                             // samples in a part
	RHI::ComputePipeline* m_Pipeline = nullptr;                    // the one the budget is for
	Result m_Result;
};
