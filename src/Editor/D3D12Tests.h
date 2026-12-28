#pragma once

struct ApplicationCommandLine;


/**
 * The checks of the RHI's DirectX 12 backend from the command line (docs/rendering/RHI_Plan.html, phase D):
 * --d3d12-shaders makes every shader's DXIL. Without a window.
 */
namespace D3D12Tests
{
	bool IsAsked(const ApplicationCommandLine& options);
	// The process's exit code: 0 passed, 1 failed (each failure is logged)
	int Run(const ApplicationCommandLine& options);
}
