#pragma once

#include "Scene/Components.h"

#include "RHI/RHIDevice.h"

#include <array>
#include <cstdint>


/**
 * Eye adaptation (docs/engine/Game_Engine_Runtime_Guide.html): the exposure follows how bright the picture is, slowly, as an
 * eye does that comes out of a cellar into the sun. Its settings are the environment's (EnvironmentComponent::EyeAdaptation),
 * saved with the scene, off by default.
 *
 * On the GPU (EyeHistogram.glsl, after the scene pass): the scene's light before any exposure, one pixel in 4 x 4, counted
 * by its brightness into a histogram. On the CPU, when that frame is done (a buffer per frame slot, so nothing waits): the
 * average brightness without the darkest and the brightest tenth, so that a lamp or a black corner alone changes nothing;
 * from it the exposure this view asks for; and a step towards it.
 *
 * The exposure is a change in stops (1 stop: twice as bright) of the one the scene has without it, within limits.
 */
class EyeAdaptation
{
public:
	using Settings = EnvironmentComponent::EyeAdaptationSettings;

	// The histogram: from 2^MinStop to 2^MaxStop, BinsPerStop bins a stop (as in EyeHistogram.glsl)
	static constexpr int MinStop = -14, MaxStop = 10, BinsPerStop = 4;
	static constexpr uint32_t BinCount = (MaxStop - MinStop) * BinsPerStop;
	using Histogram = std::array<uint32_t, BinCount>;

	void Create();
	void Destroy();
	// Another scene: what was measured belongs to the one that went, and the first measurement counts at once
	void Reset();

	// At the start of a frame, before anything asks for the exposure. mapExposure: the environment map's automatic exposure
	// (1 without it), which the change is on top of. active: the view adapts (a game; the editor's view only when asked);
	// else the exposure stays the scene's, and only the measurement goes on
	void Update(const Settings& settings, float mapExposure, float deltaTime, uint32_t frameSlot, bool active);
	// After the scene was drawn (in ShaderResource), before the exposure is applied
	void Record(RHI::CommandList* commandList, RHI::Texture* scene, uint32_t frameSlot);

	float GetStops() const { return m_Stops; }             // the change now
	float GetTargetStops() const { return m_TargetStops; } // where it goes
	bool HasMeasurement() const { return m_Measured; }
	float GetAverage() const { return m_Average; }         // the measured brightness (log2)
	const Histogram& GetHistogram() const { return m_Histogram; }

	// The pure part: checked once at startup
	static bool FindAverage(const Histogram& histogram, float& average); // false: nothing was counted
	static float FindTargetStops(float average, float mapExposure, const Settings& settings);
	static float Follow(float stops, float target, float deltaTime, const Settings& settings);
	static void SelfTest();

private:
	RHI::BindingLayoutHandle m_Layout;
	RHI::ComputePipelineHandle m_Pipeline;
	RHI::BindingSetHandle m_Set;
	RHI::TextureHandle m_SetScene; // what m_Set was made for
	RHI::BufferHandle m_Bins;
	struct Readback
	{
		RHI::BufferHandle Buffer;
		bool Pending = false; // the slot's last frame copied its histogram into it
	};
	std::array<Readback, RHI::MaxFramesInFlight> m_Readbacks;

	Histogram m_Histogram = {};
	bool m_Measured = false;
	bool m_Jump = true; // the next target counts at once
	float m_Average = 0.0f;
	float m_Stops = 0.0f, m_TargetStops = 0.0f;
};
