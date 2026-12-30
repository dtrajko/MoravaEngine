#pragma once

#include "Bindings.h"
#include "PassHelpers.h"

#include <glm/glm.hpp>

#include <cstdint>


// The Path Traced view's settings (Environment panel > Debug View)
struct PathTracerSettings
{
	int MaxBounces = 8;         // the times a path is scattered by a surface before it ends (0: the lights' light only)
	int SamplesPerFrame = 1;    // paths per pixel and frame
	int MaxSamples = 4096;      // the image is finished with this many per pixel (0: it never is)
	float MaxBrightness = 50.0f; // what one path can add to a pixel after its first bounce (0: no limit). A rare path that
	                            // finds a small, very bright spot would leave a white dot for thousands of samples.

	static constexpr int MaxMaxBounces = 32;
	static constexpr int MaxSamplesPerFrame = 16;
};

/**
 * The path tracer (EditorAppScene, Phase H.4 of docs/rendering/SSAO_GI_RayTracing_Guide.html): the scene drawn by rays
 * alone, each pixel's light followed through all its bounces. Far too slow and noisy for the editor's view, but it is
 * what the probes, the ambient occlusion and the reflections approximate: a reference to compare them with (the Path
 * Traced debug view).
 *
 * One compute pass (PathTrace.glsl) adds a few random paths per pixel to the image, which holds the average of all paths
 * so far (linear HDR, the viewport's size; the viewport composite shows it in the scene's place: GetImageTexture). The
 * average starts over when anything a path depends on changed: the camera, the scene (the caller's version number), a
 * setting, the image's size. Standing still, the image gets cleaner with every frame, until Max Samples.
 *
 * Needs a GPU with ray tracing. Without one, the image is a black texel and Record does nothing.
 *
 * The pass lights what a path hits with the per-frame set (lights, environment): it binds the mesh shaders' set 0.
 *
 * Owns its image (in ShaderResource between command lists), pipeline and binding set.
 */
class PathTracer
{
public:
	static constexpr RHI::Format Format = RHI::Format::RGBA32_FLOAT; // an average of thousands of samples

	// The push constants of PathTrace.glsl
	struct Push
	{
		glm::mat4 InverseViewProjection;
		glm::ivec4 Counts;
		glm::vec4 Params;
	};

	void Create();
	void Destroy();
	// Follows the viewport. The image itself (16 bytes a pixel) is made by the first Record, and goes with Release while nothing is path
	// traced; the set that shows it is made again (GetImageTexture)
	void Resize(uint32_t width, uint32_t height);
	void Release();

	// After RayTracing::Record (rayTracing: its GetSets); frameSet: the per-frame set 0. sceneVersion: a number that
	// changes whenever the scene does (meshes, materials, lights, environment). skyboxLod: the level of the environment
	// map the skybox is drawn with. sunShadows: the sun casts shadows.
	void Record(RHI::CommandList* commandList, const PathTracerSettings& settings, const glm::mat4& viewProjection,
		const glm::mat4& projection, uint64_t sceneVersion, float skyboxLod, RHI::BindingSet* frameSet,
		const Bindings::RayTracingSets* rayTracing, bool sunShadows);
	// The next Record starts the average over
	void Restart() { m_Samples = 0; }

	RHI::Texture* GetImageTexture() const { return m_Image.Get(); } // null: nothing traced yet
	// Paths per pixel in the image
	uint32_t GetSamples() const { return m_Samples; }
	uint32_t GetWidth() const { return m_Image ? m_Image->GetDesc().Width : 0; }
	uint32_t GetHeight() const { return m_Image ? m_Image->GetDesc().Height : 0; }

private:
	PassHelpers::ComputeLayout m_Layout;
	RHI::ComputePipelineHandle m_Pipeline; // on a device with ray tracing
	RHI::BindingSetHandle m_ImageSet;      // its set 1: the image
	RHI::TextureHandle m_Image;
	uint32_t m_Width = 0, m_Height = 0;    // the viewport's
	uint32_t m_Samples = 0;
	uint64_t m_Version = 0; // of everything the image's samples were traced with
};
