#pragma once

#include "RHI/RHIDevice.h"
#include "RHI/GpuChoice.h"

#include <string>


/**
 * The RHI's WebGPU backend (docs/rendering/RHI_Plan.html, phase W1): Dawn on the desktop, the browser's own WebGPU later.
 * No WebGPU header here: the rest of the engine sees only this.
 */
namespace RHI::WebGPU
{
	// The graphics API Dawn runs on: "vulkan", "d3d12", or empty (Vulkan, else what there is). Before RHI::CreateDevice
	void SetNativeAPI(const std::string& name);

	// With no SetNativeAPI: Direct3D 12 is tried before Vulkan (a finished game on Windows)
	void SetPreferDirect3D12(bool prefer);

	// This machine's GPUs with an API WebGPU can run on, of the first such API (see SetNativeAPI)
	std::vector<GpuDescription> ListGpus();

	Device* CreateDevice(const DeviceDesc& desc);

	// The WebGPU errors since the device was made (each is logged)
	uint64_t GetErrorCount(Device* device);
}
