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
 * Attachments of the prepass render pass:
 *   0  normal + roughness  RGBA16F  xyz = world-space shading normal (after the normal map), w = roughness; cleared to 0
 *                                   (a zero normal: no mesh, the sky)
 *   1  motion              RG16F    screen-space motion in UV units, this frame's position minus the previous one's
 *   2  depth               the scene framebuffer's depth image (this module only makes a view of it), cleared to 1
 *
 * The prepass pipelines (GBufferPrepass_Static.glsl, GBufferPrepass_Anim.glsl, and their cutout variants for the
 * materials with holes, GBufferPrepass_Cutout_Static.glsl and GBufferPrepass_Cutout_Anim.glsl) share the vertex stages of the PBR shaders
 * and are created with the PBR pipelines' layouts and vertex layouts: the renderer draws the meshes into the G-buffer with
 * the same frame, material and bone sets and push constants as in the scene pass (RenderModelVulkan, MeshPass::GBuffer).
 *
 * Motion: the vertex stages also place each vertex where it was in the previous frame, with the previous view-projection
 * (the camera uniform buffer), the previous bone matrices (the bone uniform buffer) and the mesh's previous transform. The
 * push constants have no room for that transform, so it comes from a second vertex buffer, read once per instance: one
 * matrix per draw (SetPreviousTransforms), picked by the draw's firstInstance.
 *
 * Owns: the normal and motion images, the render pass (created once: the formats don't change), the view of the scene's
 * depth, the framebuffer, the buffer of the previous transforms and the four prepass pipelines (not their layouts: those belong to the PBR pipelines). After the render pass the normal and motion images are in SHADER_READ_ONLY_OPTIMAL and the
 * depth in DEPTH_STENCIL_ATTACHMENT_OPTIMAL.
 */
class EnvMapVulkanGBuffer
{
public:
	static constexpr VkFormat NormalRoughnessFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
	static constexpr VkFormat MotionFormat = VK_FORMAT_R16G16_SFLOAT;
	static constexpr uint32_t ColorAttachmentCount = 2;

	void Create(H2M::RefH2M<H2M::FramebufferH2M> sceneFramebuffer);
	// The prepass pipelines for static and skinned meshes, with the layouts of these PBR pipelines (which must outlive them)
	void CreatePipelines(H2M::RefH2M<H2M::PipelineH2M> staticMeshPipeline, H2M::RefH2M<H2M::PipelineH2M> skinnedMeshPipeline);
	void Destroy();
	// Follows the scene framebuffer: call after it was resized. Rebuilds when the size or the scene's depth image changed
	// (waits for the GPU: the old images may be in use).
	void Resize(H2M::RefH2M<H2M::FramebufferH2M> sceneFramebuffer);

	// The transform each draw of this frame's prepass had in the previous frame (its own when it's new): the draw whose
	// firstInstance is i reads transforms[i]. Call before BeginPass. Waits for the GPU when the buffer has to grow.
	void SetPreviousTransforms(const std::vector<glm::mat4>& transforms);

	// The prepass render pass, with its viewport and scissor set and the previous transforms bound: clears the normal,
	// motion and depth attachments
	void BeginPass(VkCommandBuffer commandBuffer);
	void EndPass(VkCommandBuffer commandBuffer);
	// After the scene's render passes of the frame (they leave the depth in DEPTH_STENCIL_ATTACHMENT_OPTIMAL): the depth
	// into DEPTH_STENCIL_READ_ONLY_OPTIMAL, for the shaders that sample it until the frame ends (GetDepthInfo). The next
	// frame's prepass clears it, whatever its layout.
	// readers: the pipeline stages of the shaders that sample it.
	void MakeDepthReadable(VkCommandBuffer commandBuffer, VkPipelineStageFlags readers = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
	// And back to DEPTH_STENCIL_ATTACHMENT_OPTIMAL, for passes between the prepass and the scene pass that sample the
	// depth (the ambient occlusion): the scene's render pass expects the attachment layout.
	void MakeDepthWritable(VkCommandBuffer commandBuffer, VkPipelineStageFlags readers);

	bool IsValid() const { return m_Framebuffer != VK_NULL_HANDLE; }

	VkRenderPass GetRenderPass() const { return m_RenderPass; }
	// cutout: for a mesh whose material is Surface::Cutout (it discards the pixels the material cuts away)
	VkPipeline GetPipeline(bool skinned, bool cutout = false) const
	{
		return cutout ? (skinned ? m_SkinnedCutoutPipeline : m_StaticCutoutPipeline) : (skinned ? m_SkinnedPipeline : m_StaticPipeline);
	}
	// For a terrain's chunks (EnvMapVulkanTerrain: its layers mixed by height and slope)
	VkPipeline GetTerrainPipeline() const { return m_TerrainPipeline; }
	// The foliage's copies (EnvMapVulkanFoliage): their transforms from the instance buffer, bound at binding 1 where the other
	// meshes have their previous transforms (BindInstances)
	VkPipeline GetInstancedPipeline(bool cutout) const { return cutout ? m_InstancedCutoutPipeline : m_InstancedPipeline; }
	static constexpr uint32_t InstanceBinding = 1;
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
	// An RHI texture, and its Vulkan image and view for the passes that still record Vulkan commands
	struct Attachment
	{
		RHI::TextureHandle Texture;
		VkImage Image = VK_NULL_HANDLE;
		VkImageView View = VK_NULL_HANDLE;
	};
	void CreateRenderPass();
	VkPipeline CreatePipeline(const std::string& shaderName, H2M::RefH2M<H2M::PipelineH2M> meshPipeline);
	void CreateAttachment(Attachment& attachment, VkFormat format, const char* name);
	void DestroyTargets(); // the images, the depth view and the framebuffer (not the render pass or the sampler)

	Attachment m_NormalRoughness, m_Motion;
	RHI::TextureHandle m_SceneDepth;            // the scene framebuffer's (a new one means a rebuild)
	VkImage m_SceneDepthImage = VK_NULL_HANDLE;
	VkImageView m_DepthView = VK_NULL_HANDLE;       // the attachment: all aspects of the format (the texture's view)
	VkImageView m_DepthSampleView = VK_NULL_HANDLE; // for shaders: the depth aspect only (the texture's view)
	VkFormat m_DepthFormat = VK_FORMAT_UNDEFINED;
	VkRenderPass m_RenderPass = VK_NULL_HANDLE;
	VkFramebuffer m_Framebuffer = VK_NULL_HANDLE;
	VkSampler m_Sampler = VK_NULL_HANDLE;
	VkPipeline m_StaticPipeline = VK_NULL_HANDLE;
	VkPipeline m_SkinnedPipeline = VK_NULL_HANDLE;
	VkPipeline m_StaticCutoutPipeline = VK_NULL_HANDLE;
	VkPipeline m_SkinnedCutoutPipeline = VK_NULL_HANDLE;
	VkPipeline m_TerrainPipeline = VK_NULL_HANDLE;
	VkPipeline m_InstancedPipeline = VK_NULL_HANDLE;
	VkPipeline m_InstancedCutoutPipeline = VK_NULL_HANDLE;
	// Vertex buffer binding 1 of the prepass pipelines (instance rate): a mat4 per draw
	RHI::BufferHandle m_PreviousTransformBuffer; // memory the CPU writes, grown when the draws don't fit
	uint32_t m_Width = 0, m_Height = 0;
};
