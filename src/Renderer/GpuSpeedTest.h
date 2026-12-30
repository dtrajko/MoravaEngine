#pragma once

#include "RHI/GpuSpeed.h"

#include <optional>


/**
 * Measures how fast the run's GPU is (docs/rendering/RHI_Plan.html, G2.3): a compute pass with a picture's usual work (textures
 * and lighting, GpuSpeedTest.glsl), and where it has ray tracing one with rays (GpuSpeedTestRays.glsl). Not a fixed amount of
 * work, which a slow GPU would take seconds for: a fixed time each, in batches of about two milliseconds, and the best batch
 * counts, because a GPU that had nothing to do needs a while to get up to speed.
 */
namespace GpuSpeedTest
{
	// On the run's device, whose earlier work is waited for. None: it can't be measured (no GPU timers, or no shader: logged)
	std::optional<RHI::GpuSpeed> Measure();

	// The speed of the run's GPU as kept, else measured now and kept. Zero when it can't be measured, and for the processor drawing
	RHI::GpuSpeed GetOrMeasure();
}
