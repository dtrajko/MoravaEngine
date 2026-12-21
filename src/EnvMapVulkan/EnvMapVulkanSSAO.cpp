#include "EnvMapVulkanSSAO.h"
#include "Core/EnginePaths.h"

#include "EnvMapVulkanGBuffer.h"
#include "H2M/Renderer/RendererH2M.h"

#include <algorithm>
#include <vector>


static_assert(sizeof(EnvMapVulkanSSAO::Push) == 128, "layout mismatch with the SSAOPush block in Include/SSAO.glslh");

void EnvMapVulkanSSAO::Pass::Create(const char* shaderName, uint32_t textures, std::initializer_list<EnvMapVulkanRHI::SharedSampler> samplers, bool rayTracing)
{
	Layout = EnvMapVulkanRHI::ComputeLayout::Create(0, textures, 1, samplers);
	std::vector<RHI::BindingLayoutHandle> layouts = { Layout.Layout };
	if (rayTracing)
	{
		layouts.push_back(EnvMapVulkanBindings::GetTextureTableLayout());
		layouts.push_back(EnvMapVulkanBindings::GetRayTracingLayout());
	}
	Pipeline = EnvMapVulkanRHI::CreateComputePipeline(shaderName, layouts);
}

void EnvMapVulkanSSAO::Create()
{
	using EnvMapVulkanRHI::SharedSampler;
	m_White = EnvMapVulkanRHI::CreateComputeTexture(AOFormat, 1, 1, "Ambient occlusion: none");

	// Every pass reads single texels and weighs them itself; GTAO picks a level of the depth too (the nearest sampler)
	m_DepthPass.Create("SSAODepth", 1);
	m_DepthMipPass.Create("SSAODepthMip", 1);
	m_GTAOPass.Create("SSAOGTAO", 2, { SharedSampler::NearestClamp });
	m_DenoisePass.Create("SSAODenoise", 3);
	m_UpsamplePass.Create("SSAOUpsample", 3);
	m_TemporalFilter.Create("TemporalFilter_R8", AOFormat);

	// The ray-traced occlusion: a shader that only compiles for a device with ray tracing, so it is loaded here
	if (EnvMapVulkanBindings::GetRayTracingLayout())
	{
		H2M::RendererH2M::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/SSAORayTraced.glsl");
		m_RayTracedPass.Create("SSAORayTraced", 2, { SharedSampler::LinearRepeat }, true);
	}
}

void EnvMapVulkanSSAO::Destroy()
{
	*this = EnvMapVulkanSSAO(); // (its textures, sets and pipelines: freed after the frames in flight)
}

void EnvMapVulkanSSAO::Resize(const EnvMapVulkanGBuffer& gbuffer, bool halfResolution)
{
	if (!gbuffer.IsValid())
	{
		return;
	}
	m_Scale = halfResolution ? 2 : 1;
	m_FullWidth = gbuffer.GetWidth();
	m_FullHeight = gbuffer.GetHeight();
	// A half-size pixel stands for the full-size pixel at twice its coordinates: an odd size rounds up
	m_Width = (m_FullWidth + m_Scale - 1) / m_Scale;
	m_Height = (m_FullHeight + m_Scale - 1) / m_Scale;
	m_DepthLevels = 1;
	while (m_DepthLevels < MaxDepthLevels && (std::max(m_Width, m_Height) >> m_DepthLevels) > 0)
	{
		m_DepthLevels++;
	}

	m_Depth = EnvMapVulkanRHI::CreateComputeTexture(DepthFormat, m_Width, m_Height, "Ambient occlusion: linear depth", m_DepthLevels);
	m_Raw = EnvMapVulkanRHI::CreateComputeTexture(AOFormat, m_Width, m_Height, "Ambient occlusion: raw");
	m_Denoised = EnvMapVulkanRHI::CreateComputeTexture(AOFormat, m_Width, m_Height, "Ambient occlusion: denoised");
	m_AO = EnvMapVulkanRHI::CreateComputeTexture(AOFormat, m_FullWidth, m_FullHeight, "Ambient occlusion");
	m_AOIsWhite = true;
	m_TemporalFilter.Resize(m_Width, m_Height);
	CreateBindingSets(gbuffer);
}

void EnvMapVulkanSSAO::CreateBindingSets(const EnvMapVulkanGBuffer& gbuffer)
{
	RHI::Texture* sceneDepth = gbuffer.GetDepthTexture();
	RHI::Texture* normalRoughness = gbuffer.GetNormalRoughnessTexture();
	m_DepthSet = m_DepthPass.Layout.CreateSet({ sceneDepth }, { EnvMapVulkanRHI::ComputeTexture(m_Depth, 0) });
	for (uint32_t level = 1; level < MaxDepthLevels; level++)
	{
		m_DepthMipSets[level - 1] = level < m_DepthLevels ? m_DepthMipPass.Layout.CreateSet({ EnvMapVulkanRHI::ComputeTexture(m_Depth, level - 1) },
			{ EnvMapVulkanRHI::ComputeTexture(m_Depth, level) }) : nullptr;
	}
	m_GTAOSet = m_GTAOPass.Layout.CreateSet({ m_Depth, normalRoughness }, { m_Raw });
	if (m_RayTracedPass.Pipeline)
	{
		m_RayTracedSet = m_RayTracedPass.Layout.CreateSet({ m_Depth, normalRoughness }, { m_Raw });
	}
	m_DenoiseSet = m_DenoisePass.Layout.CreateSet({ m_Raw, m_Depth, normalRoughness }, { m_Denoised });
	RHI::Texture* upsampleSources[UpsampleSetCount] = { m_Raw.Get(), m_Denoised.Get(), m_TemporalFilter.GetHistory(0), m_TemporalFilter.GetHistory(1) };
	for (uint32_t i = 0; i < UpsampleSetCount; i++)
	{
		m_UpsampleSets[i] = m_UpsamplePass.Layout.CreateSet({ upsampleSources[i], m_Depth, sceneDepth }, { m_AO });
	}
	m_TemporalFilter.SetInputs(m_Denoised.Get(), m_Depth.Get(), gbuffer.GetMotionTexture());
}

void EnvMapVulkanSSAO::Record(RHI::CommandList* commandList, const EnvMapVulkanSSAOSettings& settings, EnvMapVulkanGBuffer& gbuffer,
	const glm::mat4& view, const glm::mat4& projection, Stage stage, const EnvMapVulkanBindings::RayTracingSets* rayTracing)
{
	(void)gbuffer; // (its textures are in the sets: Resize)
	if (!m_AO)
	{
		return;
	}
	m_RayTraced = settings.Enabled && settings.RayTraced && rayTracing && m_RayTracedPass.Pipeline;

	if (!settings.Enabled)
	{
		// The mesh shaders read the AO image whatever the setting: white is "no occlusion"
		if (!m_AOIsWhite)
		{
			commandList->ClearTextureFloat(m_AO.Get(), RHI::AllSubresources, RHI::Color(1.0f, 1.0f, 1.0f, 1.0f));
			commandList->SetTextureState(m_AO.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
			commandList->CommitBarriers();
			m_AOIsWhite = true;
		}
		m_TemporalFilter.Reset();
		return;
	}
	m_AOIsWhite = false;

	const bool temporal = settings.Temporal && stage == Stage::Final;
	m_Frame = temporal ? (m_Frame + 1) % 64 : 0; // without the temporal filter the noise stands still: no flicker

	Push push;
	push.View = view;
	push.Projection = glm::vec4(projection[0][0] * 0.5f, projection[1][1] * 0.5f, projection[2][3], (float)m_Scale);
	push.Depth = glm::vec4(projection[2][2], projection[3][2], 0.0f, 0.0f);
	push.Params = glm::vec4(std::max(settings.Radius, 0.01f), settings.Power, settings.Falloff, (float)m_Frame);
	push.Counts = glm::ivec4(glm::clamp(settings.Slices, 1, EnvMapVulkanSSAOSettings::MaxSlices),
		glm::clamp(settings.Steps, 1, EnvMapVulkanSSAOSettings::MaxSteps), (int)m_DepthLevels, 0);

	commandList->ClearState(); // (the frame's Vulkan commands before it bound their own)
	auto dispatch = [commandList, &push](const Pass& pass, const RHI::BindingSetHandle& set, uint32_t width, uint32_t height)
	{
		EnvMapVulkanRHI::DispatchOver(commandList, pass.Pipeline.Get(), { set.Get() }, &push, sizeof(push), width, height);
	};

	dispatch(m_DepthPass, m_DepthSet, m_Width, m_Height);
	if (m_RayTraced)
	{
		// Rays against the scene's geometry: the depth's smaller levels aren't needed (they are GTAO's far lookups)
		push.Counts.x = glm::clamp(settings.Rays, 1, EnvMapVulkanSSAOSettings::MaxRays);
		EnvMapVulkanRHI::DispatchOver(commandList, m_RayTracedPass.Pipeline.Get(), { m_RayTracedSet.Get(), rayTracing->Textures, rayTracing->Scene },
			&push, sizeof(push), m_Width, m_Height);
	}
	else
	{
		for (uint32_t level = 1; level < m_DepthLevels; level++)
		{
			dispatch(m_DepthMipPass, m_DepthMipSets[level - 1], std::max(m_Width >> level, 1u), std::max(m_Height >> level, 1u));
		}
		dispatch(m_GTAOPass, m_GTAOSet, m_Width, m_Height);
	}

	push.Counts.w = settings.Denoise ? 1 : 0;
	dispatch(m_DenoisePass, m_DenoiseSet, m_Width, m_Height);

	uint32_t upsampleSource = stage == Stage::Raw ? UpsampleRaw : UpsampleDenoised;
	if (temporal)
	{
		m_TemporalFilter.Record(commandList);
		upsampleSource = UpsampleHistory0 + m_TemporalFilter.GetResultIndex();
	}
	else
	{
		m_TemporalFilter.Reset();
	}

	dispatch(m_UpsamplePass, m_UpsampleSets[upsampleSource], m_FullWidth, m_FullHeight);

	// The AO image for the scene pass's mesh shaders
	commandList->SetTextureState(m_AO.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}
