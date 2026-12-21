#pragma once

#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanTemporalFilter.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <initializer_list>

class EnvMapVulkanGBuffer;


// The Environment panel's Ambient Occlusion settings, saved with the scene (RenderSettings)
struct EnvMapVulkanSSAOSettings
{
	bool Enabled = true;
	float Radius = 0.5f;   // world units: how far from a point the geometry still shades it. Small with a probe volume,
	                       // which already has the occlusion of everything larger
	float Power = 1.5f;    // the result to this power: above 1 darker, below 1 lighter
	float Falloff = 0.6f;  // the part of the radius over which a sample stops counting
	int Slices = 2;        // directions looked in per pixel and frame
	int Steps = 8;         // depth lookups per direction and side
	bool Denoise = true;   // the 5 x 5 blur that keeps edges
	bool Temporal = true;  // averaged over the frames (and the noise changes every frame)
	bool HalfResolution = true; // the passes at half the viewport's size (a quarter of the work); off: at its full size
	// With ray tracing: the occlusion from short rays against the scene's geometry instead of from the depth buffer
	// (Slices and Steps are the depth buffer's way and don't apply then)
	bool RayTraced = true;
	int Rays = 2;          // rays per pixel and frame

	static constexpr int MaxSlices = 4;
	static constexpr int MaxSteps = 16;
	static constexpr int MaxRays = 8;
};

/**
 * Screen-space ambient occlusion (SceneEnvMapVulkan, Phase F of docs/rendering/SSAO_GI_RayTracing_Guide.html): how much
 * of the light from all around reaches each pixel's surface point past the geometry close to it, from the G-buffer
 * (GTAO). The probe volume can't know that: its probes stand meters apart.
 *
 * The result is the AO image: one value per pixel of the viewport (R8: 1 = open, 0 = closed in), bound in the mesh
 * shaders' set 0 at binding 15 (u_AOImage, GetAOTexture) and used on the indirect light only. A later ray-traced occlusion
 * writes the same image.
 *
 * Record, between the G-buffer prepass and the scene pass, in the frame's command list. Compute passes, all but the
 * last at half the viewport's size (or at its full size: the Half Resolution setting):
 *   1. SSAODepth      the depth buffer -> linear depth (level 0 of an R32F image)
 *   2. SSAODepthMip   its smaller levels, one dispatch each
 *   3. SSAOGTAO       linear depth + the G-buffer's normals -> raw AO (noisy)
 *   4. SSAODenoise    raw AO -> denoised AO (a blur that keeps edges)
 *   5. the temporal filter (EnvMapVulkanTemporalFilter): denoised AO + the G-buffer's motion -> its history
 *   6. SSAOUpsample   the history (or an earlier step's image: the debug views) -> the AO image, full size
 * The command list puts each texture into the state a pass needs (automatic barriers), the depth buffer too, which 1 and 6
 * sample; the scene pass makes it its depth target again.
 * With ray tracing (Record's rayTracing; Phase H.2 of the guide) steps 2 and 3 are replaced by SSAORayTraced.glsl: a
 * few short rays per pixel against the scene's acceleration structures, into the same raw AO image. The rest is the same.
 *
 * Owns its textures (in ShaderResource between command lists: EnvMapVulkanRHI::CreateComputeTexture), pipelines and
 * binding sets, and a white 1 x 1 texture for set 0s that have no ambient occlusion (the water's reflection pass:
 * GetWhiteTexture).
 */
class EnvMapVulkanSSAO
{
public:
	static constexpr RHI::Format AOFormat = RHI::Format::R8_UNORM;
	static constexpr RHI::Format DepthFormat = RHI::Format::R32_FLOAT;
	static constexpr uint32_t MaxDepthLevels = 5;

	// What the AO image shows (the Debug View's steps; the scene is lit with what is shown)
	enum class Stage { Final, Denoised, Raw };

	// The push constants of the SSAO shaders (Include/SSAO.glslh)
	struct Push
	{
		glm::mat4 View;
		glm::vec4 Projection;
		glm::vec4 Depth;
		glm::vec4 Params;
		glm::ivec4 Counts;
	};

	void Create();
	void Destroy();
	// Follows the G-buffer: call after it was created or resized, and when the Half Resolution setting changed
	// (IsHalfResolution). The AO image is a new one then: the sets that hold it are made again (GetAOTexture).
	void Resize(const EnvMapVulkanGBuffer& gbuffer, bool halfResolution);
	bool IsHalfResolution() const { return m_Scale == 2; }
	// After the G-buffer prepass, before the scene pass. Off: the AO image is cleared to white (once).
	// rayTracing: the ray tracing sets when rays can be traced this frame (EnvMapVulkanRayTracing::GetSets, after its
	// Record); with them and the Ray Traced setting the occlusion is traced. Null: from the depth buffer (GTAO).
	void Record(RHI::CommandList* commandList, const EnvMapVulkanSSAOSettings& settings, EnvMapVulkanGBuffer& gbuffer,
		const glm::mat4& view, const glm::mat4& projection, Stage stage,
		const EnvMapVulkanBindings::RayTracingSets* rayTracing = nullptr);
	// The last Record traced rays
	bool IsRayTraced() const { return m_RayTraced; }

	// For the mesh shaders' set 0, in ShaderResource. Before the first Resize: the white image.
	RHI::Texture* GetAOTexture() const { return m_AO ? m_AO.Get() : m_White.Get(); }
	RHI::Texture* GetWhiteTexture() const { return m_White.Get(); }

	uint32_t GetWidth() const { return m_Width; }   // of the passes
	uint32_t GetHeight() const { return m_Height; }

private:
	struct Pass
	{
		RHI::ComputePipelineHandle Pipeline;
		EnvMapVulkanRHI::ComputeLayout Layout; // of its set 0: the textures it reads, the one it writes
		void Create(const char* shaderName, uint32_t textures, std::initializer_list<EnvMapVulkanRHI::SharedSampler> samplers = {}, bool rayTracing = false);
	};
	void CreateBindingSets(const EnvMapVulkanGBuffer& gbuffer);

	Pass m_DepthPass, m_DepthMipPass, m_GTAOPass, m_DenoisePass, m_UpsamplePass;
	Pass m_RayTracedPass; // on a device with ray tracing
	RHI::BindingSetHandle m_RayTracedSet;
	bool m_RayTraced = false;
	RHI::BindingSetHandle m_DepthSet;
	RHI::BindingSetHandle m_DepthMipSets[MaxDepthLevels - 1]; // [i] reads level i, writes level i + 1 (null: this size has no such level)
	RHI::BindingSetHandle m_GTAOSet;
	RHI::BindingSetHandle m_DenoiseSet;
	// What the upsample reads: the raw AO, the denoised AO, the temporal filter's two history images
	enum { UpsampleRaw = 0, UpsampleDenoised, UpsampleHistory0, UpsampleHistory1, UpsampleSetCount };
	RHI::BindingSetHandle m_UpsampleSets[UpsampleSetCount];
	EnvMapVulkanTemporalFilter m_TemporalFilter;

	RHI::TextureHandle m_Depth;     // half size, with levels
	RHI::TextureHandle m_Raw;       // half size
	RHI::TextureHandle m_Denoised;  // half size
	RHI::TextureHandle m_AO;        // the viewport's size
	RHI::TextureHandle m_White;
	uint32_t m_Width = 0, m_Height = 0;
	uint32_t m_FullWidth = 0, m_FullHeight = 0;
	uint32_t m_Scale = 2; // full-size pixels per pixel of the passes, along an axis
	uint32_t m_DepthLevels = 1;
	uint32_t m_Frame = 0;
	bool m_AOIsWhite = true; // as created, or cleared since the occlusion was turned off
};
