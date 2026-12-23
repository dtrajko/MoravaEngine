#pragma once

#include "RHI/RHITypes.h"

#include <filesystem>
#include <map>
#include <set>
#include <string>


/**
 * A shader file as text: its stages (each after a "#type vertex", "#type fragment" or "#type compute" line) and the files it
 * includes. Used by whatever compiles it: to SPIR-V for Vulkan (VulkanShader), to WGSL for WebGPU (Assets/ShaderCompile).
 */
namespace ShaderSource
{
	bool ReadTextFile(const std::filesystem::path& path, std::string& text);

	std::map<RHI::ShaderType, std::string> SplitStages(const std::string& source);

	// The files a shader includes, directly or through others
	std::set<std::filesystem::path> GetIncludes(const std::filesystem::path& shader);

	// Whether a file made from the shader is older than it or a file it includes (or isn't there). A shader that isn't there: false
	bool IsOlderThanSource(const std::filesystem::path& cached, const std::filesystem::path& shader);
}
