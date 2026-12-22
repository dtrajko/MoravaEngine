/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "Shader.h"

#include "H2M/Core/Assertions.h"
#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLShaderH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#endif
#include "H2M/Renderer/RendererAPI.h"

#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Shader.h"
#endif

#include <filesystem>


namespace H2M
{

	std::vector<Ref<Shader>> Shader::s_AllShaders;

	void Shader::DeclareSharedSetLayout(uint32_t set, RHI::BindingLayout* layout)
	{
#if defined(GRAPHICS_API_VULKAN)
		VulkanShaderH2M::DeclareSetLayout(set, layout);
#else
		(void)set;
		(void)layout;
#endif
	}

	void Shader::ClearSharedSetLayouts()
	{
#if defined(GRAPHICS_API_VULKAN)
		VulkanShaderH2M::ClearDeclaredLayouts();
#endif
	}

	void Shader::ClearSharedUniformBuffers()
	{
#if defined(GRAPHICS_API_VULKAN)
		VulkanShaderH2M::ClearUniformBuffers();
#endif
	}

	Ref<Shader> Shader::Create(const std::string& filepath, bool forceCompile)
	{
		Log::GetLogger()->info("Shader::Create('{0}')", filepath.c_str());

		Ref<Shader> result = Ref<Shader>();

		switch (H2M::RendererAPI::Current())
		{
			case H2M::RendererAPIType::None: return Ref<Shader>();
#if defined(GRAPHICS_API_OPENGL)
			case H2M::RendererAPIType::OpenGL:
				result = Ref<OpenGLShaderH2M>::Create(filepath, forceCompile);
				break;
#endif
#if defined(GRAPHICS_API_VULKAN)
			case H2M::RendererAPIType::Vulkan:
				result = Ref<VulkanShaderH2M>::Create(filepath, forceCompile);
				break;
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case H2M::RendererAPIType::DX11:
				result = Ref<DX11Shader>::Create(filepath, forceCompile);
				break;
#endif
			default: break;
		}
		s_AllShaders.push_back(result);
		return result;
	}

	Ref<Shader> Shader::CreateFromString(const std::string& source)
	{
		Log::GetLogger()->info("Shader::CreateFromString('{0}')", source.c_str());

		Ref<Shader> result = Ref<Shader>();

		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   return Ref<Shader>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: result = OpenGLShaderH2M::CreateFromString(source);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: result = VulkanShaderH2M::CreateFromString(source);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:   result = DX11Shader::CreateFromString(source);
#endif
			default: break;
		}
		s_AllShaders.push_back(result);
		return result;
	}

	ShaderLibrary::ShaderLibrary()
	{
	}

	ShaderLibrary::~ShaderLibrary()
	{
	}

	void ShaderLibrary::Add(const Ref<Shader>& shader)
	{
		auto& name = shader->GetName();
		MORAVA_CORE_ASSERT(m_Shaders.find(name) == m_Shaders.end());
		m_Shaders[name] = shader;

		// m_Shaders.insert(std::make_pair(name, shader));
	}

	void ShaderLibrary::Load(const std::string& path, bool forceCompile)
	{
		// Shaders are keyed by name (the file name without extension). Check before creating the shader:
		// creating it compiles/reflects it and allocates GPU resources, which was wasted for duplicates.
		const std::string expectedName = std::filesystem::path(path).stem().string();
		if (m_Shaders.find(expectedName) != m_Shaders.end())
		{
			Log::GetLogger()->trace("ShaderLibrary::Load: shader '{0}' is already loaded", expectedName);
			return;
		}

		Log::GetLogger()->info("ShaderLibrary::Load(path: '{0}')", path);

		auto shader = Shader::Create(path, forceCompile);
		auto& name = shader->GetName();

		if (m_Shaders.find(name) != m_Shaders.end())
		{
			// Only reachable if a shader's name differs from its file name
			Log::GetLogger()->warn("ShaderLibrary::Load: the shader (path: '{0}', name: '{1}') already exists in ShaderLibrary!", path, name);
			return;
		}

		m_Shaders[name] = shader;

		// m_Shaders.insert(std::make_pair(name, shader));
	}

	void ShaderLibrary::Load(const std::string& name, const std::string& path)
	{
		Log::GetLogger()->info("ShaderLibrary::Load(name: '{0}', path: '{1}')", name, path);

		MORAVA_CORE_ASSERT(m_Shaders.find(name) == m_Shaders.end());
		m_Shaders[name] = Shader::Create(path, true);

		// m_Shaders.insert(std::make_pair(name, shader));
	}

	Ref<Shader> ShaderLibrary::Get(const std::string& name)
	{
		// MORAVA_CORE_ASSERT(m_Shaders.find(name) != m_Shaders.end());
		if (m_Shaders.find(name) == m_Shaders.end())
		{
			Log::GetLogger()->error("ShaderLibrary::Get - shader '{0}' not found in ShaderLibrary!", name);
			return Ref<Shader>();
		}
		return m_Shaders.at(name);
	}

	// ---------------------------------------------------------------

	bool Shader::HasVSMaterialUniformBuffer()
	{
		Log::GetLogger()->warn("Shader::HasVSMaterialUniformBuffer - Method not implemented!");
		return false;
	}

	bool Shader::HasPSMaterialUniformBuffer()
	{
		Log::GetLogger()->warn("Shader::HasPSMaterialUniformBuffer - Method not implemented!");
		return false;
	}

	H2M::ByteBuffer Shader::GetVSMaterialUniformBuffer()
	{
		Log::GetLogger()->warn("Shader::GetVSMaterialUniformBuffer - Method not implemented!");
		return H2M::ByteBuffer();
	}

	H2M::ByteBuffer Shader::GetPSMaterialUniformBuffer()
	{
		Log::GetLogger()->warn("Shader::GetPSMaterialUniformBuffer - Method not implemented!");
		return H2M::ByteBuffer();
	}

	ShaderUniform::ShaderUniform(const std::string& name, ShaderUniformType type, uint32_t size, uint32_t offset)
		: m_Name(name), m_Type(type), m_Size(size), m_Offset(offset)
	{
	}

	std::string ShaderUniform::UniformTypeToString(ShaderUniformType type)
	{
		switch (type)
		{
		case ShaderUniformType::Bool:  return "Boolean";
		case ShaderUniformType::Int:   return "Int";
		case ShaderUniformType::Float: return "Float";
		default:                          return "None";
		}
	}

}
