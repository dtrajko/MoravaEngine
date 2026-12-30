#pragma once

#include "RHI/GpuFeatures.h"
#include "RHI/RHITypes.h"

#include <string>


/**
 * GLSL to SPIR-V through shaderc: in the editor's part of the engine, not in the core. A player reads the shaders a pack holds
 * (docs/engine/Game_Engine_Runtime_Guide.html, 10.3) and never compiles, and doesn't link shaderc.
 */
namespace ShaderCompile
{
	// Gives RHIShader the compilers, at the editor's startup
	void Install();

#if defined(GRAPHICS_API_WEBGPU)
	/**
	 * One stage of a shader file in WGSL, for the RHI's WebGPU backend (docs/rendering/RHI_Plan.html, W1.2): GLSL to SPIR-V by
	 * shaderc, then to WGSL by Tint (in MoravaDawn.dll); RHIShader::GetWGSL keeps it in the shaders' cache. The same files as for
	 * Vulkan; RHI_WEBGPU is defined in them. What is done for the shaders, so none of them has to (when it changes:
	 * RHIShader.cpp, s_WGSLVersion):
	 * - the draw constants are a constant buffer (Include/DrawConstants.glslh);
	 * - a combined sampler ("sampler2D") becomes a texture at its binding and a sampler at its binding + 128;
	 * - a vertex shader's position gets the backend's direction of y (RHI/WebGPU/WebGPUPipeline.h).
	 * Can run on several threads. False: error says why.
	 */
	bool CompileWGSL(const std::string& source, RHI::ShaderType stage, const std::string& path, RHI::RendererLevel level, std::string& wgsl, std::string& error);

	// For the check of all shaders (Editor/WebGPUTests): what differs in the draw constants' memory between Vulkan's push
	// constants and WebGPU's constant buffer (whose arrays have 16 bytes an element); empty: nothing. And whether the shader
	// compiles for Vulkan at all (the old OpenGL ones don't)
	std::string CompareDrawConstants(const std::string& path);
#endif

#if defined(GRAPHICS_API_D3D12)
	/**
	 * One stage of a shader file in DXIL, for the RHI's DirectX 12 backend (docs/rendering/RHI_Plan.html, D1.1): GLSL to SPIR-V by
	 * shaderc, to HLSL by SPIRV-Cross, to DXIL by DXC; RHIShader::GetDXIL keeps it in the shaders' cache. RHI_D3D12 is defined in
	 * the shaders. A set is a register space, a binding keeps its number (t, u, b or s by its kind; a combined sampler has the
	 * texture's number as its s). Vertex inputs are TEXCOORD<location>. What the backend sets for each draw is in space 4 (when
	 * something here changes: RHIShader.cpp, s_DXILVersion):
	 * - b0: the draw's first vertex and first instance, which SV_VertexID and SV_InstanceID leave out;
	 * - b1: the direction of the position's y (clip space points up, Vulkan's down);
	 * - b2: the draw constants;
	 * - b3: the dispatch's thread groups (gl_NumWorkGroups, which HLSL doesn't have).
	 * Can run on several threads. False: error says why.
	 */
	bool CompileDXIL(const std::string& source, RHI::ShaderType stage, const std::string& path, RHI::RendererLevel level, std::string& dxil, std::string& error);
#endif

#if defined(GRAPHICS_API_WEBGPU) || defined(GRAPHICS_API_D3D12)
	bool CompilesForVulkan(const std::string& path);
#endif
}
