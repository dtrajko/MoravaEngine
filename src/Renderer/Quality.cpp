#include "Quality.h"

#include <algorithm>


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
			break;
	}
	return settings;
}

const char* Quality::Describe(QualityTier tier)
{
	switch (tier)
	{
		case QualityTier::Ultra:  return "larger shadow maps, full-resolution ray-traced effects";
		case QualityTier::High:   return "the scenes as they were made";
		case QualityTier::Medium: return "no ray tracing (screen-space reflections), smaller shadow maps, fewer lamps' shadows";
		case QualityTier::Low:    return "drawn at 75 % of the size, no ray tracing, the sky's reflections only, small shadow maps, the nearest lamps' shadows, no ambient occlusion, no light beams in the air, FXAA, half the particles";
		case QualityTier::Auto:   return "the scenes as they were made";
	}
	return "";
}
