/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "ShaderMaterial.h"

#include "H2M/Renderer/RendererAPI.h"

#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLMaterialH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanMaterialH2M.h"
#endif
#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Material.h"
#endif


namespace H2M {

	ShaderMaterial::ShaderMaterial()
	{
	}

	ShaderMaterial::ShaderMaterial(const Ref<Shader>& shader, const std::string& name)
		: m_Shader(shader), m_Name(name)
	{
		// Create(shader, name);
	}

	Ref<ShaderMaterial> ShaderMaterial::Create(const Ref<Shader>& shader, const std::string& name)
	{
		switch (RendererAPI::Current())
		{
			case H2M::RendererAPIType::None:   return Ref<ShaderMaterial>();
#if defined(GRAPHICS_API_OPENGL)
			case H2M::RendererAPIType::OpenGL: return Ref<OpenGLMaterialH2M>::Create(shader, name);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case H2M::RendererAPIType::Vulkan: return Ref<VulkanMaterialH2M>::Create(shader, name);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case H2M::RendererAPIType::DX11:   return Ref<DX11Material>::Create(shader, name);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<ShaderMaterial>();
	}

	ShaderMaterial::~ShaderMaterial()
	{
		Log::GetLogger()->debug("Destroy ShaderMaterial!");
	}

	void ShaderMaterial::AllocateStorage()
	{
		Log::GetLogger()->error("AllocateStorage() not implemented in base class HazelMaterial!");

		//	const auto& shaderBuffers = m_Shader->GetShaderBuffers();
		//	
		//	MORAVA_CORE_ASSERT(shaderBuffers.size() <= 1, "We currently only support ONE material buffer!");
		//	
		//	if (shaderBuffers.size() > 0)
		//	{
		//		const ShaderBuffer& buffer = (*shaderBuffers.begin()).second;
		//		m_UniformStorageBuffer.Allocate(buffer.Size);
		//		m_UniformStorageBuffer.ZeroInitialize();
		//	}
	}

	void ShaderMaterial::Bind()
	{
		Log::GetLogger()->error("Bind() not implemented in base class HazelMaterial!");

		auto& shader = m_Shader;
		shader->Bind();
		const auto& shaderBuffers = GetShader()->GetShaderBuffers();
		MORAVA_CORE_ASSERT(shaderBuffers.size() <= 1, "We currently only support ONE material buffer!");

		//	if (shaderBuffers.size() > 0)
		//	{
		//		const ShaderBuffer& buffer = (*shaderBuffers.begin()).second;
		//	
		//		for (auto& [name, uniform] : buffer.Uniforms)
		//		{
		//			switch (uniform.GetType())
		//			{
		//				//	None = 0, Bool, Int, Float, Vec2, Vec3, Vec4, Mat3, Mat4
		//				case ShaderUniformType::Bool:
		//				{
		//					bool value = m_UniformStorageBuffer.Read<bool>(uniform.GetOffset());
		//					shader->SetUniform(name, value);
		//					break;
		//				}
		//				case ShaderUniformType::Int:
		//				{
		//					int value = m_UniformStorageBuffer.Read<int>(uniform.GetOffset());
		//					shader->SetUniform(name, value);
		//					break;
		//				}
		//				case ShaderUniformType::Float:
		//				{
		//					float value = m_UniformStorageBuffer.Read<float>(uniform.GetOffset());
		//					shader->SetUniform(name, value);
		//					break;
		//				}
		//				case ShaderUniformType::Vec2:
		//				{
		//					const glm::vec2& value = m_UniformStorageBuffer.Read<glm::vec2>(uniform.GetOffset());
		//					shader->SetUniform(name, value);
		//					break;
		//				}
		//				case ShaderUniformType::Vec3:
		//				{
		//					const glm::vec3& value = m_UniformStorageBuffer.Read<glm::vec3>(uniform.GetOffset());
		//					shader->SetUniform(name, value);
		//					break;
		//				}
		//				case ShaderUniformType::Vec4:
		//				{
		//					const glm::vec4& value = m_UniformStorageBuffer.Read<glm::vec4>(uniform.GetOffset());
		//					shader->SetUniform(name, value);
		//					break;
		//				}
		//				case ShaderUniformType::Mat3:
		//				{
		//					const glm::mat3& value = m_UniformStorageBuffer.Read<glm::mat3>(uniform.GetOffset());
		//					shader->SetUniform(name, value);
		//					break;
		//				}
		//				case ShaderUniformType::Mat4:
		//				{
		//					const glm::mat4& value = m_UniformStorageBuffer.Read<glm::mat4>(uniform.GetOffset());
		//					shader->SetUniform(name, value);
		//					break;
		//				}
		//			}
		//		}
		//	}

		BindTextures();
	}

	void ShaderMaterial::BindTextures()
	{
		for (size_t i = 0; i < m_Textures.size(); i++)
		{
			auto& texture = m_Textures[i];
			if (texture)
			{
				texture->Bind((uint32_t)i);
			}
		}
	}

	//////////////////////////////////////////////////////////////////////////////////
	// MaterialInstance
	//////////////////////////////////////////////////////////////////////////////////

	Ref<MaterialInstance> MaterialInstance::Create(const Ref<ShaderMaterial>& material)
	{
		return Ref<MaterialInstance>::Create(material);
	}

	MaterialInstance::MaterialInstance(const Ref<ShaderMaterial>& material, const std::string& name)
		: m_Material(material), m_Name(name)
	{
		m_Material->m_MaterialInstances.insert(this);
		AllocateStorage();
	}

	MaterialInstance::~MaterialInstance()
	{
		m_Material->m_MaterialInstances.erase(this);
	}

	void MaterialInstance::AllocateStorage()
	{
		const auto& shaderBuffers = GetShader()->GetShaderBuffers();

		MORAVA_CORE_ASSERT(shaderBuffers.size() <= 1, "We currently only support ONE material buffer!");

		if (shaderBuffers.size() > 0)
		{
			const ShaderBuffer& buffer = (*shaderBuffers.begin()).second;
			m_UniformStorageBuffer.Allocate(buffer.Size);
			m_UniformStorageBuffer.ZeroInitialize();
		}
	}

	void MaterialInstance::SetFlag(MaterialFlag flag, bool value)
	{
	}

	void MaterialInstance::Bind()
	{
		auto& shader = m_Material->m_Shader;
		shader->Bind();

		const auto& shaderBuffers = GetShader()->GetShaderBuffers();
		MORAVA_CORE_ASSERT(shaderBuffers.size() <= 1, "We currently only support ONE material buffer!");

		if (shaderBuffers.size() > 0)
		{
			const ShaderBuffer& buffer = (*shaderBuffers.begin()).second;

			for (auto& [name, uniform] : buffer.Uniforms)
			{
				switch (uniform.GetType())
				{
					//	None = 0, Bool, Int, Float, Vec2, Vec3, Vec4, Mat3, Mat4
				case ShaderUniformType::Bool:
				{
					bool value = m_UniformStorageBuffer.Read<bool>(uniform.GetOffset());
					shader->SetUniform(name, value);
					break;
				}
				case ShaderUniformType::Int:
				{
					int value = m_UniformStorageBuffer.Read<int>(uniform.GetOffset());
					shader->SetUniform(name, value);
					break;
				}
				case ShaderUniformType::Float:
				{
					float value = m_UniformStorageBuffer.Read<float>(uniform.GetOffset());
					shader->SetUniform(name, value);
					break;
				}
				case ShaderUniformType::Vec2:
				{
					const glm::vec2& value = m_UniformStorageBuffer.Read<glm::vec2>(uniform.GetOffset());
					shader->SetUniform(name, value);
					break;
				}
				case ShaderUniformType::Vec3:
				{
					const glm::vec3& value = m_UniformStorageBuffer.Read<glm::vec3>(uniform.GetOffset());
					shader->SetUniform(name, value);
					break;
				}
				case ShaderUniformType::Vec4:
				{
					const glm::vec4& value = m_UniformStorageBuffer.Read<glm::vec4>(uniform.GetOffset());
					shader->SetUniform(name, value);
					break;
				}
				case ShaderUniformType::Mat3:
				{
					const glm::mat3& value = m_UniformStorageBuffer.Read<glm::mat3>(uniform.GetOffset());
					shader->SetUniform(name, value);
					break;
				}
				case ShaderUniformType::Mat4:
				{
					const glm::mat4& value = m_UniformStorageBuffer.Read<glm::mat4>(uniform.GetOffset());
					shader->SetUniform(name, value);
					break;
				}
				default: break;
				}
			}
		}

		m_Material->BindTextures();
		for (size_t i = 0; i < m_Textures.size(); i++)
		{
			auto& texture = m_Textures[i];
			if (texture)
			{
				texture->Bind((uint32_t)i);
			}
		}
	}
}
