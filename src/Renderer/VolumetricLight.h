#pragma once

#include "Scene/Components.h"
#include "PassHelpers.h"

#include <glm/glm.hpp>

#include <cstdint>

class GBuffer;


/**
 * Volumetric light (docs/engine/Game_Engine_Runtime_Guide.html): the light that dust and damp in the air send to the camera. A
 * floodlight's or a flashlight's beam shows, and what stands in it leaves a dark shaft. Its settings are the environment's
 * (EnvironmentComponent::VolumetricLight), saved with the scene, off by default.
 *
 * It only adds light: hiding what is far away is the haze's (Include/Haze.glslh). A dark room without lamps stays dark.
 *
 * Record, after the scene pass (the opaque meshes, the water and the glass) and before the particles:
 *   1. VolumetricLight       a compute pass at half the viewport's size: per pixel a ray from the camera to the surface, in steps;
 *                            at each step the sun, and the lights of the light grid's cell, through their shadow maps
 *   2. VolumetricLightBlur   along x, then along y: removes the noise of the few steps, keeps edges
 *   3. VolumetricLightBlend  a full-size quad: added to the scene's color, sharp at the objects' edges
 *
 * The number of steps is the quality tier's (RenderSettings::VolumetricLightSteps); Low has none: the pass is off.
 *
 * Its textures exist from the first frame it is on (ShaderResource between command lists), and follow the viewport's size.
 */
class VolumetricLight
{
public:
	using Settings = EnvironmentComponent::VolumetricLightSettings;
	static constexpr RHI::Format LightFormat = RHI::Format::RGBA16_FLOAT; // rgb: the light; a: how far the ray went

	// The draw constants of the three shaders (Include/VolumetricLight.glslh)
	struct Push
	{
		glm::mat4 InverseViewProjection;
		glm::vec4 Depth;
		glm::vec4 Air;
		glm::vec4 Params;
	};

	void Create();
	void Destroy();

	static bool IsActive(const Settings& settings, int steps) { return settings.Enabled && settings.Density > 0.0f && steps > 0; }

	// color: the scene's, in RenderTarget or ShaderResource; left in ShaderResource, the depth buffer too.
	// lightOnly (the Volumetric Light debug view): the light alone, in place of the scene
	void Record(RHI::CommandList* commandList, const Settings& settings, int steps, RHI::BindingSet* frameSet, RHI::Texture* color,
		const GBuffer& gbuffer, const glm::mat4& view, const glm::mat4& projection, bool lightOnly);
	// While it is off: its textures are freed (after the frames in flight)
	void Release();

private:
	bool Prepare(const GBuffer& gbuffer);

	PassHelpers::ComputeLayout m_MarchLayout, m_BlurLayout;
	RHI::ComputePipelineHandle m_MarchPipeline, m_BlurPipeline;
	RHIPass m_BlendPass;

	RHI::TextureHandle m_Light, m_Blurred; // half the viewport's size
	RHI::TextureHandle m_SetDepth;         // what the sets were made for
	RHI::BindingSetHandle m_MarchSet, m_BlurSets[2], m_BlendSet;
};
