#pragma once

#include <webgpu/webgpu.h>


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
}
