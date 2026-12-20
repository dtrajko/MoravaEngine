#pragma once

#include "H2M/Core/RefH2M.h"
#include "H2M/Renderer/FramebufferH2M.h"
#include "H2M/Renderer/PipelineH2M.h"
#include "RHI/RHIDevice.h"

#include <vulkan/vulkan.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>


/**
 * G-buffer (SceneEnvMapVulkan): per-pixel surface data written by a prepass before the scene pass (Phase A of
 * docs/rendering/SSAO_GI_RayTracing_Guide.html). SSAO, the probes' debug views and later the ray-traced effects read it,
 * and the scene pass tests against its depth (EQUAL), so the PBR shader runs once per pixel.
 *
 * The prepass is an RHI render pass (docs/rendering/RHI_Plan.html, R3.3a) into:
 *   0  normal + roughness  RGBA16F  xyz = world-space shading normal (after the normal map), w = roughness; cleared to 0
 *                                   (a zero normal: no mesh, the sky)
 *   1  motion              RG16F    screen-space motion in UV units, this frame's position minus the previous one's
 *   depth                  the scene framebuffer's depth texture, cleared to 1
 * After it the normal and motion textures are in ShaderResource (kept there between command lists) and the depth in
 * DepthWrite (DEPTH_STENCIL_ATTACHMENT_OPTIMAL), as the scene's render passes load it.
 *
 * The prepass pipelines (GBufferPrepass_*.glsl: static, skinned, their cutout variants for the materials with holes, the
 * terrain's chunks, the instanced copies) share the vertex stages of the PBR shaders and bind the same sets: the frame set,
 * the material set, the bones (EnvMapVulkanBindings) and the draw constants (the mesh's transform, the material's values).
 *
 * Motion: the vertex stages also place each vertex where it was in the previous frame, with the previous view-projection
 * (the camera uniform buffer), the previous bone matrices (the bone uniform buffer) and the mesh's previous transform. The
 * draw constants have no room for that transform, so it comes from a second vertex buffer (slot 1), read once per
 * instance: one matrix per draw (SetPreviousTransforms), picked by the draw's first instance. The instanced copies bind
 * their instance buffer in that slot.
 */
class EnvMapVulkanGBuffer
{
public:
	static constexpr VkFormat NormalRoughnessFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
	static constexpr VkFormat MotionFormat = VK_FORMAT_R16G16_SFLOAT;
	static constexpr uint32_t InstanceBinding = 1; // the vertex buffer slot of the previous transforms, or of the instances

	// The textures and the prepass pipelines (after EnvMapVulkanBindings::Declare)
	void Create(H2M::RefH2M<H2M::FramebufferH2M> sceneFramebuffer);
	void Destroy();
	// Follows the scene framebuffer: call after it was resized. Rebuilds when the size or the scene's depth texture changed.
	void Resize(H2M::RefH2M<H2M::FramebufferH2M> sceneFramebuffer);

	// The transform each draw of this frame's prepass had in the previous frame (its own when it's new): the draw whose
	// first instance is i reads transforms[i]. Call before BeginPass.
	void SetPreviousTransforms(const std::vector<glm::mat4>& transforms);

	// The prepass render pass: clears the normal, motion and depth targets (the command list's state cleared)
	void BeginPass(RHI::CommandList* commandList);
	// The normal and motion textures to ShaderResource for the passes that read them
	void EndPass(RHI::CommandList* commandList);
	// After the scene's render passes of the frame (they leave the depth in DEPTH_STENCIL_ATTACHMENT_OPTIMAL): the depth
	// into DEPTH_STENCIL_READ_ONLY_OPTIMAL, for the shaders that sample it until the frame ends (GetDepthInfo). The next
	// frame's prepass clears it, whatever its layout. (Vulkan barriers: the scene's passes are Vulkan passes until R3.3b)
	// readers: the pipeline stages of the shaders that sample it.
	void MakeDepthReadable(VkCommandBuffer commandBuffer, VkPipelineStageFlags readers = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
	// And back to DEPTH_STENCIL_ATTACHMENT_OPTIMAL, for passes between the prepass and the scene pass that sample the
	// depth (the ambient occlusion): the scene's render pass expects the attachment layout.
	void MakeDepthWritable(VkCommandBuffer commandBuffer, VkPipelineStageFlags readers);

	bool IsValid() const { return m_NormalRoughness.Texture != nullptr; }

	// The prepass pipelines. cutout: for a mesh whose material is Surface::Cutout (it discards the pixels the material
	// cuts away)
	RHI::GraphicsPipeline* GetPipeline(bool skinned, bool cutout = false) const
	{
		return (cutout ? (skinned ? m_SkinnedCutoutPipeline : m_StaticCutoutPipeline) : (skinned ? m_SkinnedPipeline : m_StaticPipeline)).Get();
	}
	// For a terrain's chunks (EnvMapVulkanTerrain: its layers mixed by height and slope)
	RHI::GraphicsPipeline* GetTerrainPipeline() const { return m_TerrainPipeline.Get(); }
	// The foliage's and the repeated meshes' copies: their transforms from the instance buffer in slot 1
	RHI::GraphicsPipeline* GetInstancedPipeline(bool cutout) const { return (cutout ? m_InstancedCutoutPipeline : m_InstancedPipeline).Get(); }
	// The previous transforms, for slot 1 of the other draws
	RHI::Buffer* GetPreviousTransformBuffer() const { return m_PreviousTransformBuffer.Get(); }
	uint32_t GetWidth() const { return m_Width; }
	uint32_t GetHeight() const { return m_Height; }
	// For descriptor sets that sample the G-buffer (nearest filtering, SHADER_READ_ONLY_OPTIMAL)
	VkDescriptorImageInfo GetNormalRoughnessInfo() const { return { m_Sampler, m_NormalRoughness.View, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }; }
	VkDescriptorImageInfo GetMotionInfo() const { return { m_Sampler, m_Motion.View, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }; }
	// The same as RHI textures (the passes drawn through the RHI: the viewport composite)
	RHI::Texture* GetNormalRoughnessTexture() const { return m_NormalRoughness.Texture.Get(); }
	RHI::Texture* GetMotionTexture() const { return m_Motion.Texture.Get(); }
	RHI::Texture* GetDepthTexture() const { return m_SceneDepth.Get(); }
	// The scene's depth: readable only after MakeDepthReadable
	VkDescriptorImageInfo GetDepthInfo() const { return { m_Sampler, m_DepthSampleView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL }; }
	// The scene's depth as an attachment (all aspects of its format), for a render pass that tests against it read-only
	// after MakeDepthReadable (the particles); a new one when the size changed
	VkImageView GetDepthAttachmentView() const { return m_DepthView; }
	VkFormat GetDepthFormat() const { return m_DepthFormat; }

private:
	// An RHI texture, and its Vulkan view for the passes that still record Vulkan commands
	struct Attachment
	{
		RHI::TextureHandle Texture;
		VkImageView View = VK_NULL_HANDLE;
	};
	void CreatePipelines();
	RHI::GraphicsPipelineHandle CreatePipeline(const std::string& shaderName, bool skinned);
	void CreateAttachment(Attachment& attachment, VkFormat format, const char* name);
	void DestroyTargets(); // the textures and the depth views (not the pipelines or the sampler)

	Attachment m_NormalRoughness, m_Motion;
	RHI::TextureHandle m_SceneDepth;            // the scene framebuffer's (a new one means a rebuild)
	VkImage m_SceneDepthImage = VK_NULL_HANDLE;
	VkImageView m_DepthView = VK_NULL_HANDLE;       // the attachment: all aspects of the format (the texture's view)
	VkImageView m_DepthSampleView = VK_NULL_HANDLE; // for shaders: the depth aspect only (the texture's view)
	VkFormat m_DepthFormat = VK_FORMAT_UNDEFINED;
	VkSampler m_Sampler = VK_NULL_HANDLE;
	RHI::GraphicsPipelineHandle m_StaticPipeline, m_SkinnedPipeline, m_StaticCutoutPipeline, m_SkinnedCutoutPipeline, m_TerrainPipeline,
		m_InstancedPipeline, m_InstancedCutoutPipeline;
	// Vertex buffer slot 1 of the prepass pipelines (instance rate): a mat4 per draw
	RHI::BufferHandle m_PreviousTransformBuffer; // memory the CPU writes, grown when the draws don't fit
	uint32_t m_Width = 0, m_Height = 0;
};
