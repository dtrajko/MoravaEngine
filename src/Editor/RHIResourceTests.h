#pragma once

namespace RHI { class Device; }


/**
 * Checks of the renderer's resources (Renderer/Resources on Platform/RHI: textures, buffers, framebuffers, shaders, materials) on
 * whichever backend the device is of, without a window: drawn, read back and compared. --webgpu-resources, --d3d12-resources.
 */
namespace RHIResourceTests
{
	// False: a check failed (each is logged)
	bool Run(RHI::Device* device);
}
