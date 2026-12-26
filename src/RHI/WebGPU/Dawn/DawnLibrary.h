#pragma once

#include <webgpu/webgpu.h>

#include <cstddef>
#include <cstdint>


/**
 * What MoravaDawn.dll adds to Dawn's own webgpu.h functions (which it exports as they are). Dawn is Google's WebGPU library,
 * the one in Chrome; a browser brings its own, so nothing here exists there.
 *
 * Why a DLL: Dawn's prebuilt release uses the DLL C runtime (/MD), the engine the static one (/MT), and the two can't be in
 * one executable. The interface between them is C: no C++ object crosses it. Dawn's 560 MB static library is also linked once,
 * not with every build of the editor.
 */
extern "C"
{
	// wgpuCreateInstance, with the folders Dawn loads the graphics APIs' libraries from besides the executable's: the
	// system's (vulkan-1.dll, d3dcompiler_47.dll)
	__declspec(dllexport) WGPUInstance MoravaDawnCreateInstance(int backendValidation);

	// The GPUs an API (WGPUBackendType) has, each as an adapter the caller releases, into out (room for capacity of them): how
	// many there are. webgpu.h itself gives only one, of the browser's choice
	__declspec(dllexport) size_t MoravaDawnListAdapters(WGPUInstance instance, const WGPURequestAdapterOptions* options, WGPUAdapter* out, size_t capacity);

	// SPIR-V (1.3 at most: compiled for Vulkan 1.1) to WGSL, by Tint, Dawn's shader compiler. Calls done once, before it returns,
	// with the WGSL (1) or what is wrong (0). WGSL has no combined samplers ("sampler2D"): one becomes a texture, at its own
	// binding, and a sampler at its binding + 128 (RHI::WebGPU::CombinedSamplerOffset). combined: those of the shader, each as its
	// set and its binding (combinedCount pairs)
	__declspec(dllexport) void MoravaDawnSpirvToWgsl(const uint32_t* words, size_t wordCount, const uint32_t (*combined)[2], size_t combinedCount,
		void (*done)(void* user, int succeeded, const char* text, size_t length), void* user);
}
