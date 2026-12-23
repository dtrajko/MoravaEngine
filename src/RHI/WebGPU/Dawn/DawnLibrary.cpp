#include "DawnLibrary.h"

#include <dawn/native/DawnNative.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <string>
#include <string_view>


extern "C" WGPUInstance MoravaDawnCreateInstance(int backendValidation)
{
	char folder[MAX_PATH] = {};
	const UINT length = GetSystemDirectoryA(folder, MAX_PATH);
	const std::string system = std::string(folder, length) + "\\";
	std::string_view paths[] = { system };

	dawn::native::DawnInstanceDescriptor dawnDesc;
	dawnDesc.additionalRuntimeSearchPaths = paths;
	dawnDesc.backendValidationLevel = backendValidation ? dawn::native::BackendValidationLevel::Partial : dawn::native::BackendValidationLevel::Disabled;

	// Waiting for the GPU with a timeout: the desktop may (a browser can't)
	const wgpu::InstanceFeatureName features[] = { wgpu::InstanceFeatureName::TimedWaitAny };
	wgpu::InstanceDescriptor desc = {};
	desc.nextInChain = &dawnDesc;
	desc.requiredFeatureCount = 1;
	desc.requiredFeatures = features;
	return wgpuCreateInstance(reinterpret_cast<const WGPUInstanceDescriptor*>(&desc));
}
