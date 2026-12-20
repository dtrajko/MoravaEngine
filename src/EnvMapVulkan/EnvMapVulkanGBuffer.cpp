#include "EnvMapVulkanGBuffer.h"
#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanUpload.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include "H2M/Platform/Vulkan/VulkanFramebufferH2M.h"
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>
#include <vector>


static constexpr uint32_t InitialPreviousTransformCapacity = 1024; // draws

static bool HasStencil(VkFormat format)
{
	return format == VK_FORMAT_D32_SFLOAT_S8_UINT || format == VK_FORMAT_D24_UNORM_S8_UINT || format == VK_FORMAT_D16_UNORM_S8_UINT;
}

void EnvMapVulkanGBuffer::Create(H2M::RefH2M<H2M::FramebufferH2M> sceneFramebuffer)
{
	H2M::RefH2M<H2M::VulkanFramebufferH2M> framebuffer = sceneFramebuffer.As<H2M::VulkanFramebufferH2M>();
	H2M_CORE_ASSERT(framebuffer->GetSpecification().CopySource, "The G-buffer needs a scene framebuffer created with CopySource (its depth is stored)");
	m_DepthFormat = framebuffer->GetDepthVulkanFormat();

	// Nearest: the normals, roughness and motion are read per pixel (SSAO, the debug views), never blended
	RHI::SamplerDesc samplerDesc;
	samplerDesc.MinFilter = samplerDesc.MagFilter = samplerDesc.MipFilter = false;
	samplerDesc.MaxLod = 0.0f;
	samplerDesc.DebugName = "G-buffer";
	m_Sampler = H2M::VulkanShaderH2M::GetSampler(samplerDesc); // shared: not destroyed here

	SetPreviousTransforms({}); // the buffer, for the first frame
	CreatePipelines();
	Resize(sceneFramebuffer);
}

void EnvMapVulkanGBuffer::Destroy()
{
	for (RHI::GraphicsPipelineHandle* pipeline : { &m_StaticPipeline, &m_SkinnedPipeline, &m_StaticCutoutPipeline, &m_SkinnedCutoutPipeline,
		&m_TerrainPipeline, &m_InstancedPipeline, &m_InstancedCutoutPipeline })
	{
		*pipeline = nullptr; // (freed after the frames in flight that use it)
	}
	DestroyTargets();
	m_PreviousTransformBuffer = nullptr;
	m_Sampler = VK_NULL_HANDLE;
}

void EnvMapVulkanGBuffer::CreateAttachment(Attachment& attachment, VkFormat format, const char* name)
{
	// In ShaderResource between command lists: the prepass leaves them there, their readers find them there
	RHI::TextureDesc desc;
	desc.Width = m_Width;
	desc.Height = m_Height;
	desc.Format = RHI::Vulkan::ConvertFormat(format);
	desc.IsRenderTarget = true;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = name;
	attachment.Texture = RHI::GetDevice()->CreateTexture(desc);
	attachment.View = RHI::Vulkan::GetVkImageView(attachment.Texture.Get());
}

void EnvMapVulkanGBuffer::DestroyTargets()
{
	m_DepthView = m_DepthSampleView = VK_NULL_HANDLE; // (the scene depth texture's own)
	for (Attachment* attachment : { &m_NormalRoughness, &m_Motion })
	{
		*attachment = Attachment(); // (the RHI texture and its views are freed after the frames in flight)
	}
	m_SceneDepth = nullptr;
	m_SceneDepthImage = VK_NULL_HANDLE;
}

void EnvMapVulkanGBuffer::Resize(H2M::RefH2M<H2M::FramebufferH2M> sceneFramebuffer)
{
	H2M::RefH2M<H2M::VulkanFramebufferH2M> framebuffer = sceneFramebuffer.As<H2M::VulkanFramebufferH2M>();
	const uint32_t width = framebuffer->GetWidth(), height = framebuffer->GetHeight();
	RHI::Texture* sceneDepth = framebuffer->GetDepthTexture();
	if (width == 0 || height == 0 || !sceneDepth ||
		(width == m_Width && height == m_Height && sceneDepth == m_SceneDepth.Get() && IsValid()))
	{
		return;
	}
	DestroyTargets(); // (the old textures are freed after the frames in flight that use them)
	m_Width = width;
	m_Height = height;
	m_SceneDepth = sceneDepth; // (kept: a new texture can't take its place unseen)
	m_SceneDepthImage = RHI::Vulkan::GetVkImage(sceneDepth);

	CreateAttachment(m_NormalRoughness, NormalRoughnessFormat, "G-buffer normals and roughness");
	CreateAttachment(m_Motion, MotionFormat, "G-buffer motion");
	EnvMapVulkanUpload::InitializeTextures({ m_NormalRoughness.Texture.Get(), m_Motion.Texture.Get() });

	// The scene depth's view as the scene framebuffer has it (all aspects of the format), and one of the depth alone: a
	// sampled view takes a single aspect
	m_DepthView = RHI::Vulkan::GetVkImageView(sceneDepth);
	m_DepthSampleView = RHI::Vulkan::GetVkImageView(sceneDepth, RHI::AllSubresources, RHI::TextureDimension::Unknown, RHI::Format::UNKNOWN,
		VK_IMAGE_ASPECT_DEPTH_BIT);
}

void EnvMapVulkanGBuffer::SetPreviousTransforms(const std::vector<glm::mat4>& transforms)
{
	RHI::BufferDesc desc;
	desc.IsVertexBuffer = true;
	desc.CpuAccess = RHI::CpuAccess::Write;
	desc.DebugName = "G-buffer previous transforms";
	const uint64_t bytes = transforms.size() * sizeof(glm::mat4);
	// A larger one when they don't fit (the old one is freed after the frames in flight that draw with it)
	EnvMapVulkanUpload::Reserve(m_PreviousTransformBuffer, desc, bytes, InitialPreviousTransformCapacity * sizeof(glm::mat4));
	if (transforms.empty())
	{
		return;
	}
	// Written when the last frame is done (frames in flight: it may still draw with the buffer)
	EnvMapVulkanUpload::WriteBuffer(m_PreviousTransformBuffer.Get(), transforms.data(), (size_t)bytes);
}

void EnvMapVulkanGBuffer::BeginPass(RHI::CommandList* commandList)
{
	RHI::RenderPassDesc pass;
	for (RHI::Texture* texture : { m_NormalRoughness.Texture.Get(), m_Motion.Texture.Get() })
	{
		RHI::RenderPassDesc::ColorTarget target;
		target.Attachment.Texture = texture;
		target.ClearColor = RHI::Color(0.0f, 0.0f, 0.0f, 0.0f); // no surface (the sky), no motion
		pass.ColorTargets.push_back(target);
	}
	// The scene's depth: cleared and written here, kept for the scene pass. The previous frame left it readable (sampled
	// and tested: MakeDepthReadable); said so, the clear waits for those reads (an unknown state waits for nothing)
	commandList->BeginTrackingTextureState(m_SceneDepth.Get(), RHI::AllSubresources, RHI::ResourceStates::DepthRead | RHI::ResourceStates::ShaderResource);
	pass.Depth.Attachment.Texture = m_SceneDepth.Get();
	pass.Depth.StencilLoad = RHI::LoadOp::Clear;
	pass.DebugName = "G-buffer prepass";
	commandList->BeginRenderPass(pass);
	commandList->ClearState(); // (the frame's Vulkan commands before it bound their own)
}

void EnvMapVulkanGBuffer::EndPass(RHI::CommandList* commandList)
{
	commandList->EndRenderPass();
	// Written before the shaders and compute passes read them; the depth stays in DepthWrite (the scene pass loads it)
	commandList->SetTextureState(m_NormalRoughness.Texture.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->SetTextureState(m_Motion.Texture.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}

void EnvMapVulkanGBuffer::MakeDepthReadable(VkCommandBuffer commandBuffer, VkPipelineStageFlags readers)
{
	VkImageMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
	if (readers & (VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT))
	{
		barrier.dstAccessMask |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT; // a read-only depth test (the particles)
	}
	barrier.oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	barrier.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = m_SceneDepthImage;
	// A layout change of a depth / stencil image takes both aspects
	barrier.subresourceRange = { (VkImageAspectFlags)(HasStencil(m_DepthFormat) ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT),
		0, 1, 0, 1 };
	vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
		readers, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

void EnvMapVulkanGBuffer::MakeDepthWritable(VkCommandBuffer commandBuffer, VkPipelineStageFlags readers)
{
	VkImageMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
	barrier.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	barrier.oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
	barrier.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = m_SceneDepthImage;
	barrier.subresourceRange = { (VkImageAspectFlags)(HasStencil(m_DepthFormat) ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT),
		0, 1, 0, 1 };
	vkCmdPipelineBarrier(commandBuffer, readers, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
		0, 0, nullptr, 0, nullptr, 1, &barrier);
}

void EnvMapVulkanGBuffer::CreatePipelines()
{
	m_StaticPipeline = CreatePipeline("GBufferPrepass_Static", false);
	m_SkinnedPipeline = CreatePipeline("GBufferPrepass_Anim", true);
	m_StaticCutoutPipeline = CreatePipeline("GBufferPrepass_Cutout_Static", false);
	m_SkinnedCutoutPipeline = CreatePipeline("GBufferPrepass_Cutout_Anim", true);
	m_TerrainPipeline = CreatePipeline("GBufferPrepass_Terrain", false);
	// The copies: the same vertex input, the instance buffer in the previous transforms' slot
	m_InstancedPipeline = CreatePipeline("GBufferPrepass_Instanced", false);
	m_InstancedCutoutPipeline = CreatePipeline("GBufferPrepass_Cutout_Instanced", false);
}

RHI::GraphicsPipelineHandle EnvMapVulkanGBuffer::CreatePipeline(const std::string& shaderName, bool skinned)
{
	RHI::GraphicsPipelineDesc desc;
	desc.VS = EnvMapVulkanRHI::LoadShader(shaderName, RHI::ShaderType::Vertex);
	desc.FS = EnvMapVulkanRHI::LoadShader(shaderName, RHI::ShaderType::Fragment);
	if (!desc.VS || !desc.FS)
	{
		return nullptr;
	}
	// The PBR pipelines' vertex (the same vertex buffers are bound), and the draw's previous transform (or the copy's
	// transform) once per instance
	desc.VertexInputLayout = EnvMapVulkanRHI::CreateMeshInputLayout(skinned ? EnvMapVulkanRHI::MeshVertex::Skinned : EnvMapVulkanRHI::MeshVertex::Static,
		{}, true, desc.VS.Get());
	desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), EnvMapVulkanBindings::GetMaterialLayout() };
	if (skinned)
	{
		desc.BindingLayouts.push_back(EnvMapVulkanBindings::GetObjectLayout());
	}
	desc.BindingLayouts.push_back(EnvMapVulkanBindings::GetDrawLayout());
	// As in the PBR pipelines: no culling (meshes are drawn two-sided), so the same surfaces win the depth test; the data
	// written as it is (no blending)
	desc.RenderState.RasterState.CullMode = RHI::RasterCullMode::None;
	desc.RenderState.DepthStencilState.DepthFunc = RHI::ComparisonFunc::LessOrEqual;

	RHI::FramebufferInfo info;
	info.ColorFormats = { RHI::Vulkan::ConvertFormat(NormalRoughnessFormat), RHI::Vulkan::ConvertFormat(MotionFormat) };
	info.DepthFormat = RHI::Vulkan::ConvertFormat(m_DepthFormat);
	RHI::GraphicsPipelineHandle pipeline = RHI::GetDevice()->CreateGraphicsPipeline(desc, info);
	if (!pipeline)
	{
		Log::GetLogger()->error("{0}: no RHI pipeline for the G-buffer prepass", shaderName);
	}
	return pipeline;
}
