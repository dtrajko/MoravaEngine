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

void EnvMapVulkanGBuffer::Create(H2M::RefH2M<H2M::FramebufferH2M> sceneFramebuffer)
{
	H2M::RefH2M<H2M::VulkanFramebufferH2M> framebuffer = sceneFramebuffer.As<H2M::VulkanFramebufferH2M>();
	H2M_CORE_ASSERT(framebuffer->GetSpecification().CopySource, "The G-buffer needs a scene framebuffer created with CopySource (its depth is stored)");
	m_DepthFormat = framebuffer->GetDepthVulkanFormat();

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
}

RHI::TextureHandle EnvMapVulkanGBuffer::CreateTarget(VkFormat format, const char* name)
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
	return RHI::GetDevice()->CreateTexture(desc);
}

void EnvMapVulkanGBuffer::DestroyTargets()
{
	m_NormalRoughness = m_Motion = m_SceneDepth = nullptr; // (freed after the frames in flight)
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

	m_NormalRoughness = CreateTarget(NormalRoughnessFormat, "G-buffer normals and roughness");
	m_Motion = CreateTarget(MotionFormat, "G-buffer motion");
	EnvMapVulkanUpload::InitializeTextures({ m_NormalRoughness.Get(), m_Motion.Get() });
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
	for (RHI::Texture* texture : { m_NormalRoughness.Get(), m_Motion.Get() })
	{
		RHI::RenderPassDesc::ColorTarget target;
		target.Attachment.Texture = texture;
		target.ClearColor = RHI::Color(0.0f, 0.0f, 0.0f, 0.0f); // no surface (the sky), no motion
		pass.ColorTargets.push_back(target);
	}
	// The scene's depth: cleared and written here, kept for the scene pass. The previous frame left it readable (sampled
	// and tested: DepthRead | ShaderResource); said so, the clear waits for those reads (an unknown state waits for nothing)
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
	commandList->SetTextureState(m_NormalRoughness.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->SetTextureState(m_Motion.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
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
