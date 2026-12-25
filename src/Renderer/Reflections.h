#pragma once

#include "Bindings.h"
#include "PassHelpers.h"
#include "TemporalFilter.h"

#include <glm/glm.hpp>

#include <cstdint>

class GBuffer;


// The Environment panel's Reflections settings, saved with the scene (RenderSettings)
struct ReflectionSettings
{
	bool Enabled = true;
	float MaxRoughness = 0.5f;  // surfaces rougher than this keep the environment's reflection (their rays would be all
	                            // noise, and so blurred a reflection hardly shows what it reflects)
	bool Denoise = true;        // the area a pixel takes its reflection from grows with its roughness
	bool Temporal = true;       // averaged over the frames (and the rays' directions change every frame)
	bool HalfResolution = true; // traced at half the viewport's size (a quarter of the rays); off: a ray per pixel
	int Bounces = 2;            // ray-traced: a ray that hits a mirror goes on from there (1: no reflections in reflections)
	bool ScreenSpace = true;    // without ray tracing: looked up in the picture itself; off: the environment's reflection

	static constexpr float MinMaxRoughness = 0.05f;
	static constexpr float MaxMaxRoughness = 1.0f;
	static constexpr int MaxBounces = 4;
};

/**
 * Reflections (EditorAppScene, Phases H.3 and H.5 of docs/rendering/SSAO_GI_RayTracing_Guide.html): what every pixel's
 * surface reflects, found by a ray, in place of the environment map's reflection. The environment map shows the sky only:
 * with it a room reflects the sky through its walls, and nothing in the scene shows up in anything else. The ray goes
 * against the scene (ray tracing), or without ray tracing (WebGPU, an older GPU, the switch off) across the picture: its
 * depth buffer says what the ray meets, the last frame's picture its color. So only what is in the picture is reflected;
 * where the ray finds nothing the environment's reflection stays.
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
 *      or ReflectionScreenSpace  the same, the ray followed through the depth buffer, what it hits read from the last
 *                         frame's scene color (still in its texture: the scene pass clears it later)
 *   2. the temporal filter (TemporalFilter): the raw reflection + the G-buffer's motion -> its history
 *   3. ReflectionResolve  the history (or the raw reflection: the debug view) -> the reflection image, full size, each
 *                         pixel from the traced pixels of its own surface around it
 * With the setting off nothing is recorded and the image stays empty: the environment's reflection everywhere.
 *
 * The ray-traced trace lights what it hits with the per-frame set (lights, probes, environment): it binds the mesh shaders' set 0.
 *
 * Owns its textures (in ShaderResource between command lists: PassHelpers::CreateComputeTexture), pipelines and
 * binding sets, and an empty 1 x 1 texture for set 0s that have no reflections (the water's reflection pass:
 * GetNoneTexture).
 */
class Reflections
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
	// The push constants of ReflectionScreenSpace.glsl
	struct ScreenSpacePush
	{
		glm::vec4 ViewX, ViewY, ViewZ;
		glm::vec4 Projection;
		glm::vec4 Depth;
	};
	// The push constants of ReflectionResolve.glsl
	struct ResolvePush
	{
		glm::vec4 Params;
		glm::vec4 Depth;
	};

	// How the last Record found the reflections
	enum class Method { None, RayTraced, ScreenSpace };

	// What the reflections in screen space need of the frame
	struct ScreenSpaceInputs
	{
		RHI::Texture* LastFrame = nullptr; // the scene's color as the last frame left it (in ShaderResource); null: there is
		                                   // none (the first frame, a resize, a debug view in its place)
		glm::mat4 View = glm::mat4(1.0f);
		glm::mat4 Projection = glm::mat4(1.0f); // as the G-buffer was drawn (with TAA's jitter)
	};

	void Create();
	void Destroy();
	// Follows the G-buffer: call after it was created or resized, and when the Half Resolution setting changed
	// (IsHalfResolution). The reflection image is a new one then: the sets that hold it are made again
	// (GetReflectionTexture).
	void Resize(const GBuffer& gbuffer, bool halfResolution);
	bool IsHalfResolution() const { return m_Scale == 2; }

	// After the G-buffer prepass, before the scene pass. frameSet: the per-frame set 0. rayTracing: the ray tracing sets when
	// rays can be traced this frame (RayTracing::GetSets, after its Record); null: in screen space, with these inputs.
	// Neither, or the setting off: the image is emptied (once). sunShadows: the sun casts shadows.
	void Record(RHI::CommandList* commandList, const ReflectionSettings& settings, GBuffer& gbuffer,
		const glm::mat4& viewProjection, const glm::mat4& projection, const glm::vec3& cameraPosition, Stage stage,
		RHI::BindingSet* frameSet, const Bindings::RayTracingSets* rayTracing, bool sunShadows, const ScreenSpaceInputs& screenSpace);
	Method GetMethod() const { return m_Method; }

	// For the mesh shaders' set 0, in ShaderResource. Before the first Resize: the empty image.
	RHI::Texture* GetReflectionTexture() const { return m_Reflection ? m_Reflection.Get() : m_None.Get(); }
	RHI::Texture* GetNoneTexture() const { return m_None.Get(); }

	uint32_t GetWidth() const { return m_Width; }   // of the trace
	uint32_t GetHeight() const { return m_Height; }

private:
	void CreateBindingSets(const GBuffer& gbuffer);

	PassHelpers::ComputeLayout m_TraceLayout, m_ScreenSpaceLayout, m_ResolveLayout;
	RHI::ComputePipelineHandle m_TracePipeline;   // on a device with ray tracing
	RHI::ComputePipelineHandle m_ScreenSpacePipeline;
	RHI::ComputePipelineHandle m_ResolvePipeline;
	RHI::BindingSetHandle m_TraceSet;             // its set 1: the G-buffer, the raw reflection, the depth
	RHI::BindingSetHandle m_ScreenSpaceSet;       // the same and the last frame; made for m_ScreenSpaceSource
	RHI::TextureHandle m_ScreenSpaceSource;
	// What the resolve reads: the raw reflection, the temporal filter's two history images
	enum { ResolveRaw = 0, ResolveHistory0, ResolveHistory1, ResolveSetCount };
	RHI::BindingSetHandle m_ResolveSets[ResolveSetCount];
	TemporalFilter m_TemporalFilter;

	RHI::TextureHandle m_Raw;        // the trace's size
	RHI::TextureHandle m_Depth;      // the trace's size, linear
	RHI::TextureHandle m_Reflection; // the viewport's size
	RHI::TextureHandle m_None;       // 1 x 1, empty
	uint32_t m_Width = 0, m_Height = 0;
	uint32_t m_FullWidth = 0, m_FullHeight = 0;
	uint32_t m_Scale = 2; // full-size pixels per pixel of the trace, along an axis
	uint32_t m_Frame = 0;
	bool m_IsEmpty = true; // as created, or emptied since the reflections were turned off
	Method m_Method = Method::None;
};
