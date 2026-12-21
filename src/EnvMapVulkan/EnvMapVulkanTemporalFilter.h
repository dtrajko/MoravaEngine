#pragma once

#include "EnvMapVulkanRHIPass.h"

#include "RHI/RHIDevice.h"

#include <cstdint>
#include <string>


/**
 * The temporal filter (SceneEnvMapVulkan, Phase F of docs/rendering/SSAO_GI_RayTracing_Guide.html): averages a noisy
 * image over the frames. Made for the ambient occlusion and meant for every later effect that has a few samples per
 * pixel and frame (ray-traced occlusion and reflections): one filter object per effect.
 *
 * Each frame the caller's "current" image is mixed with the history, the filter's own result of the previous frame,
 * read where each pixel's surface point was then (the G-buffer's motion). The shader (Include/TemporalFilter.glslh)
 * drops the history where the depth says it belongs to another surface, limits it to the current frame's range around
 * the pixel, and counts the frames a pixel has, so a new pixel settles in a few frames.
 *
 * Owns: two history textures of the caller's format and two of their depth and frame count (RG16F); a frame reads one
 * pair and writes the other, then they swap. One compute dispatch per frame, recorded into the caller's command list. The
 * result of a frame is the pair written last (a different texture every frame, so a reader keeps a binding set for each:
 * GetHistory(0 / 1), picked by GetResultIndex).
 */
class EnvMapVulkanTemporalFilter
{
public:
	struct Push
	{
		float MaxFrames;
		float DepthTolerance;
		float NoHistory;
		float RangeMargin;
	};

	// shaderName: a compute shader that includes Include/TemporalFilter.glslh with the format ("TemporalFilter_R8")
	void Create(const std::string& shaderName, RHI::Format format);
	void Destroy();
	// New history textures of this size, without history. Then SetInputs.
	void Resize(uint32_t width, uint32_t height);
	// The image to filter and its linear depth (both of the history's size), and the G-buffer's motion (any size)
	void SetInputs(RHI::Texture* current, RHI::Texture* currentDepth, RHI::Texture* motion);
	// The next Record starts without history (the image it filters wasn't made in the last frame)
	void Reset() { m_HasHistory = false; }
	// After the pass that wrote the current image. historyWeight: the part of the result that is
	// history once a pixel has settled (0.9: ten frames).
	void Record(RHI::CommandList* commandList, float historyWeight = 0.9f, float depthTolerance = 0.1f);

	uint32_t GetResultIndex() const { return m_Result; }
	RHI::Texture* GetHistory(uint32_t index) const { return m_History[index].Get(); }

private:
	EnvMapVulkanRHI::ComputeLayout m_Layout;
	RHI::ComputePipelineHandle m_Pipeline;
	RHI::BindingSetHandle m_Sets[2]; // [i]: reads pair 1 - i, writes pair i
	RHI::TextureHandle m_History[2];
	RHI::TextureHandle m_HistoryInfo[2];
	RHI::Format m_Format = RHI::Format::UNKNOWN;
	uint32_t m_Width = 0, m_Height = 0;
	uint32_t m_Result = 0;    // the pair the last Record wrote
	bool m_HasHistory = false;
};
