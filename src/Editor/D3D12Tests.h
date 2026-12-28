#pragma once

struct ApplicationCommandLine;


/**
 * The checks of the RHI's DirectX 12 backend from the command line (docs/rendering/RHI_Plan.html, phase D):
 * --d3d12-test runs the RHI's self-test, --d3d12-shaders makes every shader's DXIL and a pipeline of its stages,
 * --d3d12-resources makes the renderer's resources and reads back what is drawn with them. Without a window; with --validation
 * DirectX 12's debug layer checks, and what it finds is a failure.
 */
namespace D3D12Tests
{
	bool IsAsked(const ApplicationCommandLine& options);
	// The process's exit code: 0 passed, 1 failed (each failure is logged)
	int Run(const ApplicationCommandLine& options);
}
