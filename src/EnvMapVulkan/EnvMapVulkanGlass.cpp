#include "EnvMapVulkanGlass.h"
#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanUpload.h"

#include <algorithm>


bool EnvMapVulkanGlass::Create(const RHI::FramebufferInfo& target, uint32_t width, uint32_t height)
{
	m_ColorFormat = target.ColorFormats.empty() ? RHI::Format::UNKNOWN : target.ColorFormats[0];
	m_DepthFormat = target.DepthFormat;

	RHI::BindingLayoutDesc copy;
	copy.Visibility = RHI::ShaderType::All;
	copy.RegisterSpace = SceneCopySet;
	copy.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 1) };
	m_CopyLayout = RHI::GetDevice()->CreateBindingLayout(copy);

	// The static mesh vertex, the frame and material sets, the copies, the draw constants
	RHI::GraphicsPipelineDesc desc;
	if (EnvMapVulkanRHI::LoadShaders("Glass_Static", desc))
	{
		desc.VertexInputLayout = EnvMapVulkanRHI::CreateMeshInputLayout(EnvMapVulkanRHI::MeshVertex::Static, {}, false, desc.VS.Get());
		desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), EnvMapVulkanBindings::GetMaterialLayout(), m_CopyLayout,
			EnvMapVulkanBindings::GetDrawLayout() };
		desc.RenderState = EnvMapVulkanRHI::BlendedRenderState();
		m_Pipeline = EnvMapVulkanRHI::CreatePipeline(desc, target, "Glass_Static");
	}
	Resize(width, height);
	return (bool)m_Pipeline;
}

void EnvMapVulkanGlass::Destroy()
{
	// (freed after the frames in flight that use them)
	m_Color = m_Depth = nullptr;
	m_CopySet = nullptr;
	m_CopyLayout = nullptr;
	m_Pipeline = nullptr;
	m_Width = m_Height = 0;
}

void EnvMapVulkanGlass::Resize(uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0 || (width == m_Width && height == m_Height && m_Color))
	{
		return;
	}
	m_Width = width;
	m_Height = height;
	uint32_t fullChain = 1;
	for (uint32_t size = std::max(width, height); size > 1; size /= 2)
	{
		fullChain++;
	}
	m_ColorLevels = std::min(fullChain, MaxCopyLevels);

	// Sampled between command lists (KeepInitialState): CopyScene fills them, the glass reads them. The color's levels are
	// filled by blits from the level above
	RHI::TextureDesc desc;
	desc.Width = width;
	desc.Height = height;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.MipLevels = m_ColorLevels;
	desc.Format = m_ColorFormat;
	desc.DebugName = "Glass scene color copy";
	m_Color = RHI::GetDevice()->CreateTexture(desc);
	desc.MipLevels = 1;
	desc.Format = m_DepthFormat;
	desc.DebugName = "Glass scene depth copy";
	m_Depth = RHI::GetDevice()->CreateTexture(desc);
	EnvMapVulkanUpload::InitializeTextures({ m_Color.Get(), m_Depth.Get() });
	m_CopySet = nullptr; // (made again with the new copies)
}

RHI::BindingSet* EnvMapVulkanGlass::GetSceneCopySet()
{
	if (!m_CopySet && m_CopyLayout && m_Color && m_Depth)
	{
		RHI::BindingSetDesc desc;
		desc.Bindings = { RHI::BindingSetItem::Texture(0, m_Color.Get()), RHI::BindingSetItem::Texture(1, m_Depth.Get()) };
		m_CopySet = RHI::GetDevice()->CreateBindingSet(desc, m_CopyLayout.Get());
	}
	return m_CopySet.Get();
}

void EnvMapVulkanGlass::CopyScene(RHI::CommandList* commandList, RHI::Texture* sceneColor, RHI::Texture* sceneDepth)
{
	if (!m_Color || !m_Depth)
	{
		return;
	}
	RHI::TextureRegion region;
	region.Width = std::min(m_Width, sceneColor->GetDesc().Width);
	region.Height = std::min(m_Height, sceneColor->GetDesc().Height);
	region.Depth = 1;
	commandList->CopyTexture(m_Color.Get(), region, sceneColor, region);
	commandList->CopyTexture(m_Depth.Get(), region, sceneDepth, region);
	// The color's mip chain: each level a half-size linear blit of the one above it
	commandList->GenerateMips(m_Color.Get());
	commandList->SetTextureState(m_Color.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->SetTextureState(m_Depth.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}
