#pragma once

struct ApplicationCommandLine;


/**
 * The checks of the RHI's WebGPU backend from the command line (docs/rendering/RHI_Plan.html, phase W1), on the graphics API
 * named: --webgpu-test runs the RHI's self-test, --webgpu-shaders makes every shader's WGSL and gives it to WebGPU,
 * --webgpu-resources makes the renderer's resources (Renderer/Resources) and reads back what is drawn with them, --webgpu-window draws the engine's sky into a window.
 */
namespace WebGPUTests
{
	bool IsAsked(const ApplicationCommandLine& options);
	// The process's exit code: 0 passed, 1 failed (each failure is logged)
	int Run(const ApplicationCommandLine& options);
}
