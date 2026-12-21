#pragma once

#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanTemporalFilter.h"

#include <glm/glm.hpp>

#include <cstdint>

class EnvMapVulkanGBuffer;


// The Environment panel's Reflections settings, saved with the scene (RenderSettings)
struct EnvMapVulkanReflectionSettings
{
	bool Enabled = true;
	float MaxRoughness = 0.5f;  // surfaces rougher than this keep the environment's reflection (their rays would be all
	                            // noise, and so blurred a reflection hardly shows what it reflects)
	bool Denoise = true;        // the area a pixel takes its reflection from grows with its roughness
	bool Temporal = true;       // averaged over the frames (and the rays' directions change every frame)
	bool HalfResolution = true; // traced at half the viewport's size (a quarter of the rays); off: a ray per pixel

	static constexpr float MinMaxRoughness = 0.05f;
	static constexpr float MaxMaxRoughness = 1.0f;
};

/**
 * Ray-traced reflections (SceneEnvMapVulkan, Phase H.3 of docs/rendering/SSAO_GI_RayTracing_Guide.html): what every
 * pixel's surface reflects, found by a ray against the scene, in place of the environment map's reflection. The
 * environment map shows the sky only: with it a room reflects the sky through its walls, and nothing in the scene shows
 * up in anything else.
 *
 * The result is the reflection image: per pixel of the viewport rgb = the reflected light, a = how much of it replaces
 * the environment's reflection (0 where no reflection was traced: surfaces above the max roughness, and everything while
 * the effect is off). It is bound in the mesh shaders' set 0 at binding 16 (u_ReflectionImage, GetReflectionTexture) and
 * read by the opaque meshes (IndirectLight in Include/PBRCommon.glslh).
 *
 * Record, between the G-buffer prepass and the scene pass, in the frame's command list, after the scene's acceleration
 * structures were built. Compute passes, the first two at half the viewport's size (or at its full size: a setting):
 *   1. ReflectionTrace    a ray per pixel in the reflection's direction, what it hits lit as ShadeSurfaceDiffuse does
 *                         (shadow rays, the probes' light) -> the raw reflection (noisy on rough surfaces), and the
 *                         pixel's linear depth
 *   2. the temporal filter (EnvMapVulkanTemporalFilter): the raw reflection + the G-buffer's motion -> its history
 *   3. ReflectionResolve  the history (or the raw reflection: the debug view) -> the reflection image, full size, each
 *                         pixel from the traced pixels of its own surface around it
 * Without ray tracing nothing is recorded and the image stays empty: the environment's reflection everywhere, as before.
 *
 * The trace lights what it hits with the per-frame set (lights, probes, environment): it binds the mesh shaders' set 0.
 *
 * Owns its textures (in ShaderResource between command lists: EnvMapVulkanRHI::CreateComputeTexture), pipelines and
 * binding sets, and an empty 1 x 1 texture for set 0s that have no reflections (the water's reflection pass:
 * GetNoneTexture).
 */
class EnvMapVulkanReflections
{
public:
	static constexpr RHI::Format Format = RHI::Format::RGBA16_FLOAT;
	static constexpr RHI::Format DepthFormat = RHI::Format::R32_FLOAT;

	// What the reflection image shows (the Debug View's steps; the scene is lit with what is shown)
	enum class Stage { Final, Raw };

	// The push constants of ReflectionTrace.glsl
	struct TracePush
	{
		glm::mat4 InverseViewProjection;
		glm::vec4 CameraPosition;
		glm::vec4 Params;
		glm::vec4 Depth;
	};
	// The push constants of ReflectionResolve.glsl
	struct ResolvePush
	{
		glm::vec4 Params;
		glm::vec4 Depth;
	};

	void Create();
	void Destroy();
	// Follows the G-buffer: call after it was created or resized, and when the Half Resolution setting changed
	// (IsHalfResolution). The reflection image is a new one then: the sets that hold it are made again
	// (GetReflectionTexture).
	void Resize(const EnvMapVulkanGBuffer& gbuffer, bool halfResolution);
	bool IsHalfResolution() const { return m_Scale == 2; }

	// After the G-buffer prepass, before the scene pass. frameSet: the per-frame set 0. rayTracing: the ray tracing sets when
	// rays can be traced this frame (EnvMapVulkanRayTracing::GetSets, after its Record); null, or the setting off: the image
	// is emptied (once). sunShadows: the sun casts shadows.
	void Record(RHI::CommandList* commandList, const EnvMapVulkanReflectionSettings& settings, EnvMapVulkanGBuffer& gbuffer,
		const glm::mat4& viewProjection, const glm::mat4& projection, const glm::vec3& cameraPosition, Stage stage,
		RHI::BindingSet* frameSet, const EnvMapVulkanBindings::RayTracingSets* rayTracing, bool sunShadows);
	// The last Record traced reflections
	bool IsTraced() const { return m_Traced; }

	// For the mesh shaders' set 0, in ShaderResource. Before the first Resize: the empty image.
	RHI::Texture* GetReflectionTexture() const { return m_Reflection ? m_Reflection.Get() : m_None.Get(); }
	RHI::Texture* GetNoneTexture() const { return m_None.Get(); }

	uint32_t GetWidth() const { return m_Width; }   // of the trace
	uint32_t GetHeight() const { return m_Height; }

private:
	void CreateBindingSets(const EnvMapVulkanGBuffer& gbuffer);

	EnvMapVulkanRHI::ComputeLayout m_TraceLayout, m_ResolveLayout;
	RHI::ComputePipelineHandle m_TracePipeline;   // on a device with ray tracing
	RHI::ComputePipelineHandle m_ResolvePipeline;
	RHI::BindingSetHandle m_TraceSet;             // its set 1: the G-buffer, the raw reflection, the depth
	// What the resolve reads: the raw reflection, the temporal filter's two history images
	enum { ResolveRaw = 0, ResolveHistory0, ResolveHistory1, ResolveSetCount };
	RHI::BindingSetHandle m_ResolveSets[ResolveSetCount];
	EnvMapVulkanTemporalFilter m_TemporalFilter;

	RHI::TextureHandle m_Raw;        // the trace's size
	RHI::TextureHandle m_Depth;      // the trace's size, linear
	RHI::TextureHandle m_Reflection; // the viewport's size
	RHI::TextureHandle m_None;       // 1 x 1, empty
	uint32_t m_Width = 0, m_Height = 0;
	uint32_t m_FullWidth = 0, m_FullHeight = 0;
	uint32_t m_Scale = 2; // full-size pixels per pixel of the trace, along an axis
	uint32_t m_Frame = 0;
	bool m_IsEmpty = true; // as created, or emptied since the reflections were turned off
	bool m_Traced = false;
};
