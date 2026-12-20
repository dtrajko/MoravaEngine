#pragma once

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <cstdint>


// The glass values of a draw: the fragment push constants of Glass_Static.glsl (block GlassMaterial, at offset 64, after
// the vertex stage's transform). Filled from the mesh's material (EnvMapVulkanMaterial, Surface = Glass).
struct GlassPushConstants
{
	glm::vec3 TintColor = glm::vec3(1.0f);
	float IOR = 1.5f;
	float Roughness = 0.0f;
	float Thickness = 0.2f;
	float AlbedoTexToggle = 0.0f;
	float NormalTexToggle = 0.0f;
	float RoughnessTexToggle = 0.0f;
	float TilingFactor = 1.0f;
	float EmissiveTexToggle = 0.0f;
	float EmissiveIntensity = 1.0f;
	float MetalRoughPacked = 0.0f;
	float SceneCopyLevels = 1.0f;
	float Solid = 1.0f;
};
static_assert(sizeof(GlassPushConstants) == 60, "GlassPushConstants must match the GlassMaterial block in Glass_Static.glsl");

/**
 * Glass (SceneEnvMapVulkan): what the renderer needs to draw meshes whose material is glass (Glass_Static.glsl), in a
 * scene pass (EnvMapVulkanScenePass: the main view's, a render texture's view; each has its own).
 *
 * Glass shows what's behind it, bent and blurred, so it reads a copy of the scene: after the opaque meshes and the water
 * are drawn, the scene pass pauses, its color and depth are copied (CopyScene: the color with a chain of smaller mip
 * levels, which rough glass samples for its blur), and the pass continues for the glass (sorted back to front by the
 * renderer) and what comes after it. A shader can't read the image it is drawing into, hence the copy.
 *
 * Owns: the glass pipeline (depth test and write, no culling, blended by its alpha), the copies (sampled between command
 * lists: ShaderResource) and their set (set 2 of Glass_Static.glsl).
 */
class EnvMapVulkanGlass
{
public:
	static constexpr uint32_t SceneCopySet = 2;
	static constexpr uint32_t MaxCopyLevels = 8; // the blur needs about 7 (rough glass reads up to level 6)

	// target: the scene pass's formats; the copies at width x height
	bool Create(const RHI::FramebufferInfo& target, uint32_t width, uint32_t height);
	void Destroy();
	// The copies follow the scene's size (the old ones are freed after the frames in flight that read them)
	void Resize(uint32_t width, uint32_t height);

	// Outside a render pass: the scene's color (then its mip chain) and depth into the copies, left sampled
	void CopyScene(RHI::CommandList* commandList, RHI::Texture* sceneColor, RHI::Texture* sceneDepth);

	RHI::GraphicsPipeline* GetPipeline() const { return m_Pipeline.Get(); }
	// Set 2: the copies (made again after a resize)
	RHI::BindingSet* GetSceneCopySet();
	uint32_t GetCopyLevels() const { return m_ColorLevels; }

private:
	RHI::GraphicsPipelineHandle m_Pipeline;
	RHI::BindingLayoutHandle m_CopyLayout;
	RHI::BindingSetHandle m_CopySet;
	RHI::TextureHandle m_Color, m_Depth;
	RHI::Format m_ColorFormat = RHI::Format::UNKNOWN, m_DepthFormat = RHI::Format::UNKNOWN;
	uint32_t m_Width = 0, m_Height = 0;
	uint32_t m_ColorLevels = 1;
};
