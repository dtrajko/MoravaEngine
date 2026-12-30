// Before the engine's headers (as in RHIShader.cpp): its ImageFormat would be ambiguous with the engine's
#include <spirv_glsl.hpp>
#if defined(GRAPHICS_API_D3D12)
#include <spirv_hlsl.hpp>
#endif

#include "ShaderCompile.h"
#include "ShaderCompileDXIL.h"

#include "Platform/RHI/RHIShader.h"
#include "RHI/Vulkan/VulkanTarget.h"
#include "Renderer/ShaderSource.h"

#include <shaderc/shaderc.hpp>

#include <array>
#include <cctype>
#include <filesystem>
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

	static shaderc_shader_kind GetShaderKind(RHI::ShaderType stage)
	{
		return stage == RHI::ShaderType::Vertex ? shaderc_vertex_shader : stage == RHI::ShaderType::Fragment ? shaderc_fragment_shader : shaderc_compute_shader;
	}

	// The renderer's Basic level (RHI/GpuFeatures.h): what the shaders ask for
	static void DefineLevel(shaderc::CompileOptions& options, RHI::RendererLevel level)
	{
		if (level == RHI::RendererLevel::Basic)
		{
			options.AddMacroDefinition("RENDERER_BASIC", "1");
		}
	}

	static bool Compile(const std::string& source, RHI::ShaderType stage, const std::string& path, RHI::RendererLevel level, std::vector<uint32_t>& spirv, std::string& error)
	{
		shaderc::Compiler compiler;
		shaderc::CompileOptions options;
		DefineLevel(options, level);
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
		RHIShader::TextCompiler wgsl = nullptr, dxil = nullptr;
#if defined(GRAPHICS_API_WEBGPU)
		wgsl = &CompileWGSL;
#endif
#if defined(GRAPHICS_API_D3D12)
		dxil = &CompileDXIL;
#endif
		RHIShader::SetCompilers(&Compile, wgsl, dxil);
	}

#if defined(GRAPHICS_API_WEBGPU)
	// For Vulkan 1.1 (SPIR-V 1.3): the newest Tint reads
	static bool CompileForWebGPU(std::string source, RHI::ShaderType stage, const std::string& path, RHI::RendererLevel level, std::vector<uint32_t>& spirv, std::string& error)
	{
		shaderc::Compiler compiler;
		shaderc::CompileOptions options;
		DefineLevel(options, level);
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

	bool CompileWGSL(const std::string& source, RHI::ShaderType stage, const std::string& path, RHI::RendererLevel level, std::string& wgsl, std::string& error)
	{
		std::vector<uint32_t> spirv;
		if (!CompileForWebGPU(source, stage, path, level, spirv, error))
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
		wgsl = std::move(result.Text);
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
			if (!Compile(text, stage, path, RHI::GetRendererLevel(), vulkan, error) || !CompileForWebGPU(text, stage, path, RHI::GetRendererLevel(), webgpu, error))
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

#if defined(GRAPHICS_API_D3D12)
	bool CompileDXIL(const std::string& stageSource, RHI::ShaderType stage, const std::string& path, RHI::RendererLevel level, std::string& dxil, std::string& error)
	{
		constexpr uint32_t DrawSpace = 4; // (after the binding sets' 0 to 3)
		std::string source = stageSource;
		shaderc::Compiler shaderCompiler;
		shaderc::CompileOptions options;
		options.SetTargetEnvironment(shaderc_target_env_vulkan, static_cast<shaderc_env_version>(MoravaVulkanVersion));
		options.SetIncluder(std::make_unique<Includer>());
		options.AddMacroDefinition("RHI_D3D12", "1");
		DefineLevel(options, level);
		if (stage == RHI::ShaderType::Vertex)
		{
			// The shader's main becomes a function (it may return early), as for WebGPU
			options.AddMacroDefinition("main", "MoravaShaderMain");
			source += "\n#undef main\nlayout (std140, set = 4, binding = 1) uniform MoravaClip { float u_MoravaClipY; };\n"
				"void main()\n{\n\tMoravaShaderMain();\n\tgl_Position.y *= u_MoravaClipY;\n}\n";
		}
		const shaderc::SpvCompilationResult module = shaderCompiler.CompileGlslToSpv(source, GetShaderKind(stage), path.c_str(), options);
		if (module.GetCompilationStatus() != shaderc_compilation_status_success)
		{
			error = module.GetErrorMessage();
			return false;
		}

		std::string hlsl;
		try // (SPIRV-Cross says with an exception what HLSL can't do)
		{
			spirv_cross::CompilerHLSL compiler(std::vector<uint32_t>(module.cbegin(), module.cend()));
			spirv_cross::CompilerHLSL::Options hlslOptions;
			hlslOptions.shader_model = 65;
			hlslOptions.support_nonzero_base_vertex_base_instance = true;
			hlslOptions.flatten_matrix_vertex_input_semantics = true; // (a matrix per instance: TEXCOORD7 to 10, a location each)
			compiler.set_hlsl_options(hlslOptions);
			compiler.set_hlsl_aux_buffer_binding(spirv_cross::HLSL_AUX_BINDING_BASE_VERTEX_INSTANCE, 0, DrawSpace);
			spirv_cross::HLSLResourceBinding drawConstants;
			drawConstants.stage = compiler.get_execution_model();
			drawConstants.desc_set = spirv_cross::ResourceBindingPushConstantDescriptorSet;
			drawConstants.binding = spirv_cross::ResourceBindingPushConstantBinding;
			drawConstants.cbv.register_space = DrawSpace;
			drawConstants.cbv.register_binding = 2;
			compiler.add_hlsl_resource_binding(drawConstants);
			if (const spirv_cross::VariableID groups = compiler.remap_num_workgroups_builtin()) // (0: the shader doesn't ask)
			{
				compiler.set_decoration(groups, spv::DecorationDescriptorSet, DrawSpace);
				compiler.set_decoration(groups, spv::DecorationBinding, 3);
			}
			hlsl = compiler.compile();
		}
		catch (const std::exception& exception)
		{
			error = std::string("no HLSL: ") + exception.what();
			return false;
		}
		return CompileHLSL(hlsl, stage == RHI::ShaderType::Vertex ? "vs_6_5" : stage == RHI::ShaderType::Fragment ? "ps_6_5" : "cs_6_5", path, dxil, error);
	}
#endif

#if defined(GRAPHICS_API_WEBGPU) || defined(GRAPHICS_API_D3D12)
	bool CompilesForVulkan(const std::string& path)
	{
		std::string source, error;
		ShaderSource::ReadTextFile(path, source);
		for (const auto& [stage, text] : ShaderSource::SplitStages(source))
		{
			std::vector<uint32_t> spirv;
			if (!Compile(text, stage, path, RHI::GetRendererLevel(), spirv, error))
			{
				return false;
			}
		}
		return true;
	}
#endif
}
