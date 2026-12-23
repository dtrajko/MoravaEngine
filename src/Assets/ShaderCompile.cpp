// Before the engine's headers (as in VulkanShader.cpp): its ImageFormat would be ambiguous with the engine's
#include <spirv_glsl.hpp>

#include "ShaderCompile.h"

#include "Platform/Vulkan/VulkanShader.h"
#include "RHI/Vulkan/VulkanTarget.h"
#include "Renderer/ShaderSource.h"

#include <shaderc/shaderc.hpp>

#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>

#if defined(GRAPHICS_API_WEBGPU)
extern "C" __declspec(dllimport) void MoravaDawnSpirvToWgsl(const uint32_t* words, size_t wordCount, const uint32_t (*combined)[2], size_t combinedCount,
	void (*done)(void* user, int succeeded, const char* text, size_t length), void* user); // (RHI/WebGPU/Dawn/DawnLibrary.h)
#endif


namespace ShaderCompile
{
	// #include "file" in shaders: the path is relative to the file that includes it (e.g. "Include/PBR_FrameSet.glslh")
	class Includer : public shaderc::CompileOptions::IncluderInterface
	{
		struct IncludeData
		{
			std::string Name;
			std::string Content;
		};

	public:
		shaderc_include_result* GetInclude(const char* requestedSource, shaderc_include_type, const char* requestingSource, size_t) override
		{
			std::filesystem::path path = std::filesystem::path(requestingSource).parent_path() / requestedSource;
			IncludeData* data = new IncludeData();
			if (ShaderSource::ReadTextFile(path, data->Content))
			{
				data->Name = path.lexically_normal().generic_string();
			}
			else
			{
				data->Content = "cannot open include file '" + path.generic_string() + "'"; // an empty name reports the content as the error
			}
			return new shaderc_include_result{ data->Name.c_str(), data->Name.size(), data->Content.c_str(), data->Content.size(), data };
		}

		void ReleaseInclude(shaderc_include_result* result) override
		{
			delete static_cast<IncludeData*>(result->user_data);
			delete result;
		}
	};

	static shaderc_shader_kind GetShaderKind(VkShaderStageFlagBits stage)
	{
		switch (stage)
		{
			case VK_SHADER_STAGE_VERTEX_BIT:   return shaderc_vertex_shader;
			case VK_SHADER_STAGE_FRAGMENT_BIT: return shaderc_fragment_shader;
			default:                           return shaderc_compute_shader;
		}
	}

	static bool Compile(const std::string& source, VkShaderStageFlagBits stage, const std::string& path, std::vector<uint32_t>& spirv, std::string& error)
	{
		shaderc::Compiler compiler;
		shaderc::CompileOptions options;
		// shaderc's version numbers are Vulkan's own encoding (variant 0), so the target version converts as it is
		static_assert(static_cast<uint32_t>(shaderc_env_version_vulkan_1_2) == VK_API_VERSION_1_2, "shaderc's Vulkan version encoding changed");
		options.SetTargetEnvironment(shaderc_target_env_vulkan, static_cast<shaderc_env_version>(MoravaVulkanVersion));
		options.SetIncluder(std::make_unique<Includer>());

		const shaderc::SpvCompilationResult module = compiler.CompileGlslToSpv(source, GetShaderKind(stage), path.c_str(), options);
		if (module.GetCompilationStatus() != shaderc_compilation_status_success)
		{
			error = module.GetErrorMessage();
			return false;
		}
		spirv.assign(module.cbegin(), module.cend());
		return true;
	}

	void Install()
	{
		VulkanShader::SetCompiler(&Compile);
	}

#if defined(GRAPHICS_API_WEBGPU)
	// In a cached file's first line: another number when what is made changes, so older files are made again
	static const std::string s_WGSLVersion = "// WGSL 1\n";

	static shaderc_shader_kind GetShaderKind(RHI::ShaderType stage)
	{
		return stage == RHI::ShaderType::Vertex ? shaderc_vertex_shader : stage == RHI::ShaderType::Fragment ? shaderc_fragment_shader : shaderc_compute_shader;
	}

	// For Vulkan 1.1 (SPIR-V 1.3): the newest Tint reads
	static bool CompileForWebGPU(std::string source, RHI::ShaderType stage, const std::string& path, std::vector<uint32_t>& spirv, std::string& error)
	{
		shaderc::Compiler compiler;
		shaderc::CompileOptions options;
		options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_1);
		options.SetIncluder(std::make_unique<Includer>());
		options.AddMacroDefinition("RHI_WEBGPU", "1");
		if (stage == RHI::ShaderType::Vertex)
		{
			// The shader's main becomes a function (it may return early), called by one that turns y where the pipeline asks for it
			options.AddMacroDefinition("main", "MoravaShaderMain");
			source += "\n#undef main\nlayout (constant_id = 1000) const float c_MoravaClipY = 1.0;\n"
				"void main()\n{\n\tMoravaShaderMain();\n\tgl_Position.y *= c_MoravaClipY;\n}\n";
		}
		const shaderc::SpvCompilationResult module = compiler.CompileGlslToSpv(source, GetShaderKind(stage), path.c_str(), options);
		if (module.GetCompilationStatus() != shaderc_compilation_status_success)
		{
			error = module.GetErrorMessage();
			return false;
		}
		spirv.assign(module.cbegin(), module.cend());
		return true;
	}

	// "@group(0u) @binding(18u) var s_LinearRepeat : sampler;" of a name that is nowhere else in the text: an include declares more
	// than a shader uses, and the backend makes a pipeline's layouts from what the shader declares
	static void RemoveUnusedBindings(std::string& wgsl)
	{
		const auto isName = [](char c) { return std::isalnum((unsigned char)c) || c == '_'; };
		for (size_t at = wgsl.find("@group("); at != std::string::npos;)
		{
			const size_t end = wgsl.find(';', at), colon = wgsl.find(':', at);
			if (end == std::string::npos || colon == std::string::npos || colon > end)
			{
				return;
			}
			const size_t last = wgsl.find_last_not_of(" \n", colon - 1);
			size_t first = last;
			while (first > at && isName(wgsl[first - 1]))
			{
				first--;
			}
			const std::string name = wgsl.substr(first, last + 1 - first);
			size_t uses = 0;
			for (size_t use = wgsl.find(name); use != std::string::npos; use = wgsl.find(name, use + name.size()))
			{
				uses += (use == 0 || !isName(wgsl[use - 1])) && (use + name.size() == wgsl.size() || !isName(wgsl[use + name.size()])) ? 1 : 0;
			}
			if (uses > 1)
			{
				at = wgsl.find("@group(", end);
				continue;
			}
			wgsl.erase(at, end + 1 - at);
			at = wgsl.find("@group(", at);
		}
	}

	bool GetWGSL(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, std::string& error)
	{
		std::string source;
		if (!ShaderSource::ReadTextFile(path, source))
		{
			error = "it can't be read";
			return false;
		}
		const std::filesystem::path file = path;
		stages.clear();
		for (const auto& [stage, text] : ShaderSource::SplitStages(source))
		{
			const char* extension = stage == RHI::ShaderType::Vertex ? ".vert" : stage == RHI::ShaderType::Fragment ? ".frag" : ".comp";
			const std::filesystem::path cached = file.parent_path() / "cached" / (file.filename().string() + ".cached_webgpu" + extension + ".wgsl");
			std::string& wgsl = stages[stage];
			if (!ShaderSource::IsOlderThanSource(cached, file) && ShaderSource::ReadTextFile(cached, wgsl) && wgsl.compare(0, s_WGSLVersion.size(), s_WGSLVersion) == 0)
			{
				continue;
			}

			std::vector<uint32_t> spirv;
			if (!CompileForWebGPU(text, stage, path, spirv, error))
			{
				return false;
			}
			std::vector<std::array<uint32_t, 2>> combined;
			const spirv_cross::Compiler reflection(spirv);
			for (const spirv_cross::Resource& resource : reflection.get_shader_resources().sampled_images)
			{
				combined.push_back({ reflection.get_decoration(resource.id, spv::DecorationDescriptorSet), reflection.get_decoration(resource.id, spv::DecorationBinding) });
			}
			struct Result
			{
				bool Succeeded = false;
				std::string Text;
			} result;
			MoravaDawnSpirvToWgsl(spirv.data(), spirv.size(), reinterpret_cast<const uint32_t(*)[2]>(combined.data()), combined.size(), [](void* user, int succeeded, const char* output, size_t length)
			{
				static_cast<Result*>(user)->Succeeded = succeeded != 0;
				static_cast<Result*>(user)->Text.assign(output, length);
			}, &result);
			if (!result.Succeeded)
			{
				error = "no WGSL: " + result.Text;
				return false;
			}
			RemoveUnusedBindings(result.Text);
			wgsl = s_WGSLVersion + result.Text;

			std::error_code folderError; // (the cache isn't in the repository: a fresh clone has none)
			std::filesystem::create_directories(cached.parent_path(), folderError);
			std::ofstream(cached, std::ios::binary) << wgsl; // (not written: made again next time)
		}
		if (stages.empty())
		{
			error = "it has no stages (#type)";
		}
		return !stages.empty();
	}

	static VkShaderStageFlagBits GetVulkanStage(RHI::ShaderType stage)
	{
		return stage == RHI::ShaderType::Vertex ? VK_SHADER_STAGE_VERTEX_BIT : stage == RHI::ShaderType::Fragment ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_COMPUTE_BIT;
	}

	bool CompilesForVulkan(const std::string& path)
	{
		std::string source, error;
		ShaderSource::ReadTextFile(path, source);
		for (const auto& [stage, text] : ShaderSource::SplitStages(source))
		{
			std::vector<uint32_t> spirv;
			if (!Compile(text, GetVulkanStage(stage), path, spirv, error))
			{
				return false;
			}
		}
		return true;
	}

	// Where a struct's members are, nested ones too: "Name offset stride; ..."
	static void DescribeLayout(const spirv_cross::Compiler& compiler, const spirv_cross::SPIRType& type, std::string& text)
	{
		for (uint32_t i = 0; i < (uint32_t)type.member_types.size(); i++)
		{
			const spirv_cross::SPIRType& member = compiler.get_type(type.member_types[i]);
			text += compiler.get_member_name(type.self, i) + " " + std::to_string(compiler.type_struct_member_offset(type, i));
			if (!member.array.empty())
			{
				text += " stride " + std::to_string(compiler.type_struct_member_array_stride(type, i));
			}
			text += "; ";
			if (member.basetype == spirv_cross::SPIRType::Struct)
			{
				DescribeLayout(compiler, compiler.get_type(member.self), text);
			}
		}
	}

	std::string CompareDrawConstants(const std::string& path)
	{
		std::string source, error;
		ShaderSource::ReadTextFile(path, source);
		for (const auto& [stage, text] : ShaderSource::SplitStages(source))
		{
			std::vector<uint32_t> vulkan, webgpu;
			if (!Compile(text, GetVulkanStage(stage), path, vulkan, error) || !CompileForWebGPU(text, stage, path, webgpu, error))
			{
				return error;
			}
			const spirv_cross::Compiler vulkanCompiler(vulkan), webgpuCompiler(webgpu);
			std::string expected, actual;
			for (const spirv_cross::Resource& resource : vulkanCompiler.get_shader_resources().push_constant_buffers)
			{
				DescribeLayout(vulkanCompiler, vulkanCompiler.get_type(resource.base_type_id), expected);
			}
			for (const spirv_cross::Resource& resource : webgpuCompiler.get_shader_resources().uniform_buffers)
			{
				if (webgpuCompiler.get_decoration(resource.id, spv::DecorationBinding) == 127)
				{
					DescribeLayout(webgpuCompiler, webgpuCompiler.get_type(resource.base_type_id), actual);
				}
			}
			if (expected != actual)
			{
				return "Vulkan: " + expected + " WebGPU: " + actual;
			}
		}
		return {};
	}
#endif
}
