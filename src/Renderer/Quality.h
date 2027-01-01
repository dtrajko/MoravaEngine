#pragma once

#include "RenderSettings.h"

#include "Renderer/QualityTier.h"

#include <cstdint>
#include <string>


/**
 * The quality tiers (docs/engine/Game_Engine_Runtime_Guide.html, 11.4): a scene's render settings as a tier draws them. The
 * scene keeps its own; the renderer applies the tier to its copy each frame (Renderer::SetQualityTier).
 *
 *   Ultra   sun shadow maps twice as large (at most 4096), the local lights' too, ray-traced reflections and ambient
 *           occlusion at full resolution, the probes updated twice as fast
 *   High    the scene as it was made (the editor shows it so)
 *   Medium  no ray tracing (screen-space ambient occlusion and reflections, probes captured by drawing),
 *           shadow maps half as large (at least 1024, 512, 256), the probes updated half as fast, the models' coarser levels
 *           of detail from 0.6 of their distances, the nearest 2 spot and 2 point lights' shadows (of 4)
 *   Low     drawn at 75 % of the view's width and height and scaled up (the player can choose another render scale), as Medium, with the smallest shadow maps, no ambient occlusion, FXAA for SMAA and TAA, the probes updated at a
 *           quarter of the speed, the models' coarser levels from 0.4 of their distances, the nearest lamps' shadows only,
 *           material maps of at most 1024 pixels
 *   Mobile  for a phone's GPU, or one as weak in a computer: as Low, with simple lighting (fewer texture lookups in a lit
 *           pixel), the picture enlarged in one cheap pass, a smaller bloom, no caustics and no mirrored scene in the water, one
 *           spot light's shadows, and the pictures of other cameras (render textures) smaller and drawn every 4th frame
 *   MobileLow  the same at half the view's width and height, without bloom, with the sun's shadows only, render textures every 8th frame
 *
 * A GPU without ray tracing draws High and Ultra without it, as it draws every scene. One that only the renderer's Basic level
 * runs on (RHI/GpuFeatures.h) draws every tier without ambient occlusion, reflections and point lights' shadows.
 */

// What the GPU can do, for Auto
struct QualityGPU
{
	bool RayTracing = false;      // the renderer traces rays on it (not turned off with --no-ray-tracing)
	bool Discrete = false;        // a graphics card of its own, not one in the processor
	float Speed = 0.0f;           // as measured (RHI/GpuSpeed.h; 0: not measured)
	float RayTracingSpeed = 0.0f; // the same (0: not measured)
	uint64_t Memory = 0;          // bytes (0: not known)
	uint64_t Pixels = 0;          // of the picture it draws
	bool Phone = false;           // a phone's or a tablet's
};

namespace Quality
{
	// Auto's tier: the highest one whose frames the GPU should finish in time for 60 a second, by its measured speed, its memory
	// and the number of pixels. A guess: a scene can be heavier than the ones it was made with, and the player can always choose
	// another. High needs ray tracing. Ultra is never picked: it is the player's choice. Not measured: High on a graphics card
	// with ray tracing, Medium on one without it, Low on a GPU in the processor. On a phone for 30 frames a second, and the
	// two Mobile tiers too (the lowest when it isn't measured, or too slow for all of them)
	QualityTier ChooseTier(const QualityGPU& gpu);
	// The same with what it was decided by, for the log
	std::string DescribeChoice(const QualityGPU& gpu);
	// What a frame should take on that GPU (ms; 0: not measured)
	float EstimateGpuMs(QualityTier tier, const QualityGPU& gpu);
	// ChooseTier with GPUs nobody here has (false: a wrong choice, logged)
	bool SelfTest();

	// The settings the tier draws a scene's settings with (Auto: as High)
	RenderSettings Apply(QualityTier tier, const RenderSettings& scene);

	// Low and below: smaller textures (Renderer::SetReducedTextures), from the next scene opened on
	bool HasReducedTextures(QualityTier tier);

	// What the tier changes, in a few words (the log)
	const char* Describe(QualityTier tier);
}
