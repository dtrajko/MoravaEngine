#pragma once

#include "AntialiasingMode.h"
#include "Reflections.h"
#include "Shadows.h"
#include "SSAO.h"

#include <yaml-cpp/yaml.h>


// Bloom: the bright parts of the scene are downsampled into a chain of half-resolution levels and upsampled back, which
// spreads them into a wide glow that the viewport composite adds to the scene.
struct BloomSettings
{
	bool Enabled = true;
	float Threshold = 1.0f;     // brightness (after exposure) where bloom starts
	float Knee = 0.1f;          // soft transition below the threshold
	float UpsampleScale = 1.0f; // radius of the upsample filter: larger values spread the glow further
	float Intensity = 1.0f;
	bool DirtEnabled = false;   // lens dirt on/off (the texture and intensity are kept)
	float DirtIntensity = 1.0f; // lens dirt texture, lit by the bloom
};

/**
 * How the renderer draws a scene: the settings saved with it (the RenderSettings map of an .mscene file). The editor's
 * panels change them, the renderer only reads them.
 *
 * The shadow map resolutions are the sizes asked for: the renderer recreates a map at the start of the next frame when
 * its size differs (its descriptor can't change while a recorded frame uses it).
 */
struct RenderSettings
{
	ShadowSettings Shadows;           // the sun's
	LocalShadowSettings LocalShadows; // the spot and point lights'
	bool RayTracing = true;                       // where the GPU can: off, everything falls back to its raster way
	ReflectionSettings Reflections;
	SSAOSettings AmbientOcclusion;
	BloomSettings Bloom;
	AntialiasingMode Antialiasing = AntialiasingMode::SMAA; // a new scene's; a scene saved without it: Off
	// Not saved: the quality tier's (Quality). The probe volume's probes updated per frame, times this
	float ProbeUpdateScale = 1.0f;
	// Not saved: the quality tier's. The particles the emitters start, and their slices of the pool, times this
	float ParticleScale = 1.0f;
	// Not saved: the quality tier's. The distances where the models' coarser levels of detail start, times this
	float ModelLodScale = 1.0f;
	// Not saved: the quality tier's, or the player's (Renderer::SetRenderScale). The scene is drawn at this share of the view's
	// width and height and scaled up to it (Upscaler, TAA): 0.5 to 1. The UI is always drawn at the view's size
	float RenderScale = 1.0f;
	// Not saved: the quality tier's. The volumetric light's steps along each pixel's ray (0: no volumetric light)
	int VolumetricLightSteps = 32;
	// Not saved: the quality tier's. How many spot lights and how many point lights get shadow maps at once (of those that
	// cast shadows, the ones seen, the nearest first; at most MaxShadowedSpotLights and MaxShadowedPointLights)
	uint32_t ShadowedSpotLights = 8;
	uint32_t ShadowedPointLights = 4;
	// Not saved: the quality tier's, for a GPU as weak as a phone's (docs/android/Android_Export_Plan.html, #phase-4-1-built)
	bool SimpleLighting = false;         // fewer texture lookups in a lit pixel (u_SimpleLighting, Include/FrameSet.glslh)
	bool ShadowsInTurn = false;          // of the sun's shadow map only the nearest cascade each frame, the three others one after the other
	uint32_t ShadowModelLod = 0;         // in the sun's shadow map the models this many levels of detail coarser
	float TerrainLodScale = 1.0f;        // the error a terrain's coarser levels may have, times this
	float LeastMeshPixels = 0.0f;        // the main view leaves out a mesh smaller than this many pixels (half its box's diagonal; a skinned one never)
	float LeastFarCaster = 2.0f;         // the sun's two far cascades leave out what is smaller than this many of their texels (half its box's diagonal)
	bool SkipPrepass = false;            // the meshes drawn once, without the G-buffer, while nothing needs it (Renderer: SkipsPrepass)
	bool SimpleUpscaling = false;        // the small picture enlarged in one cheap pass (Upscaler)
	bool SmallBloom = false;             // the bloom starts at a quarter of the picture's width and height, not at half
	bool WaterCaustics = true;           // false: none, whatever the water asks for
	bool WaterReflection = true;         // false: the water reflects the environment only
	uint32_t RenderTextureInterval = 1;  // a camera that draws into a render texture draws every so many frames at least
	float RenderTextureScale = 1.0f;     // and its view at this share of the texture's width and height

	// The content of the RenderSettings map
	void Serialize(YAML::Emitter& out) const;
	// From the RenderSettings map; a section the map doesn't have (an older file) keeps its defaults
	static RenderSettings Deserialize(const YAML::Node& node);
};
