#pragma once

#include "RHI/GpuChoice.h"

#include <optional>
#include <string>
#include <vector>


/**
 * How fast this computer's GPUs are, as measured (docs/rendering/RHI_Plan.html, G2.3): GpuSpeedTest measures a GPU once and the
 * numbers stay in a file, for this GPU, API and driver version. A new driver is measured again. Two things use them: ChooseGpu,
 * among several GPUs, and Quality::ChooseTier.
 */
namespace RHI
{
	struct GpuSpeed
	{
		float Speed = 0.0f;           // pixels' work; the reference, an NVIDIA GeForce RTX 3070 Ti, has 100
		float RayTracingSpeed = 0.0f; // rays; the same (0: it has no ray tracing)
		bool Failed = false;          // the test crashed or never ended on it: not tried again with this driver
	};

	// The file the speeds are kept in (empty: for this run only), before the first use. Its folder is made when needed
	void SetGpuSpeedFile(const std::string& path);

	// What was measured (none: not yet)
	std::optional<GpuSpeed> FindGpuSpeed(const GpuDescription& gpu);
	void KeepGpuSpeed(const GpuDescription& gpu, const GpuSpeed& speed);
	void ForgetGpuSpeed(const GpuDescription& gpu); // measured again in the next run

	// Each GPU's measured speed into its description (one not measured stays as it is)
	void AddGpuSpeeds(std::vector<GpuDescription>& gpus);

	// The GPUs worth a test before the choice: none with fewer than two that could be chosen, and not the measured ones. Their
	// places in the list
	std::vector<int> FindGpusToMeasure(const std::vector<GpuDescription>& gpus, const std::string& asked);
}
