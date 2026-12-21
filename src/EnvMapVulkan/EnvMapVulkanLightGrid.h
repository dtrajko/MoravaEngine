#pragma once

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <cstdint>


/**
 * The light grid (clustered lighting) of SceneEnvMapVulkan's main view: its frustum cut into cells (LightGridX x LightGridY
 * tiles of the screen, LightGridZ slices of depth), each listing the point and spot lights that reach into it. A pixel of
 * the main view then loops over its cell's lights only (Lighting in Include/PBRCommon.glslh), so a scene can have many
 * lights (EnvMapVulkanLightsGPU::MaxPointLights, MaxSpotLights) at the cost of the few that reach each pixel.
 *
 * Record builds it each frame on the GPU (LightGrid.glsl: a thread per cell against every light), before the scene pass,
 * from the Lights buffer of the same frame. Shaders read it from set 0, binding 28 (u_LightGrid in Include/FrameSet.glslh),
 * with the camera it was built for in SceneData (LightGridView, LightGridParams, see FillSceneData). Passes of another
 * camera (the water's reflection, render textures' views) and the light of probes and rays (Include/ShadeSurface.glslh)
 * loop over all the lights.
 *
 * Owns: the grid's buffer (device local), the compute pipeline and its binding set (through the RHI:
 * docs/rendering/RHI_Plan.html, R4.1).
 */
class EnvMapVulkanLightGrid
{
public:
	// As in Include/Lights.glslh
	static constexpr uint32_t GridX = 24;
	static constexpr uint32_t GridY = 14;
	static constexpr uint32_t GridZ = 32;
	static constexpr uint32_t Stride = 64; // numbers per cell: a header and up to 63 lights
	static constexpr uint32_t CellCount = GridX * GridY * GridZ;

	// After EnvMapVulkanBindings::Declare. lightsBuffer: the Lights constant buffer of the per-frame set (binding 5), which the grid is built from
	void Create(RHI::Buffer* lightsBuffer);
	void Destroy();

	RHI::Buffer* GetBuffer() const { return m_Buffer.Get(); }

	// The grid's camera into SceneData's LightGridView and LightGridParams: false (and the grid off, w = 0) for a camera
	// that isn't a perspective one (an orthographic map's: its pixels loop over all the lights)
	static bool GetParams(const glm::mat4& view, const glm::mat4& projection, glm::mat4& gridView, glm::vec4& gridParams);

	// Builds the grid for the camera, outside a render pass; nothing for a camera without a grid (GetParams). Left
	// in ShaderResource, for this frame's passes
	void Record(RHI::CommandList* commandList, const glm::mat4& view, const glm::mat4& projection);

private:
	struct Push
	{
		glm::mat4 View;
		glm::vec4 Params; // the projection's [0][0] and [1][1], the near and the far plane
	};

	RHI::BufferHandle m_Buffer;
	RHI::ComputePipelineHandle m_Pipeline;
	RHI::BindingSetHandle m_Set;
};
