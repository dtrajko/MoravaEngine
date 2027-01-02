#include "Quality.h"

#include "Core/Log.h"
#include "RHI/GpuFeatures.h"

#include <algorithm>
#include <cstdio>
#include <iterator>


// What a tier's frame costs the reference GPU, the RTX 3070 Ti (speed 100). Measured 2026-12-30 with the heaviest scene there is
// (Outpost's BaseNight, the view it starts with, Vulkan, 1280 x 720 and 2560 x 1440), a line through both: 1.40 and 2.13 ms, 1.41 and
// 4.63 ms, 2.30 and 7.35 ms. Racing's Circuit costs less than half of it
struct TierCost
{
	QualityTier Tier;
	float FixedMs;          // whatever the size: the shadow maps, the light of the probes
	float MsPerMegapixel;
	float RayTracingShare;  // the part of it that rays take
	uint64_t Memory;        // the smallest GPU memory for it: it uses 1.1 GB (Medium) and 1.4 GB (High) at 1600 x 900, and larger pictures and other programs want some
};
static constexpr uint64_t GB = 1024ull * 1024 * 1024;
// (A card sold with 4 GB says 3.8 or so: the limits are for those with 4 and with 2)
static constexpr TierCost TierCosts[] = {
	{ QualityTier::High, 0.62f, 1.82f, 0.3f, 7 * GB / 2 },
	{ QualityTier::Medium, 0.33f, 1.16f, 0.0f, 7 * GB / 4 },
	{ QualityTier::Low, 1.15f, 0.26f, 0.0f, 0 },
	// Only for phones. Measured 2027-01-01 on a Mali-G57 MC2 (speed 1.3) with the Sample's Level1 at 2400 x 1080, and converted
	{ QualityTier::Mobile, 0.08f, 0.24f, 0.0f, 0 },
	{ QualityTier::MobileLow, 0.08f, 0.12f, 0.0f, 0 },
};
// Of a sixtieth of a second, 16.7 ms: the rest is for heavier views than the one the costs were measured in
static constexpr float FrameBudgetMs = 10.0f;
// On a phone of a thirtieth, 33.3 ms (ProjectWindow::PhoneFrameRateLimit)
static constexpr float PhoneFrameBudgetMs = 25.0f;
// A GPU in the processor shares its power with it, and was measured while the processor had nothing to do
static constexpr float SharedPowerFactor = 0.75f;

float Quality::EstimateGpuMs(QualityTier tier, const QualityGPU& gpu)
{
	const TierCost* cost = std::find_if(std::begin(TierCosts), std::end(TierCosts), [&](const TierCost& entry) { return entry.Tier == tier; });
	if (cost == std::end(TierCosts) || gpu.Speed <= 0.0f)
	{
		return 0.0f;
	}
	const float power = gpu.Discrete ? 1.0f : SharedPowerFactor;
	const float speed = gpu.Speed * power;
	const float raySpeed = gpu.RayTracingSpeed > 0.0f ? gpu.RayTracingSpeed * power : speed;
	const float referenceMs = cost->FixedMs + cost->MsPerMegapixel * (float)gpu.Pixels * 1e-6f;
	return referenceMs * ((1.0f - cost->RayTracingShare) * 100.0f / speed + cost->RayTracingShare * 100.0f / raySpeed);
}

QualityTier Quality::ChooseTier(const QualityGPU& gpu)
{
	if (gpu.Speed <= 0.0f || gpu.Pixels == 0)
	{
		return gpu.Phone ? QualityTier::MobileLow : !gpu.Discrete ? QualityTier::Low : gpu.RayTracing ? QualityTier::High : QualityTier::Medium;
	}
	const float budget = gpu.Phone ? PhoneFrameBudgetMs : FrameBudgetMs;
	for (const TierCost& cost : TierCosts)
	{
		if (IsMobileTier(cost.Tier) && !gpu.Phone)
		{
			continue;
		}
		const bool hasRays = cost.RayTracingShare == 0.0f || gpu.RayTracing;
		const bool hasMemory = gpu.Memory == 0 || gpu.Memory >= cost.Memory;
		if (hasRays && hasMemory && EstimateGpuMs(cost.Tier, gpu) <= budget)
		{
			return cost.Tier;
		}
	}
	return gpu.Phone ? QualityTier::MobileLow : QualityTier::Low;
}

std::string Quality::DescribeChoice(const QualityGPU& gpu)
{
	std::string text = std::string(gpu.Phone ? "a phone's" : gpu.Discrete ? "a graphics card" : "in the processor") + (gpu.RayTracing ? ", with ray tracing" : ", without ray tracing");
	if (gpu.Speed <= 0.0f || gpu.Pixels == 0)
	{
		return text + ", its speed not measured";
	}
	char numbers[160];
	std::snprintf(numbers, sizeof(numbers), ", speed %.0f, %.1f GB, %.1f million pixels: a frame in about %.1f ms (High), %.1f ms (Medium), %.1f ms (Low)", gpu.Speed,
		(double)gpu.Memory / (double)GB, (double)gpu.Pixels * 1e-6, EstimateGpuMs(QualityTier::High, gpu), EstimateGpuMs(QualityTier::Medium, gpu),
		EstimateGpuMs(QualityTier::Low, gpu));
	text += numbers;
	if (gpu.Phone)
	{
		std::snprintf(numbers, sizeof(numbers), ", %.1f ms (Mobile), %.1f ms (MobileLow)", EstimateGpuMs(QualityTier::Mobile, gpu), EstimateGpuMs(QualityTier::MobileLow, gpu));
		text += numbers;
	}
	return text;
}

bool Quality::SelfTest()
{
	constexpr uint64_t FullHD = 1920 * 1080, QHD = 2560 * 1440, UHD = 3840 * 2160;
	struct Test
	{
		const char* Name;
		QualityGPU GPU; // ray tracing, a card, speed, ray tracing speed, memory, pixels, a phone
		QualityTier Expected;
	};
	const Test tests[] = {
		{ "a card with ray tracing, not measured", { true, true, 0, 0, 8 * GB, FullHD }, QualityTier::High },
		{ "a card without it, not measured", { false, true, 0, 0, 6 * GB, FullHD }, QualityTier::Medium },
		{ "in the processor, not measured", { true, false, 0, 0, 8 * GB, FullHD }, QualityTier::Low },
		{ "the reference card", { true, true, 100, 100, 8 * GB, FullHD }, QualityTier::High },
		{ "the reference card, 2560 x 1440", { true, true, 100, 100, 8 * GB, QHD }, QualityTier::High },
		{ "the reference card, 3840 x 2160", { true, true, 100, 100, 8 * GB, UHD }, QualityTier::Medium },
		{ "a card twice as fast, 3840 x 2160", { true, true, 200, 200, 16 * GB, UHD }, QualityTier::High },
		{ "a fast card without ray tracing", { false, true, 100, 0, 11 * GB, FullHD }, QualityTier::Medium },
		{ "a small card with ray tracing", { true, true, 35, 30, 4 * GB, FullHD }, QualityTier::Medium },
		{ "fast enough, but slow with rays", { true, true, 50, 15, 8 * GB, FullHD }, QualityTier::Medium },
		{ "fast enough, but with little memory", { true, true, 100, 100, 3 * GB, FullHD }, QualityTier::Medium },
		{ "a card of 4 GB, as it says", { true, true, 60, 50, 3900ull * 1024 * 1024, FullHD }, QualityTier::High },
		{ "an old card", { false, true, 8, 0, 2 * GB, FullHD }, QualityTier::Low },
		{ "a small GPU in the processor", { false, false, 6, 0, 8 * GB, FullHD }, QualityTier::Low },
		{ "a large GPU in the processor", { true, false, 45, 40, 16 * GB, FullHD }, QualityTier::Medium },
		{ "a phone, not measured", { false, false, 0, 0, 8 * GB, 2400 * 1080, true }, QualityTier::MobileLow },
		{ "a cheap phone (the Mali-G57 MC2)", { false, false, 1.3f, 0, 8 * GB, 2400 * 1080, true }, QualityTier::MobileLow },
		{ "a phone three times as fast", { false, false, 4, 0, 8 * GB, 2400 * 1080, true }, QualityTier::Mobile },
		{ "one of the fastest phones", { true, false, 12, 8, 12 * GB, 2400 * 1080, true }, QualityTier::Low },
	};
	bool passed = true;
	for (const Test& test : tests)
	{
		const QualityTier tier = ChooseTier(test.GPU);
		if (tier != test.Expected)
		{
			Log::GetLogger()->error("Quality self-test failed: {0}: {1} instead of {2} ({3})", test.Name, GetQualityTierName(tier), GetQualityTierName(test.Expected),
				DescribeChoice(test.GPU));
			passed = false;
		}
	}
	if (passed)
	{
		Log::GetLogger()->info("Quality self-test passed ({0} made-up GPUs)", std::size(tests));
	}
	return passed;
}


// What the two tiers for phones have less than Low
static void ApplyMobile(bool low, RenderSettings& settings)
{
	settings.SimpleLighting = true;
	settings.ShadowsInTurn = true;
	// A phone's GPU is slow with triangles (docs/android/Android_Export_Plan.html, #phase-4-3-built)
	settings.LeastFarCaster = 6.0f;
	settings.ShadowModelLod = 1;
	settings.TerrainLodScale = 1.5f;
	settings.LeastMeshPixels = 3.0f;
	settings.SkipPrepass = true;
	settings.SimpleUpscaling = true;
	settings.SmallBloom = true;
	settings.WaterCaustics = false;
	settings.WaterReflection = false;
	settings.ShadowedPointLights = 0;
	settings.ShadowedSpotLights = low ? 0 : 1;
	settings.RenderTextureInterval = low ? 8 : 4;
	settings.RenderTextureScale = 0.5f;
	settings.ProbeUpdateScale = 0.1f;
	settings.ModelLodScale = 0.3f;
	if (low)
	{
		settings.RenderScale = 0.5f;
		settings.Bloom.Enabled = false;
		settings.ParticleScale = 0.25f;
	}
}

RenderSettings Quality::Apply(QualityTier tier, const RenderSettings& scene)
{
	RenderSettings settings = scene;
	switch (tier)
	{
		case QualityTier::Ultra:
			settings.Shadows.Resolution = std::min(scene.Shadows.Resolution * 2, 4096u);
			settings.LocalShadows.SpotResolution = std::min(scene.LocalShadows.SpotResolution * 2, 2048u);
			settings.LocalShadows.PointResolution = std::min(scene.LocalShadows.PointResolution * 2, 1024u);
			settings.Reflections.HalfResolution = false;
			settings.AmbientOcclusion.HalfResolution = false;
			settings.ProbeUpdateScale = 2.0f;
			settings.VolumetricLightSteps = 48;
			break;
		case QualityTier::High:
		case QualityTier::Auto:
			break;
		case QualityTier::Medium:
			settings.RayTracing = false;
			settings.Shadows.Resolution = std::max(scene.Shadows.Resolution / 2, 1024u);
			settings.LocalShadows.SpotResolution = std::max(scene.LocalShadows.SpotResolution / 2, 512u);
			settings.LocalShadows.PointResolution = std::max(scene.LocalShadows.PointResolution / 2, 256u);
			settings.AmbientOcclusion.HalfResolution = true;
			settings.Reflections.HalfResolution = true; // (in screen space)
			settings.ProbeUpdateScale = 0.5f;
			settings.ModelLodScale = 0.6f;
			settings.VolumetricLightSteps = 20;
			settings.ShadowedSpotLights = 4;
			settings.ShadowedPointLights = 2;
			break;
		case QualityTier::MobileLow:
		case QualityTier::Mobile:
		case QualityTier::Low:
			settings.RayTracing = false;
			settings.Shadows.Resolution = 1024;
			settings.LocalShadows.SpotResolution = 512;
			settings.LocalShadows.PointResolution = 256;
			settings.AmbientOcclusion.Enabled = false;
			settings.Reflections.ScreenSpace = false; // the environment's
			if (settings.Antialiasing == AntialiasingMode::SMAA || settings.Antialiasing == AntialiasingMode::TAA)
			{
				settings.Antialiasing = AntialiasingMode::FXAA;
			}
			settings.RenderScale = 0.75f; // a little over half the pixels
			settings.ProbeUpdateScale = 0.25f;
			settings.ParticleScale = 0.5f;
			settings.ModelLodScale = 0.4f;
			settings.VolumetricLightSteps = 0;
			settings.ShadowedSpotLights = 2;
			settings.ShadowedPointLights = 1;
			if (IsMobileTier(tier))
			{
				ApplyMobile(tier == QualityTier::MobileLow, settings);
			}
			break;
	}
	if (RHI::IsBasicLevel()) // (whatever the tier: the shaders have none of it)
	{
		settings.RayTracing = false;
		settings.AmbientOcclusion.Enabled = false;
		settings.Reflections.ScreenSpace = false;
		settings.ShadowedPointLights = 0;
	}
	return settings;
}

bool Quality::HasReducedTextures(QualityTier tier)
{
	return tier == QualityTier::Low || IsMobileTier(tier);
}

const char* Quality::Describe(QualityTier tier)
{
	switch (tier)
	{
		case QualityTier::Ultra:  return "larger shadow maps, full-resolution ray-traced effects";
		case QualityTier::High:   return "the scenes as they were made";
		case QualityTier::Medium: return "no ray tracing (screen-space reflections), smaller shadow maps, fewer lamps' shadows";
		case QualityTier::Low:    return "drawn at 75 % of the size, no ray tracing, the sky's reflections only, small shadow maps, the nearest lamps' shadows, no ambient occlusion, no light beams in the air, FXAA, half the particles, smaller textures (from the next scene on)";
		case QualityTier::Mobile: return "as Low, for a phone's GPU: simple lighting and upscaling, a smaller bloom, no caustics or mirrored scene in the water, one spot light's shadows, other cameras' pictures every 4th frame";
		case QualityTier::MobileLow: return "as Mobile at half the size, without bloom, with the sun's shadows only, other cameras' pictures every 8th frame";
		case QualityTier::Auto:   return "the scenes as they were made";
	}
	return "";
}
