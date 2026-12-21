#include "EnvMapVulkanReflections.h"
#include "Core/EnginePaths.h"

#include "EnvMapVulkanGBuffer.h"
#include "H2M/Renderer/RendererH2M.h"

#include <algorithm>
#include <cmath>
#include <vector>


static_assert(sizeof(EnvMapVulkanReflections::TracePush) == 112, "layout mismatch with the ReflectionTracePush block in ReflectionTrace.glsl");
static_assert(sizeof(EnvMapVulkanReflections::ResolvePush) == 32, "layout mismatch with the ReflectionResolvePush block in ReflectionResolve.glsl");

void EnvMapVulkanReflections::Create()
{
	m_None = EnvMapVulkanRHI::CreateComputeTexture(Format, 1, 1, "Reflections: none", 1, 0.0f);

	// Without ray tracing there is nothing to trace with: the reflection image stays empty
	if (!EnvMapVulkanBindings::GetRayTracingLayout())
	{
		return;
	}
	// The trace only compiles for a device with ray tracing, so it is loaded here, not with the other shaders. Every pass
	// reads single texels and weighs them itself, and the mesh shaders read their own pixel: no samplers of their own
	H2M::RendererH2M::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ReflectionTrace.glsl");
	m_TraceLayout = EnvMapVulkanRHI::ComputeLayout::Create(1, 2, 2);
	m_TracePipeline = EnvMapVulkanRHI::CreateComputePipeline("ReflectionTrace", { EnvMapVulkanBindings::GetFrameLayout(), m_TraceLayout.Layout,
		EnvMapVulkanBindings::GetTextureTableLayout(), EnvMapVulkanBindings::GetRayTracingLayout() });
	m_ResolveLayout = EnvMapVulkanRHI::ComputeLayout::Create(0, 4, 1);
	m_ResolvePipeline = EnvMapVulkanRHI::CreateComputePipeline("ReflectionResolve", { m_ResolveLayout.Layout });
	m_TemporalFilter.Create("TemporalFilter_RGBA16F", Format);
}

void EnvMapVulkanReflections::Destroy()
{
	*this = EnvMapVulkanReflections(); // (its textures, sets and pipelines: freed after the frames in flight)
}

void EnvMapVulkanReflections::Resize(const EnvMapVulkanGBuffer& gbuffer, bool halfResolution)
{
	m_Scale = halfResolution ? 2 : 1;
	if (!gbuffer.IsValid() || !m_TracePipeline)
	{
		return;
	}
	m_FullWidth = gbuffer.GetWidth();
	m_FullHeight = gbuffer.GetHeight();
	// A half-size pixel stands for the full-size pixel at twice its coordinates: an odd size rounds up
	m_Width = (m_FullWidth + m_Scale - 1) / m_Scale;
	m_Height = (m_FullHeight + m_Scale - 1) / m_Scale;

	m_Raw = EnvMapVulkanRHI::CreateComputeTexture(Format, m_Width, m_Height, "Reflections: raw", 1, 0.0f);
	m_Depth = EnvMapVulkanRHI::CreateComputeTexture(DepthFormat, m_Width, m_Height, "Reflections: linear depth");
	m_Reflection = EnvMapVulkanRHI::CreateComputeTexture(Format, m_FullWidth, m_FullHeight, "Reflections", 1, 0.0f);
	m_IsEmpty = true;
	m_TemporalFilter.Resize(m_Width, m_Height);
	CreateBindingSets(gbuffer);
}

void EnvMapVulkanReflections::CreateBindingSets(const EnvMapVulkanGBuffer& gbuffer)
{
	RHI::Texture* sceneDepth = gbuffer.GetDepthTexture();
	RHI::Texture* normalRoughness = gbuffer.GetNormalRoughnessTexture();
	m_TraceSet = m_TraceLayout.CreateSet({ sceneDepth, normalRoughness }, { m_Raw, m_Depth });
	RHI::Texture* resolveSources[ResolveSetCount] = { m_Raw.Get(), m_TemporalFilter.GetHistory(0), m_TemporalFilter.GetHistory(1) };
	for (uint32_t i = 0; i < ResolveSetCount; i++)
	{
		m_ResolveSets[i] = m_ResolveLayout.CreateSet({ resolveSources[i], m_Depth, sceneDepth, normalRoughness }, { m_Reflection });
	}
	m_TemporalFilter.SetInputs(m_Raw.Get(), m_Depth.Get(), gbuffer.GetMotionTexture());
}

void EnvMapVulkanReflections::Record(RHI::CommandList* commandList, const EnvMapVulkanReflectionSettings& settings, EnvMapVulkanGBuffer& gbuffer,
	const glm::mat4& viewProjection, const glm::mat4& projection, const glm::vec3& cameraPosition, Stage stage,
	RHI::BindingSet* frameSet, const EnvMapVulkanBindings::RayTracingSets* rayTracing, bool sunShadows)
{
	(void)gbuffer; // (its textures are in the sets: Resize)
	m_Traced = false;
	if (!m_Reflection)
	{
		return;
	}

	if (!settings.Enabled || !rayTracing || !frameSet)
	{
		// The mesh shaders read the reflection image whatever the setting: empty is "the environment's reflection"
		if (!m_IsEmpty)
		{
			commandList->ClearTextureFloat(m_Reflection.Get(), RHI::AllSubresources, RHI::Color());
			commandList->SetTextureState(m_Reflection.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
			commandList->CommitBarriers();
			m_IsEmpty = true;
		}
		m_TemporalFilter.Reset();
		return;
	}
	m_IsEmpty = false;
	m_Traced = true;

	const bool temporal = settings.Temporal && stage == Stage::Final;
	m_Frame = temporal ? (m_Frame + 1) % 1024 : 0; // without the temporal filter the noise stands still: no flicker
	const float maxRoughness = glm::clamp(settings.MaxRoughness, EnvMapVulkanReflectionSettings::MinMaxRoughness, EnvMapVulkanReflectionSettings::MaxMaxRoughness);

	TracePush tracePush;
	tracePush.InverseViewProjection = glm::inverse(viewProjection);
	tracePush.CameraPosition = glm::vec4(cameraPosition, (float)m_Frame);
	// The angle a full-size pixel covers: the view's height at distance 1 is 2 / P[1][1]
	const float pixelAngle = 2.0f / (std::abs(projection[1][1]) * (float)std::max(m_FullHeight, 1u));
	tracePush.Params = glm::vec4(maxRoughness, (float)m_Scale, sunShadows ? 1.0f : 0.0f, pixelAngle);
	tracePush.Depth = glm::vec4(projection[2][2], projection[3][2], projection[2][3], 0.0f);
	ResolvePush resolvePush;
	resolvePush.Params = glm::vec4(maxRoughness, (float)m_Scale, settings.Denoise && stage == Stage::Final ? 1.0f : 0.0f, 0.0f);
	resolvePush.Depth = tracePush.Depth;

	commandList->ClearState(); // (the frame's Vulkan commands before it bound their own)

	// 1. The rays: the per-frame set, the pass's own set, the ray tracing sets
	EnvMapVulkanRHI::DispatchOver(commandList, m_TracePipeline.Get(), { frameSet, m_TraceSet.Get(), rayTracing->Textures, rayTracing->Scene },
		&tracePush, sizeof(tracePush), m_Width, m_Height);

	// 2. Averaged over the frames
	uint32_t resolveSource = ResolveRaw;
	if (temporal)
	{
		m_TemporalFilter.Record(commandList);
		resolveSource = ResolveHistory0 + m_TemporalFilter.GetResultIndex();
	}
	else
	{
		m_TemporalFilter.Reset();
	}

	// 3. To the viewport's size
	EnvMapVulkanRHI::DispatchOver(commandList, m_ResolvePipeline.Get(), { m_ResolveSets[resolveSource].Get() }, &resolvePush, sizeof(resolvePush),
		m_FullWidth, m_FullHeight);

	// The reflection image for the scene pass's mesh shaders
	commandList->SetTextureState(m_Reflection.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}
