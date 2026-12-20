#pragma once

#include "H2M/Core/RefH2M.h"

#include "EnvMapVulkanAntialiasingMode.h"
#include "EnvMapVulkanRHIPass.h"

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>


namespace H2M
{
	class Texture2D_H2M;
}

/**
 * Antialiasing of a finished picture (docs/engine/Game_Engine_Runtime_Guide.html, 8.1): after the composite (exposure,
 * bloom, tonemapping), before the UI is drawn over it. SMAA 1x, FXAA or TAA (8.2), on the gamma encoded picture.
 *
 * A picture being smoothed has a Target: the composite draws into its Input instead of its usual target, then
 * RecordPrepasses draws SMAA's edges and weights (TAA's mix with its history), and RecordResolve draws the smoothed picture in
 * the usual target's render pass, where the UI goes on. Off: no Target images, and nothing of this costs anything.
 *
 * Through the RHI (docs/rendering/RHI_Plan.html, R2.3b): its images are RHI textures (between the passes in ShaderResource,
 * KeepInitialState), its passes RHI render passes on the command list given. One object serves the main view and the
 * texture views (a pipeline for each target format, made the first time). TAA only serves the main view: it needs a
 * G-buffer and a history.
 */
class EnvMapVulkanAntialiasing
{
public:
	struct Target
	{
		RHI::TextureHandle Input; // what the composite draws into (RGBA8, as the composite's target)

	private:
		friend class EnvMapVulkanAntialiasing;
		RHI::TextureHandle Edges;   // SMAA only
		RHI::TextureHandle Weights; // SMAA only
		RHI::BindingSetHandle EdgesSet, WeightsSet, BlendSet, FXAASet;
		RHI::TextureHandle History[2]; // TAA only: RGBA16F (in 8 bits a tenth of a small change would be lost)
		RHI::BindingSetHandle ResolveSet[2], SharpenSet[2]; // by the history written this frame
		RHI::Texture* Motion = nullptr; // what ResolveSet was made with
		RHI::Texture* Depth = nullptr;
		uint32_t HistoryWritten = 0; // the History the latest frame wrote
		bool HasHistory = false;
	};

	// What RecordResolve draws: the debug views show SMAA's passes
	enum class Output { Picture = 0, Edges = 1, Weights = 2, TAARejection = 3 };

	// TAA's images of the G-buffer (the depth readable from the composite on). The command list knows their states when
	// RecordPrepasses runs (the composite's tracking)
	struct TemporalImages
	{
		RHI::Texture* Motion = nullptr;
		RHI::Texture* Depth = nullptr;
	};

	// What TAA needs of the frame
	struct TemporalFrame
	{
		glm::mat4 CurrentToPrevious = glm::mat4(1.0f); // clip space, the camera alone, without jitter
		glm::vec2 JitterMotion = glm::vec2(0.0f);      // what the jitter adds to the G-buffer's motion
	};

	// The sub-pixel offset of a frame (clip space): a Halton (2, 3) sequence of 8
	static glm::vec2 GetJitter(uint64_t frame, uint32_t width, uint32_t height);

	// Its shaders' passes and the SMAA lookup textures (EnvMapVulkanRHI::Init first: the quad)
	void Create();
	void Destroy();

	// The images for this mode and size (made, remade or released). temporal: needed only with TAA
	void Prepare(Target& target, AntialiasingMode mode, uint32_t width, uint32_t height, const TemporalImages* temporal = nullptr);
	void Release(Target& target);
	// The picture starts over (a new scene: what the history shows is gone)
	static void ResetHistory(Target& target) { target.HasHistory = false; }
	// Outside a render pass, after the composite was drawn into target.Input (and its state set to ShaderResource).
	// temporal: needed only with TAA
	void RecordPrepasses(RHI::CommandList* commandList, Target& target, AntialiasingMode mode, const TemporalFrame* temporal = nullptr);
	// Before the render pass RecordResolve draws in: the images it reads in their states
	void PrepareResolve(RHI::CommandList* commandList, Target& target, AntialiasingMode mode);
	// Inside a render pass of the picture's usual target (its format), width x height
	void RecordResolve(RHI::CommandList* commandList, Target& target, AntialiasingMode mode, RHI::Format format, uint32_t width, uint32_t height,
		Output output = Output::Picture);

private:
	// A pass into a target of its own (cleared), outside a render pass
	void RecordPass(RHI::CommandList* commandList, RHI::Texture* texture, EnvMapVulkanRHIPass& pass, RHI::BindingSet* set,
		const void* constants = nullptr, size_t constantsSize = 0);
	void CreateSets(Target& target);
	void CreateTemporalSets(Target& target, const TemporalImages& temporal);
	void ReleaseTemporal(Target& target);

	EnvMapVulkanRHIPass m_EdgesPass;
	EnvMapVulkanRHIPass m_WeightsPass;
	EnvMapVulkanRHIPass m_BlendPass;
	EnvMapVulkanRHIPass m_FXAAPass;
	EnvMapVulkanRHIPass m_TAAResolvePass; // draws into a History (its own format)
	EnvMapVulkanRHIPass m_TAASharpenPass;
	H2M::RefH2M<H2M::Texture2D_H2M> m_AreaTexture;
	H2M::RefH2M<H2M::Texture2D_H2M> m_SearchTexture;
};
