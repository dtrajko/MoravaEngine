#include "EnvMapVulkanAntialiasing.h"

#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#include "H2M/Renderer/TextureH2M.h"

#include "RHI/Vulkan/VulkanRHI.h"

#include "EnvMapVulkanProfiler.h"

#include "smaa/AreaTex.h"
#include "smaa/SearchTex.h"

#include <algorithm>
#include <vector>


using EnvMapVulkanRHI::SharedSampler;

// Between its passes each image is read: in ShaderResource, kept there between command lists
static RHI::TextureHandle CreateTexture(uint32_t width, uint32_t height, const char* name, RHI::Format format = RHI::Format::RGBA8_UNORM)
{
	RHI::TextureDesc desc;
	desc.Width = width;
	desc.Height = height;
	desc.Format = format;
	desc.IsRenderTarget = true;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = name;
	return RHI::GetDevice()->CreateTexture(desc);
}

// The lookup textures have 1 and 2 channels; the renderer's textures here 4
static H2M::RefH2M<H2M::Texture2D_H2M> CreateLookupTexture(const unsigned char* bytes, uint32_t width, uint32_t height, uint32_t channels)
{
	std::vector<unsigned char> pixels((size_t)width * height * 4);
	for (size_t i = 0; i < (size_t)width * height; i++)
	{
		pixels[i * 4 + 0] = bytes[i * channels];
		pixels[i * 4 + 1] = channels > 1 ? bytes[i * channels + 1] : 0;
		pixels[i * 4 + 2] = 0;
		pixels[i * 4 + 3] = 255;
	}
	return H2M::Texture2D_H2M::Create(H2M::ImageFormatH2M::RGBA, width, height, pixels.data());
}

// A pass's binding layout: its textures (bindings 0 on), the linear clamp sampler, its draw constants (bytes; 0: none)
static RHI::BindingLayoutDesc PassLayout(uint32_t textureCount, uint32_t constantsSize = 0)
{
	RHI::BindingLayoutDesc desc;
	desc.Visibility = RHI::ShaderType::Fragment;
	for (uint32_t slot = 0; slot < textureCount; slot++)
	{
		desc.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, slot));
	}
	EnvMapVulkanRHI::AddSamplers(desc, { SharedSampler::LinearClamp });
	if (constantsSize > 0)
	{
		desc.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, constantsSize));
	}
	return desc;
}

// The binding set of a pass made by PassLayout
static RHI::BindingSetHandle PassSet(const EnvMapVulkanRHIPass& pass, std::initializer_list<RHI::Texture*> textures, uint32_t constantsSize = 0)
{
	RHI::BindingSetDesc desc;
	uint32_t slot = 0;
	for (RHI::Texture* texture : textures)
	{
		desc.Bindings.push_back(RHI::BindingSetItem::Texture(slot++, texture));
	}
	EnvMapVulkanRHI::AddSamplers(desc, { SharedSampler::LinearClamp });
	if (constantsSize > 0)
	{
		desc.Bindings.push_back(RHI::BindingSetItem::DrawConstants(0, constantsSize));
	}
	return pass.CreateBindingSet(desc);
}

static constexpr uint32_t ViewConstantsSize = 16;    // SMAA blend, TAA sharpen: the output (a float)
static constexpr uint32_t ResolveConstantsSize = 80; // TAA resolve: ResolvePush

static RHI::Texture* GetTexture(const H2M::RefH2M<H2M::Texture2D_H2M>& texture)
{
	return texture.As<H2M::VulkanTexture2D_H2M>()->GetTexture();
}

// The radical inverse in a base: 0.5, 0.25, 0.75... for base 2
static float Halton(uint32_t index, uint32_t base)
{
	float result = 0.0f;
	float fraction = 1.0f;
	while (index > 0)
	{
		fraction /= (float)base;
		result += fraction * (float)(index % base);
		index /= base;
	}
	return result;
}

glm::vec2 EnvMapVulkanAntialiasing::GetJitter(uint64_t frame, uint32_t width, uint32_t height)
{
	const uint32_t index = (uint32_t)(frame % 8) + 1; // from 1: the sequence's 0 is the same corner for both bases
	const glm::vec2 pixels(Halton(index, 2) - 0.5f, Halton(index, 3) - 0.5f);
	return pixels * 2.0f / glm::vec2((float)std::max(width, 1u), (float)std::max(height, 1u)); // clip space is 2 wide
}

void EnvMapVulkanAntialiasing::Create()
{
	const RHI::RenderState state = EnvMapVulkanRHI::QuadRenderState(); // no blending: the weights' alpha is data
	m_EdgesPass.Create("AntialiasingSMAAEdges", { PassLayout(1) }, state);
	m_WeightsPass.Create("AntialiasingSMAAWeights", { PassLayout(3) }, state);
	m_BlendPass.Create("AntialiasingSMAABlend", { PassLayout(3, ViewConstantsSize) }, state);
	m_FXAAPass.Create("AntialiasingFXAA", { PassLayout(1) }, state);
	m_TAAResolvePass.Create("AntialiasingTAAResolve", { PassLayout(4, ResolveConstantsSize) }, state);
	m_TAASharpenPass.Create("AntialiasingTAASharpen", { PassLayout(1, ViewConstantsSize) }, state);

	// (Read with the shared linear clamp sampler: one level each)
	m_AreaTexture = CreateLookupTexture(areaTexBytes, AREATEX_WIDTH, AREATEX_HEIGHT, 2);
	m_SearchTexture = CreateLookupTexture(searchTexBytes, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, 1);
}

void EnvMapVulkanAntialiasing::Destroy()
{
	for (EnvMapVulkanRHIPass* pass : { &m_EdgesPass, &m_WeightsPass, &m_BlendPass, &m_FXAAPass, &m_TAAResolvePass, &m_TAASharpenPass })
	{
		pass->Destroy();
	}
	m_AreaTexture = {};
	m_SearchTexture = {};
}

// (Released images and sets are freed after the frames that use them)
void EnvMapVulkanAntialiasing::Release(Target& target)
{
	ReleaseTemporal(target);
	target.Input = nullptr;
	target.Edges = nullptr;
	target.Weights = nullptr;
	target.EdgesSet = target.WeightsSet = target.BlendSet = target.FXAASet = nullptr;
}

void EnvMapVulkanAntialiasing::ReleaseTemporal(Target& target)
{
	for (uint32_t i = 0; i < 2; i++)
	{
		target.ResolveSet[i] = nullptr;
		target.SharpenSet[i] = nullptr;
		target.History[i] = nullptr;
	}
	target.Motion = nullptr;
	target.Depth = nullptr;
	target.HasHistory = false;
}

void EnvMapVulkanAntialiasing::Prepare(Target& target, AntialiasingMode mode, uint32_t width, uint32_t height, const TemporalImages* temporal)
{
	if (mode == AntialiasingMode::Off)
	{
		Release(target);
		return;
	}

	const bool smaa = mode == AntialiasingMode::SMAA;
	const bool taa = mode == AntialiasingMode::TAA && temporal;
	const bool resize = target.Input && (target.Input->GetDesc().Width != width || target.Input->GetDesc().Height != height);
	if (target.Input && !resize && smaa == (bool)target.Edges && taa == (bool)target.History[0])
	{
		if (taa && (target.Motion != temporal->Motion || target.Depth != temporal->Depth))
		{
			CreateTemporalSets(target, *temporal); // the G-buffer was made again
		}
		return;
	}

	if (resize || !target.Input)
	{
		target.Input = CreateTexture(width, height, "AntialiasingInput");
	}
	if (smaa && (resize || !target.Edges))
	{
		target.Edges = CreateTexture(width, height, "SMAAEdges");
		target.Weights = CreateTexture(width, height, "SMAAWeights");
	}
	else if (!smaa)
	{
		target.Edges = nullptr;
		target.Weights = nullptr;
	}
	if (taa && (resize || !target.History[0]))
	{
		target.History[0] = CreateTexture(width, height, "TAAHistory0", RHI::Format::RGBA16_FLOAT);
		target.History[1] = CreateTexture(width, height, "TAAHistory1", RHI::Format::RGBA16_FLOAT);
	}
	else if (!taa && target.History[0])
	{
		ReleaseTemporal(target);
	}
	CreateSets(target);
	if (taa)
	{
		CreateTemporalSets(target, *temporal);
		target.HasHistory = false; // new images hold nothing yet
	}
}

void EnvMapVulkanAntialiasing::CreateSets(Target& target)
{
	target.FXAASet = PassSet(m_FXAAPass, { target.Input.Get() });
	if (target.Edges)
	{
		target.EdgesSet = PassSet(m_EdgesPass, { target.Input.Get() });
		target.WeightsSet = PassSet(m_WeightsPass, { target.Edges.Get(), GetTexture(m_AreaTexture), GetTexture(m_SearchTexture) });
		target.BlendSet = PassSet(m_BlendPass, { target.Input.Get(), target.Weights.Get(), target.Edges.Get() }, ViewConstantsSize);
	}
	else
	{
		target.EdgesSet = target.WeightsSet = target.BlendSet = nullptr;
	}
}

void EnvMapVulkanAntialiasing::CreateTemporalSets(Target& target, const TemporalImages& temporal)
{
	for (uint32_t i = 0; i < 2; i++)
	{
		// Writes History[i], so it reads the other one
		target.ResolveSet[i] = PassSet(m_TAAResolvePass, { target.Input.Get(), target.History[1 - i].Get(), temporal.Motion, temporal.Depth },
			ResolveConstantsSize);
		target.SharpenSet[i] = PassSet(m_TAASharpenPass, { target.History[i].Get() }, ViewConstantsSize);
	}
	target.Motion = temporal.Motion;
	target.Depth = temporal.Depth;
}

void EnvMapVulkanAntialiasing::RecordPass(RHI::CommandList* commandList, RHI::Texture* texture, EnvMapVulkanRHIPass& pass, RHI::BindingSet* set,
	const void* constants, size_t constantsSize)
{
	const RHI::TextureDesc& desc = texture->GetDesc();
	RHI::GraphicsPipeline* pipeline = pass.GetPipeline(desc.Format);
	if (!pipeline || !set)
	{
		return;
	}
	commandList->SetResourceStatesForBindingSet(set);
	EnvMapVulkanRHI::BeginRenderPass(commandList, texture, RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 0.0f), nullptr, "Antialiasing");
	EnvMapVulkanProfiler::CountRenderPass(desc.Width, desc.Height);
	EnvMapVulkanRHI::DrawQuad(commandList, pipeline, { set }, desc.Width, desc.Height, constants, constantsSize);
	EnvMapVulkanProfiler::CountDraw(2);
	commandList->EndRenderPass();
	commandList->SetTextureState(texture, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}

void EnvMapVulkanAntialiasing::RecordPrepasses(RHI::CommandList* commandList, Target& target, AntialiasingMode mode, const TemporalFrame* temporal)
{
	VkCommandBuffer commandBuffer = RHI::Vulkan::GetVkCommandBuffer(commandList); // (the profiler's timestamps)
	if (mode == AntialiasingMode::TAA)
	{
		if (!target.History[0] || !temporal)
		{
			return;
		}
		EnvMapVulkanProfiler::Scope scope(commandBuffer, "TAA Resolve", "Antialiasing over the frames: this frame's picture mixed with "
			"the result of the frames before, read where each surface point was in the previous frame (the G-buffer's motion), and "
			"limited to the colors around the pixel in this frame, so that what changed leaves no ghost.");
		// Must match the Uniforms block of AntialiasingTAAResolve.glsl
		struct ResolvePush
		{
			glm::mat4 CurrentToPrevious;
			glm::vec2 JitterMotion;
			float HasHistory;
			float Padding;
		} push = { temporal->CurrentToPrevious, temporal->JitterMotion, target.HasHistory ? 1.0f : 0.0f, 0.0f };
		static_assert(sizeof(ResolvePush) == ResolveConstantsSize, "layout mismatch with the Uniforms block of AntialiasingTAAResolve.glsl");
		// (Without a history the shader doesn't read it: its texture, cleared or not, is only bound)
		const uint32_t written = 1 - target.HistoryWritten;
		RecordPass(commandList, target.History[written].Get(), m_TAAResolvePass, target.ResolveSet[written].Get(), &push, sizeof(push));
		target.HistoryWritten = written;
		target.HasHistory = true;
		return;
	}
	if (mode != AntialiasingMode::SMAA || !target.Edges)
	{
		return;
	}
	{
		EnvMapVulkanProfiler::Scope scope(commandBuffer, "SMAA Edges", "Antialiasing, first pass: finds the edges in the finished "
			"picture, from the color differences between neighboring pixels.");
		RecordPass(commandList, target.Edges.Get(), m_EdgesPass, target.EdgesSet.Get());
	}
	{
		EnvMapVulkanProfiler::Scope scope(commandBuffer, "SMAA Weights", "Antialiasing, second pass: for each edge pixel, how much of "
			"its neighbors it takes, from the length and the shape of its edge. The longer an edge, the more it costs.");
		RecordPass(commandList, target.Weights.Get(), m_WeightsPass, target.WeightsSet.Get());
	}
}

void EnvMapVulkanAntialiasing::PrepareResolve(RHI::CommandList* commandList, Target& target, AntialiasingMode mode)
{
	RHI::BindingSet* set = mode == AntialiasingMode::SMAA ? target.BlendSet.Get() : mode == AntialiasingMode::TAA ?
		target.SharpenSet[target.HistoryWritten].Get() : mode == AntialiasingMode::FXAA ? target.FXAASet.Get() : nullptr;
	if (set)
	{
		commandList->SetResourceStatesForBindingSet(set);
		commandList->CommitBarriers();
	}
}

void EnvMapVulkanAntialiasing::RecordResolve(RHI::CommandList* commandList, Target& target, AntialiasingMode mode, RHI::Format format, uint32_t width,
	uint32_t height, Output output)
{
	VkCommandBuffer commandBuffer = RHI::Vulkan::GetVkCommandBuffer(commandList);
	const float view[4] = { (float)output, 0.0f, 0.0f, 0.0f };
	if (mode == AntialiasingMode::SMAA && target.BlendSet)
	{
		EnvMapVulkanProfiler::Scope scope(commandBuffer, "SMAA Blend", "Antialiasing, last pass: each pixel mixed with its neighbors "
			"by the weights.");
		EnvMapVulkanRHI::DrawQuad(commandList, m_BlendPass.GetPipeline(format), { target.BlendSet.Get() }, width, height, view, sizeof(view));
		EnvMapVulkanProfiler::CountDraw(2);
	}
	else if (mode == AntialiasingMode::TAA && target.SharpenSet[target.HistoryWritten])
	{
		EnvMapVulkanProfiler::Scope scope(commandBuffer, "TAA Sharpen", "Antialiasing over the frames, last pass: the result a little "
			"sharper, since averaging softens it, without going past the colors of the pixel's neighbors.");
		EnvMapVulkanRHI::DrawQuad(commandList, m_TAASharpenPass.GetPipeline(format), { target.SharpenSet[target.HistoryWritten].Get() }, width, height,
			view, sizeof(view));
		EnvMapVulkanProfiler::CountDraw(2);
	}
	else if (mode == AntialiasingMode::FXAA && target.FXAASet)
	{
		EnvMapVulkanProfiler::Scope scope(commandBuffer, "FXAA", "Antialiasing in one pass: each pixel on a contrast edge samples the "
			"picture a little across that edge. Cheaper and softer than SMAA.");
		EnvMapVulkanRHI::DrawQuad(commandList, m_FXAAPass.GetPipeline(format), { target.FXAASet.Get() }, width, height);
		EnvMapVulkanProfiler::CountDraw(2);
	}
}
