#pragma once

#include "Core/Ref.h"

#include "AntialiasingMode.h"
#include "PassHelpers.h"

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>


class Texture2D;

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
 *
 * With a render scale under 100 % (G2.1) the picture is smaller than the view. TAA makes it as large as the view (its history has
 * the view's size); SMAA and FXAA smooth it at its own size, and the Upscaler enlarges it after them.
 */
class Antialiasing
{
public:
	struct Target
	{
		RHI::TextureHandle Input; // what the composite draws into (RGBA8, as the composite's target)

	private:
		friend class Antialiasing;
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
		glm::vec2 Jitter = glm::vec2(0.0f);            // how far the frame's picture was moved, in its pixels
	};

	// How many frames the jitter's sequence has: 8, more when the frame is smaller than the view (upscale: the view's size / the
	// frame's), so that every pixel of the view gets as many samples
	static uint32_t GetJitterLength(float upscale);
	// The sub-pixel offset of a frame of this size (clip space): a Halton (2, 3) sequence of length
	static glm::vec2 GetJitter(uint64_t frame, uint32_t width, uint32_t height, uint32_t length = 8);

	// Its shaders' passes and the SMAA lookup textures (PassHelpers::Init first: the quad)
	void Create();
	void Destroy();

	// The images for this mode and size (made, remade or released). temporal: needed only with TAA. outputWidth, outputHeight:
	// the size TAA makes of it (0: the same)
	void Prepare(Target& target, AntialiasingMode mode, uint32_t width, uint32_t height, const TemporalImages* temporal = nullptr,
		uint32_t outputWidth = 0, uint32_t outputHeight = 0);
	void Release(Target& target);
	// The picture starts over (a new scene: what the history shows is gone)
	static void ResetHistory(Target& target) { target.HasHistory = false; }
	// Outside a render pass, after the composite was drawn into target.Input (and its state set to ShaderResource).
	// temporal: needed only with TAA
	void RecordPrepasses(RHI::CommandList* commandList, Target& target, AntialiasingMode mode, const TemporalFrame* temporal = nullptr);
	// Before the render pass RecordResolve draws in: the images it reads in their states
	void PrepareResolve(RHI::CommandList* commandList, Target& target, AntialiasingMode mode);
	// Inside a render pass of the picture's usual target (its format), width x height (TAA: the output's size)
	void RecordResolve(RHI::CommandList* commandList, Target& target, AntialiasingMode mode, RHI::Format format, uint32_t width, uint32_t height,
		Output output = Output::Picture);

private:
	// A pass into a target of its own (cleared), outside a render pass
	void RecordPass(RHI::CommandList* commandList, RHI::Texture* texture, RHIPass& pass, RHI::BindingSet* set,
		const void* constants = nullptr, size_t constantsSize = 0);
	void CreateSets(Target& target);
	void CreateTemporalSets(Target& target, const TemporalImages& temporal);
	void ReleaseTemporal(Target& target);

	RHIPass m_EdgesPass;
	RHIPass m_WeightsPass;
	RHIPass m_BlendPass;
	RHIPass m_FXAAPass;
	RHIPass m_TAAResolvePass; // draws into a History (its own format)
	RHIPass m_TAASharpenPass;
	Ref<Texture2D> m_AreaTexture;
	Ref<Texture2D> m_SearchTexture;
};
