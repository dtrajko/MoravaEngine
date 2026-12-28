#include "VolumetricLight.h"

#include "GBuffer.h"
#include "Profiler.h"

#include <algorithm>


static_assert(sizeof(VolumetricLight::Push) == 112, "layout mismatch with the VolumetricLightPush block in Include/VolumetricLight.glslh");

void VolumetricLight::Create()
{
	m_MarchLayout = PassHelpers::ComputeLayout::Create(1, 1, 1); // (set 0: the frame's)
	m_MarchPipeline = PassHelpers::CreateComputePipeline("VolumetricLight", { Bindings::GetFrameLayout(), m_MarchLayout.Layout });
	m_BlurLayout = PassHelpers::ComputeLayout::Create(0, 1, 1);
	m_BlurPipeline = PassHelpers::CreateComputePipeline("VolumetricLightBlur", { m_BlurLayout.Layout });

	RHI::BindingLayoutDesc layout;
	layout.Visibility = RHI::ShaderType::Fragment;
	layout.Bindings = {
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 1),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, sizeof(Push)),
	};
	RHI::RenderState state = PassHelpers::QuadRenderState();
	RHI::BlendState::RenderTarget& blend = state.BlendState.Targets[0];
	blend.BlendEnable = true; // added; the scene's alpha stays
	blend.SrcBlend = RHI::BlendFactor::One;
	blend.DestBlend = RHI::BlendFactor::One;
	blend.BlendOp = RHI::BlendOp::Add;
	blend.ColorWriteMask = RHI::ColorMask::Red | RHI::ColorMask::Green | RHI::ColorMask::Blue;
	m_BlendPass.Create("VolumetricLightBlend", { layout }, state);
}

void VolumetricLight::Destroy()
{
	*this = VolumetricLight(); // (freed after the frames in flight)
}

void VolumetricLight::Release()
{
	m_Light = m_Blurred = nullptr;
	m_SetDepth = nullptr;
	m_MarchSet = m_BlurSets[0] = m_BlurSets[1] = m_BlendSet = nullptr;
}

// The textures at half the G-buffer's size, and the sets that hold them (made again when the viewport was resized)
bool VolumetricLight::Prepare(const GBuffer& gbuffer)
{
	RHI::Texture* depth = gbuffer.GetDepthTexture();
	if (!m_MarchPipeline || !m_BlurPipeline || !m_BlendPass.IsValid() || !gbuffer.IsValid() || !depth)
	{
		return false;
	}
	if (m_Light && m_SetDepth.Get() == depth)
	{
		return true;
	}
	const uint32_t width = (gbuffer.GetWidth() + 1) / 2, height = (gbuffer.GetHeight() + 1) / 2;
	m_Light = PassHelpers::CreateComputeTexture(LightFormat, width, height, "Volumetric light", 1, 0.0f);
	m_Blurred = PassHelpers::CreateComputeTexture(LightFormat, width, height, "Volumetric light: blurred along x", 1, 0.0f);
	m_SetDepth = depth;
	m_MarchSet = m_MarchLayout.CreateSet({ depth }, { m_Light });
	m_BlurSets[0] = m_BlurLayout.CreateSet({ m_Light }, { m_Blurred });
	m_BlurSets[1] = m_BlurLayout.CreateSet({ m_Blurred }, { m_Light });
	RHI::BindingSetDesc blend;
	blend.Bindings = { RHI::BindingSetItem::Texture(0, m_Light.Get()), RHI::BindingSetItem::Texture(1, depth), RHI::BindingSetItem::DrawConstants(0, sizeof(Push)) };
	m_BlendSet = m_BlendPass.CreateBindingSet(blend);
	return m_MarchSet && m_BlurSets[0] && m_BlurSets[1] && m_BlendSet;
}

void VolumetricLight::Record(RHI::CommandList* commandList, const Settings& settings, int steps, RHI::BindingSet* frameSet, RHI::Texture* color,
	const GBuffer& gbuffer, const glm::mat4& view, const glm::mat4& projection, bool lightOnly)
{
	if (!color || !frameSet || !Prepare(gbuffer))
	{
		return;
	}
	Push push;
	push.InverseViewProjection = glm::inverse(projection * view);
	push.Depth = glm::vec4(projection[2][2], projection[3][2], projection[2][3], std::max(settings.MaxDistance, 1.0f));
	push.Air = glm::vec4(settings.Density, glm::clamp(settings.Anisotropy, -0.95f, 0.95f), std::max(settings.HeightFalloff, 0.0f), settings.BaseHeight);
	push.Params = glm::vec4(std::max(settings.SunIntensity, 0.0f), std::max(settings.LampIntensity, 0.0f), (float)std::max(steps, 1), 0.0f);

	const uint32_t width = m_Light->GetDesc().Width, height = m_Light->GetDesc().Height;
	commandList->ClearState(); // (nothing kept from the pass before)
	PassHelpers::DispatchOver(commandList, m_MarchPipeline.Get(), { frameSet, m_MarchSet.Get() }, &push, sizeof(push), width, height);
	for (int axis = 0; axis < 2; axis++)
	{
		push.Params.w = (float)axis;
		PassHelpers::DispatchOver(commandList, m_BlurPipeline.Get(), { m_BlurSets[axis].Get() }, &push, sizeof(push), width, height);
	}

	const RHI::TextureDesc& target = color->GetDesc();
	if (RHI::GraphicsPipeline* pipeline = m_BlendPass.GetPipeline(target.Format))
	{
		commandList->SetResourceStatesForBindingSet(m_BlendSet.Get());
		PassHelpers::BeginRenderPass(commandList, color, lightOnly ? RHI::LoadOp::Clear : RHI::LoadOp::Load, RHI::Color(0.0f, 0.0f, 0.0f, 1.0f), nullptr,
			"Volumetric light");
		Profiler::CountRenderPass(target.Width, target.Height);
		PassHelpers::DrawQuad(commandList, pipeline, { m_BlendSet.Get() }, target.Width, target.Height, &push, sizeof(push));
		Profiler::CountDraw(2);
		commandList->EndRenderPass();
	}
	commandList->SetTextureState(color, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}
