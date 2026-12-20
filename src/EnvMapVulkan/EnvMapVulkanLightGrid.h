#pragma once

#include "H2M/Platform/Vulkan/VulkanComputePipelineH2M.h"
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include <vulkan/vulkan.h>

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
 * Owns: the grid's buffer (device local), the compute pipeline and its descriptor set.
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

	// lightsBuffer: the Lights uniform buffer of the per-frame set (binding 5), which the grid is built from
	void Create(const VkDescriptorBufferInfo& lightsBuffer);
	void Destroy();

	VkDescriptorBufferInfo GetDescriptorInfo() const { return RHI::Vulkan::GetDescriptorInfo(m_Buffer.Get()); }
	RHI::Buffer* GetBuffer() const { return m_Buffer.Get(); }

	// The grid's camera into SceneData's LightGridView and LightGridParams: false (and the grid off, w = 0) for a camera
	// that isn't a perspective one (an orthographic map's: its pixels loop over all the lights)
	static bool GetParams(const glm::mat4& view, const glm::mat4& projection, glm::mat4& gridView, glm::vec4& gridParams);

	// Builds the grid for the camera, outside a render pass; nothing for a camera without a grid (GetParams). The barriers:
	// after the last frame's reads, before this frame's fragment shaders
	void Record(VkCommandBuffer commandBuffer, const glm::mat4& view, const glm::mat4& projection);

private:
	struct Push
	{
		glm::mat4 View;
		glm::vec4 Params; // the projection's [0][0] and [1][1], the near and the far plane
	};

	RHI::BufferHandle m_Buffer;
	H2M::RefH2M<H2M::VulkanComputePipelineH2M> m_Pipeline;
	H2M::VulkanShaderH2M::ShaderMaterialDescriptorSet m_Set;
};
