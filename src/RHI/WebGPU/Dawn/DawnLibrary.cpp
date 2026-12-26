#include "DawnLibrary.h"

#include <dawn/native/DawnNative.h>

#include <src/tint/api/tint.h>
#include <src/tint/lang/core/ir/module.h>
#include <src/tint/lang/spirv/reader/reader.h>
#include <src/tint/lang/wgsl/writer/writer.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <mutex>
#include <string>
#include <string_view>
#include <vector>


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

extern "C" size_t MoravaDawnListAdapters(WGPUInstance instance, const WGPURequestAdapterOptions* options, WGPUAdapter* out, size_t capacity)
{
	// (Dawn's own name for the same object)
	const dawn::native::Instance native(reinterpret_cast<dawn::native::InstanceBase*>(instance));
	const std::vector<dawn::native::Adapter> adapters = native.EnumerateAdapters(options);
	for (size_t i = 0; i < adapters.size() && i < capacity; i++)
	{
		out[i] = adapters[i].Get();
		wgpuAdapterAddRef(out[i]);
	}
	return adapters.size();
}

extern "C" void MoravaDawnSpirvToWgsl(const uint32_t* words, size_t wordCount, const uint32_t (*combined)[2], size_t combinedCount,
	void (*done)(void* user, int succeeded, const char* text, size_t length), void* user)
{
	const auto fail = [&](const std::string& why) { done(user, 0, why.data(), why.size()); };

	static std::once_flag s_Initialized;
	std::call_once(s_Initialized, [] { tint::Initialize(); });

	tint::spirv::reader::Options readerOptions;
	for (size_t i = 0; i < combinedCount; i++)
	{
		// (only these: Tint moves a sampler without a texture by this map too)
		readerOptions.sampler_mappings[{ combined[i][0], combined[i][1] }] = { combined[i][0], combined[i][1] + 128 };
	}
	auto module = tint::spirv::reader::ReadIR(std::vector<uint32_t>(words, words + wordCount), readerOptions);
	if (module != tint::Success)
	{
		return fail(module.Failure().reason);
	}

	tint::wgsl::writer::Options writerOptions;
	// textureSample in a branch: GLSL on Vulkan allows it, and so does WGSL with this
	writerOptions.allow_non_uniform_derivatives = true;
	writerOptions.allowed_features = tint::wgsl::AllowedFeatures::Everything();
	auto output = tint::wgsl::writer::WgslFromIR(module.Get(), writerOptions);
	if (output != tint::Success)
	{
		return fail(output.Failure().reason);
	}
	done(user, 1, output->wgsl.data(), output->wgsl.size());
}
