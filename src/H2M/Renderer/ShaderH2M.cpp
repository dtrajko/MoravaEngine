/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "ShaderH2M.h"

#include "H2M/Core/AssertH2M.h"
#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLShaderH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#endif
#include "H2M/Renderer/RendererAPI_H2M.h"

#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Shader.h"
#endif

#include <filesystem>


namespace H2M
{

	std::vector<RefH2M<ShaderH2M>> ShaderH2M::s_AllShaders;

	void ShaderH2M::DeclareSharedSetLayout(uint32_t set, RHI::BindingLayout* layout)
	{
#if defined(GRAPHICS_API_VULKAN)
		VulkanShaderH2M::DeclareSetLayout(set, layout);
#else
		(void)set;
		(void)layout;
#endif
	}

	void ShaderH2M::ClearSharedSetLayouts()
	{
#if defined(GRAPHICS_API_VULKAN)
		VulkanShaderH2M::ClearDeclaredLayouts();
#endif
	}

	void ShaderH2M::ClearSharedUniformBuffers()
	{
#if defined(GRAPHICS_API_VULKAN)
		VulkanShaderH2M::ClearUniformBuffers();
#endif
	}

	RefH2M<ShaderH2M> ShaderH2M::Create(const std::string& filepath, bool forceCompile)
	{
		Log::GetLogger()->info("ShaderH2M::Create('{0}')", filepath.c_str());

		RefH2M<ShaderH2M> result = RefH2M<ShaderH2M>();

		switch (H2M::RendererAPI_H2M::Current())
		{
			case H2M::RendererAPITypeH2M::None: return RefH2M<ShaderH2M>();
#if defined(GRAPHICS_API_OPENGL)
			case H2M::RendererAPITypeH2M::OpenGL:
				result = RefH2M<OpenGLShaderH2M>::Create(filepath, forceCompile);
				break;
#endif
#if defined(GRAPHICS_API_VULKAN)
			case H2M::RendererAPITypeH2M::Vulkan:
				result = RefH2M<VulkanShaderH2M>::Create(filepath, forceCompile);
				break;
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case H2M::RendererAPITypeH2M::DX11:
				result = RefH2M<DX11Shader>::Create(filepath, forceCompile);
				break;
#endif
			default: break;
		}
		s_AllShaders.push_back(result);
		return result;
	}

	RefH2M<ShaderH2M> ShaderH2M::CreateFromString(const std::string& source)
	{
		Log::GetLogger()->info("ShaderH2M::CreateFromString('{0}')", source.c_str());

		RefH2M<ShaderH2M> result = RefH2M<ShaderH2M>();

		switch (RendererAPI_H2M::Current())
		{
			case RendererAPITypeH2M::None:   return RefH2M<ShaderH2M>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPITypeH2M::OpenGL: result = OpenGLShaderH2M::CreateFromString(source);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPITypeH2M::Vulkan: result = VulkanShaderH2M::CreateFromString(source);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPITypeH2M::DX11:   result = DX11Shader::CreateFromString(source);
#endif
			default: break;
		}
		s_AllShaders.push_back(result);
		return result;
	}

	ShaderLibraryH2M::ShaderLibraryH2M()
	{
	}

	ShaderLibraryH2M::~ShaderLibraryH2M()
	{
	}

	void ShaderLibraryH2M::Add(const RefH2M<ShaderH2M>& shader)
	{
		auto& name = shader->GetName();
		H2M_CORE_ASSERT(m_Shaders.find(name) == m_Shaders.end());
		m_Shaders[name] = shader;

		// m_Shaders.insert(std::make_pair(name, shader));
	}

	void ShaderLibraryH2M::Load(const std::string& path, bool forceCompile)
	{
		// Shaders are keyed by name (the file name without extension). Check before creating the shader:
		// creating it compiles/reflects it and allocates GPU resources, which was wasted for duplicates.
		const std::string expectedName = std::filesystem::path(path).stem().string();
		if (m_Shaders.find(expectedName) != m_Shaders.end())
		{
			Log::GetLogger()->trace("ShaderLibraryH2M::Load: shader '{0}' is already loaded", expectedName);
			return;
		}

		Log::GetLogger()->info("ShaderLibraryH2M::Load(path: '{0}')", path);

		auto shader = ShaderH2M::Create(path, forceCompile);
		auto& name = shader->GetName();

		if (m_Shaders.find(name) != m_Shaders.end())
		{
			// Only reachable if a shader's name differs from its file name
			Log::GetLogger()->warn("ShaderLibraryH2M::Load: the shader (path: '{0}', name: '{1}') already exists in ShaderLibraryH2M!", path, name);
			return;
		}

		m_Shaders[name] = shader;

		// m_Shaders.insert(std::make_pair(name, shader));
	}

	void ShaderLibraryH2M::Load(const std::string& name, const std::string& path)
	{
		Log::GetLogger()->info("ShaderLibraryH2M::Load(name: '{0}', path: '{1}')", name, path);

		H2M_CORE_ASSERT(m_Shaders.find(name) == m_Shaders.end());
		m_Shaders[name] = ShaderH2M::Create(path, true);

		// m_Shaders.insert(std::make_pair(name, shader));
	}

	RefH2M<ShaderH2M> ShaderLibraryH2M::Get(const std::string& name)
	{
		// H2M_CORE_ASSERT(m_Shaders.find(name) != m_Shaders.end());
		if (m_Shaders.find(name) == m_Shaders.end())
		{
			Log::GetLogger()->error("ShaderLibraryH2M::Get - shader '{0}' not found in ShaderLibrary!", name);
			return RefH2M<ShaderH2M>();
		}
		return m_Shaders.at(name);
	}

	// ---------------------------------------------------------------

	bool ShaderH2M::HasVSMaterialUniformBuffer()
	{
		Log::GetLogger()->warn("ShaderH2M::HasVSMaterialUniformBuffer - Method not implemented!");
		return false;
	}

	bool ShaderH2M::HasPSMaterialUniformBuffer()
	{
		Log::GetLogger()->warn("ShaderH2M::HasPSMaterialUniformBuffer - Method not implemented!");
		return false;
	}

	H2M::BufferH2M ShaderH2M::GetVSMaterialUniformBuffer()
	{
		Log::GetLogger()->warn("ShaderH2M::GetVSMaterialUniformBuffer - Method not implemented!");
		return H2M::BufferH2M();
	}

	H2M::BufferH2M ShaderH2M::GetPSMaterialUniformBuffer()
	{
		Log::GetLogger()->warn("ShaderH2M::GetPSMaterialUniformBuffer - Method not implemented!");
		return H2M::BufferH2M();
	}

	ShaderUniformH2M::ShaderUniformH2M(const std::string& name, ShaderUniformTypeH2M type, uint32_t size, uint32_t offset)
		: m_Name(name), m_Type(type), m_Size(size), m_Offset(offset)
	{
	}

	std::string ShaderUniformH2M::UniformTypeToString(ShaderUniformTypeH2M type)
	{
		switch (type)
		{
		case ShaderUniformTypeH2M::Bool:  return "Boolean";
		case ShaderUniformTypeH2M::Int:   return "Int";
		case ShaderUniformTypeH2M::Float: return "Float";
		default:                          return "None";
		}
	}

}
