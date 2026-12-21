#pragma once

#include "EnvMapVulkanDebugDraw.h"

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <cstdint>


/**
 * The renderer's side of EnvMapVulkanDebugDraw: the drawing of the lists, over the editor overlay, through the RHI
 * (docs/rendering/RHI_Plan.html, R2.3b). Owns the pipeline (one for each target format), a buffer the CPU writes per frame
 * in flight (the palette and the frame's list), the persistent list's buffer (a replaced one is let go, and freed after
 * the frames that read it) and their binding sets.
 */
namespace EnvMapVulkanDebugDraw
{
	struct RecordInfo
	{
		RHI::Texture* Target = nullptr;          // the overlay's color: drawn over (loaded), left in ShaderResource
		RHI::Texture* SceneDepth = nullptr;      // the G-buffer's depth, readable (DepthRead | ShaderResource after the scene pass)
		glm::mat4 ViewProjection = glm::mat4(1.0f); // as the scene was drawn (with TAA's jitter), so the depths match
		glm::mat4 Projection = glm::mat4(1.0f);     // its depth terms turn depths into distances
		glm::vec3 CameraPosition = glm::vec3(0.0f);
		uint32_t FrameSlot = 0;
	};

	// Outside a render pass, after the overlay's: this frame's lists, in a render pass of their own. Then the frame's list
	// is cleared, and a persistent list not set for this frame is let go.
	void Record(RHI::CommandList* commandList, const RecordInfo& info);

	bool HasDrawings();
	void Shutdown();
}
