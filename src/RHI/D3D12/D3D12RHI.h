#pragma once

#include "RHI/RHIDevice.h"
#include "RHI/GpuChoice.h"


/**
 * The RHI's DirectX 12 backend (docs/rendering/RHI_Plan.html, phase D). No DirectX header here: the rest of the engine sees
 * only this.
 */
namespace RHI::D3D12
{
	// This computer's GPUs for DirectX 12 (Windows' own software renderer among them)
	std::vector<GpuDescription> ListGpus();
	// From now on it has none (--no-d3d12: to test what happens then)
	void PretendMissing();

	Device* CreateDevice(const DeviceDesc& desc);

	// The debug layer's errors since the device was made (each is logged; 0 without DeviceDesc::EnableValidation)
	uint64_t GetErrorCount(Device* device);
}
