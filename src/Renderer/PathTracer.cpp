#include "PathTracer.h"
#include "Core/EnginePaths.h"

#include "Renderer/Resources/RenderServices.h"

#include <algorithm>
#include <cmath>


static_assert(sizeof(PathTracer::Push) == 96, "layout mismatch with the PathTracePush block in PathTrace.glsl");

// FNV-1a over bytes, continued from hash
static uint64_t HashBytes(uint64_t hash, const void* data, size_t size)
{
	const unsigned char* bytes = static_cast<const unsigned char*>(data);
	for (size_t i = 0; i < size; i++)
	{
		hash = (hash ^ bytes[i]) * 1099511628211ull;
	}
	return hash;
}

void PathTracer::Create()
{
	// Without ray tracing there is nothing to trace with: the image stays a black texel (Resize)
	if (!Bindings::GetRayTracingLayout())
	{
		return;
	}
	// The shader only compiles for a device with ray tracing, so it is loaded here, not with the other shaders
	RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/PathTrace.glsl");
	m_Layout = PassHelpers::ComputeLayout::Create(1, 0, 1);
	m_Pipeline = PassHelpers::CreateComputePipeline("PathTrace", { Bindings::GetFrameLayout(), m_Layout.Layout,
		Bindings::GetTextureTableLayout(), Bindings::GetRayTracingLayout() });
}

void PathTracer::Destroy()
{
	*this = PathTracer(); // (its image, set and pipeline: freed after the frames in flight)
}

void PathTracer::Resize(uint32_t width, uint32_t height)
{
	m_Samples = 0;
	// (Without ray tracing: a texel for the composite's set, in a format every GPU can sample)
	m_Image = PassHelpers::CreateComputeTexture(m_Pipeline ? Format : RHI::Format::RGBA16_FLOAT, m_Pipeline ? std::max(width, 1u) : 1, m_Pipeline ? std::max(height, 1u) : 1, "Path tracer", 1, 0.0f);
	if (m_Pipeline)
	{
		m_ImageSet = m_Layout.CreateSet({}, { m_Image });
	}
}

void PathTracer::Record(RHI::CommandList* commandList, const PathTracerSettings& settings, const glm::mat4& viewProjection,
	const glm::mat4& projection, uint64_t sceneVersion, float skyboxLod, RHI::BindingSet* frameSet,
	const Bindings::RayTracingSets* rayTracing, bool sunShadows)
{
	if (!m_Pipeline || !m_ImageSet || !frameSet || !rayTracing)
	{
		return;
	}
	const int maxBounces = glm::clamp(settings.MaxBounces, 0, PathTracerSettings::MaxMaxBounces);
	const float maxBrightness = std::max(settings.MaxBrightness, 0.0f);

	// Everything a path depends on: when any of it changed, the samples so far are of another image
	uint64_t version = HashBytes(14695981039346656037ull, &viewProjection, sizeof(viewProjection));
	version = HashBytes(version, &sceneVersion, sizeof(sceneVersion));
	version = HashBytes(version, &maxBounces, sizeof(maxBounces));
	version = HashBytes(version, &maxBrightness, sizeof(maxBrightness));
	version = HashBytes(version, &skyboxLod, sizeof(skyboxLod));
	version = HashBytes(version, &sunShadows, sizeof(sunShadows));
	if (version != m_Version)
	{
		m_Version = version;
		m_Samples = 0;
	}

	uint32_t count = (uint32_t)glm::clamp(settings.SamplesPerFrame, 1, PathTracerSettings::MaxSamplesPerFrame);
	if (settings.MaxSamples > 0)
	{
		const uint32_t maxSamples = (uint32_t)settings.MaxSamples;
		count = m_Samples >= maxSamples ? 0 : std::min(count, maxSamples - m_Samples);
	}
	if (count == 0)
	{
		return; // finished: the image stays as it is
	}

	Push push;
	push.InverseViewProjection = glm::inverse(viewProjection);
	push.Counts = glm::ivec4((int)m_Samples, (int)count, maxBounces, 0);
	// The angle a pixel covers: the view's height at distance 1 is 2 / P[1][1]
	const float pixelAngle = 2.0f / (std::abs(projection[1][1]) * (float)std::max(GetHeight(), 1u));
	push.Params = glm::vec4(sunShadows ? 1.0f : 0.0f, maxBrightness, skyboxLod, pixelAngle);

	commandList->ClearState(); // (nothing kept from the pass before)
	PassHelpers::DispatchOver(commandList, m_Pipeline.Get(), { frameSet, m_ImageSet.Get(), rayTracing->Textures, rayTracing->Scene }, &push, sizeof(push),
		GetWidth(), GetHeight());

	m_Samples += count;
}
