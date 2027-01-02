#include "Upscaler.h"

#include "Profiler.h"


static constexpr uint32_t UpscaleConstantsSize = 16; // UpscaleSpatial.glsl's Uniforms
static constexpr uint32_t SimpleConstantsSize = 16;  // UpscaleSimple.glsl's Target, and 8 bytes unused
static constexpr uint32_t OverlayConstantsSize = 32; // ViewportOverlay.glsl's

// Read between its passes: in ShaderResource, kept there between command lists
static RHI::TextureHandle CreateTexture(const glm::uvec2& size, const char* name)
{
	RHI::TextureDesc desc;
	desc.Width = size.x;
	desc.Height = size.y;
	desc.Format = RHI::Format::RGBA8_UNORM;
	desc.IsRenderTarget = true;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = name;
	return RHI::GetDevice()->CreateTexture(desc);
}

// A pass's layout: its textures (bindings 0 on) and its draw constants (bytes; 0: none). No sampler: read texel by texel
static RHI::BindingLayoutDesc PassLayout(uint32_t textureCount, uint32_t constantsSize)
{
	RHI::BindingLayoutDesc desc;
	desc.Visibility = RHI::ShaderType::Fragment;
	for (uint32_t slot = 0; slot < textureCount; slot++)
	{
		desc.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, slot));
	}
	if (constantsSize > 0)
	{
		desc.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, constantsSize));
	}
	return desc;
}

static RHI::BindingSetHandle PassSet(const RHIPass& pass, std::initializer_list<RHI::Texture*> textures, uint32_t constantsSize)
{
	RHI::BindingSetDesc desc;
	uint32_t slot = 0;
	for (RHI::Texture* texture : textures)
	{
		desc.Bindings.push_back(RHI::BindingSetItem::Texture(slot++, texture));
	}
	if (constantsSize > 0)
	{
		desc.Bindings.push_back(RHI::BindingSetItem::DrawConstants(0, constantsSize));
	}
	return pass.CreateBindingSet(desc);
}

void Upscaler::Create()
{
	const RHI::RenderState state = PassHelpers::QuadRenderState();
	m_UpscalePass.Create("UpscaleSpatial", { PassLayout(1, UpscaleConstantsSize) }, state);
	m_SharpenPass.Create("UpscaleSharpen", { PassLayout(1, 0) }, state);
	RHI::BindingLayoutDesc simpleLayout = PassLayout(1, SimpleConstantsSize);
	simpleLayout.Visibility = RHI::ShaderType::All; // (the vertex stage's turn)
	PassHelpers::AddSamplers(simpleLayout, { PassHelpers::SharedSampler::LinearClamp });
	m_SimplePass.Create("UpscaleSimple", { simpleLayout }, state);

	RHI::RenderState over = state; // premultiplied
	RHI::BlendState::RenderTarget& blend = over.BlendState.Targets[0];
	blend.BlendEnable = true;
	blend.SrcBlend = RHI::BlendFactor::One;
	blend.DestBlend = RHI::BlendFactor::InvSrcAlpha;
	blend.SrcBlendAlpha = RHI::BlendFactor::Zero; // the picture stays opaque
	blend.DestBlendAlpha = RHI::BlendFactor::One;
	m_OverlayPass.Create("ViewportOverlay", { PassLayout(2, OverlayConstantsSize) }, over);
}

void Upscaler::Destroy()
{
	Release();
	m_OverlaySet = nullptr;
	m_Overlay = m_SelectionMask = nullptr;
	for (RHIPass* pass : { &m_UpscalePass, &m_SharpenPass, &m_SimplePass, &m_OverlayPass })
	{
		pass->Destroy();
	}
}

// (Released images and sets are freed after the frames that use them)
void Upscaler::Release()
{
	m_UpscaleSet = m_SharpenSet = m_SimpleSet = nullptr;
	m_Input = m_Enlarged = nullptr;
}

void Upscaler::Prepare(bool spatial, bool simple, const glm::uvec2& size, const glm::uvec2& viewSize)
{
	if (!spatial)
	{
		Release();
		return;
	}
	auto fits = [](const RHI::TextureHandle& texture, const glm::uvec2& wanted)
	{
		return texture && texture->GetDesc().Width == wanted.x && texture->GetDesc().Height == wanted.y;
	};
	m_ViewSize = viewSize;
	if (fits(m_Input, size) && (simple ? m_SimpleSet && !m_Enlarged : fits(m_Enlarged, viewSize)))
	{
		return;
	}
	Release();
	m_Input = CreateTexture(size, "UpscaleInput");
	if (simple)
	{
		RHI::BindingSetDesc desc;
		desc.Bindings = { RHI::BindingSetItem::Texture(0, m_Input.Get()), RHI::BindingSetItem::DrawConstants(0, SimpleConstantsSize) };
		PassHelpers::AddSamplers(desc, { PassHelpers::SharedSampler::LinearClamp });
		m_SimpleSet = m_SimplePass.CreateBindingSet(desc);
		return;
	}
	m_Enlarged = CreateTexture(viewSize, "Upscaled");
	m_UpscaleSet = PassSet(m_UpscalePass, { m_Input.Get() }, UpscaleConstantsSize);
	m_SharpenSet = PassSet(m_SharpenPass, { m_Enlarged.Get() }, 0);
}

void Upscaler::RecordUpscale(RHI::CommandList* commandList)
{
	if (m_SimpleSet)
	{
		commandList->SetResourceStatesForBindingSet(m_SimpleSet.Get());
		commandList->CommitBarriers();
		return;
	}
	RHI::GraphicsPipeline* pipeline = m_Enlarged ? m_UpscalePass.GetPipeline(m_Enlarged->GetDesc().Format) : nullptr;
	if (!pipeline || !m_UpscaleSet)
	{
		return; // (logged where it failed)
	}
	Profiler::Scope scope(commandList, "Upscale", "Render scale: the finished picture, drawn smaller than the view, made as large as "
		"the view, along its edges so they stay sharp. It costs the same at every render scale: it draws the view's pixels.");
	const RHI::TextureDesc& small = m_Input->GetDesc();
	const RHI::TextureDesc& large = m_Enlarged->GetDesc();
	const glm::vec4 scale((float)small.Width / (float)large.Width, (float)small.Height / (float)large.Height, 0.0f, 0.0f);
	static_assert(sizeof(scale) == UpscaleConstantsSize, "layout mismatch with the Uniforms block of UpscaleSpatial.glsl");
	commandList->SetResourceStatesForBindingSet(m_UpscaleSet.Get());
	PassHelpers::BeginRenderPass(commandList, m_Enlarged.Get(), RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 1.0f), nullptr, "Upscale");
	Profiler::CountRenderPass(large.Width, large.Height);
	PassHelpers::DrawQuad(commandList, pipeline, { m_UpscaleSet.Get() }, large.Width, large.Height, &scale, sizeof(scale));
	Profiler::CountDraw(2);
	commandList->EndRenderPass();
	commandList->SetTextureState(m_Enlarged.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->SetResourceStatesForBindingSet(m_SharpenSet.Get());
	commandList->CommitBarriers();
}

void Upscaler::RecordFinish(RHI::CommandList* commandList, const PassHelpers::PictureTarget& target)
{
	if (m_SimpleSet)
	{
		if (RHI::GraphicsPipeline* simple = m_SimplePass.GetPipeline(target.Format))
		{
			Profiler::Scope scope(commandList, "Upscale Simple", "Render scale: the finished picture, drawn smaller than the view, made as "
				"large as the view and a little sharper, in one cheap pass (the quality levels for phones).");
			const glm::vec4 turn(target.GetTurn(), 0.0f, 0.0f);
			static_assert(sizeof(turn) == SimpleConstantsSize, "layout mismatch with the Target block of UpscaleSimple.glsl");
			PassHelpers::DrawQuad(commandList, simple, { m_SimpleSet.Get() }, target.Size.x, target.Size.y, &turn, sizeof(turn), target.Flipped);
			Profiler::CountDraw(2);
		}
		return;
	}
	RHI::GraphicsPipeline* pipeline = m_SharpenPass.GetPipeline(target.Format);
	if (!pipeline || !m_SharpenSet)
	{
		return;
	}
	Profiler::Scope scope(commandList, "Upscale Sharpen", "Render scale, last pass: the enlarged picture made sharper, each pixel by as "
		"much as its neighbors allow without halos.");
	const RHI::TextureDesc& desc = m_Enlarged->GetDesc();
	PassHelpers::DrawQuad(commandList, pipeline, { m_SharpenSet.Get() }, desc.Width, desc.Height);
	Profiler::CountDraw(2);
}

void Upscaler::PrepareOverlay(RHI::CommandList* commandList, RHI::Texture* overlay, RHI::Texture* selectionMask)
{
	if (!m_OverlaySet || overlay != m_Overlay || selectionMask != m_SelectionMask)
	{
		m_OverlaySet = PassSet(m_OverlayPass, { overlay, selectionMask }, OverlayConstantsSize);
		m_Overlay = overlay;
		m_SelectionMask = selectionMask;
	}
	if (m_OverlaySet)
	{
		commandList->SetResourceStatesForBindingSet(m_OverlaySet.Get());
		commandList->CommitBarriers();
	}
}

void Upscaler::RecordOverlay(RHI::CommandList* commandList, RHI::Format format, const glm::uvec2& viewSize, const glm::vec4& outlineColor,
	float outlineWidth)
{
	RHI::GraphicsPipeline* pipeline = m_OverlayPass.GetPipeline(format);
	if (!pipeline || !m_OverlaySet)
	{
		return;
	}
	// Must match the Uniforms block of ViewportOverlay.glsl
	struct OverlayUniforms
	{
		glm::vec4 OutlineColor;
		float OutlineWidth;
		float Padding[3];
	} uniforms = { outlineColor, outlineWidth, {} };
	static_assert(sizeof(OverlayUniforms) == OverlayConstantsSize, "layout mismatch with the Uniforms block of ViewportOverlay.glsl");
	PassHelpers::DrawQuad(commandList, pipeline, { m_OverlaySet.Get() }, viewSize.x, viewSize.y, &uniforms, sizeof(uniforms));
	Profiler::CountDraw(2);
}
