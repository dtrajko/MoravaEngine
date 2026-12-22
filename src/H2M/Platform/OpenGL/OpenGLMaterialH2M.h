/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Renderer/ShaderMaterial.h"

#include <map>


namespace H2M
{

	class OpenGLMaterialH2M : public ShaderMaterial
	{
	public:
		OpenGLMaterialH2M(const Ref<Shader>& shader, const std::string& name = "");
		virtual ~OpenGLMaterialH2M();

		virtual void Invalidate() override;

		virtual void Set(const std::string& name, float value) override;
		virtual void Set(const std::string& name, int value) override;
		virtual void Set(const std::string& name, uint32_t value) override;
		virtual void Set(const std::string& name, bool value) override;
		virtual void Set(const std::string& name, const glm::ivec2& value) override;
		virtual void Set(const std::string& name, const glm::ivec3& value) override;
		virtual void Set(const std::string& name, const glm::ivec4& value) override;
		virtual void Set(const std::string& name, const glm::vec2& value) override;
		virtual void Set(const std::string& name, const glm::vec3& value) override;
		virtual void Set(const std::string& name, const glm::vec4& value) override;
		virtual void Set(const std::string& name, const glm::mat3& value) override;
		virtual void Set(const std::string& name, const glm::mat4& value) override;

		virtual void Set(const std::string& name, const Ref<Texture2D>& texture) override;
		virtual void Set(const std::string& name, const Ref<Texture2D>& texture, uint32_t arrayIndex) override;
		virtual void Set(const std::string& name, const Ref<TextureCube>& texture) override;
		virtual void Set(const std::string& name, const Ref<Image2D>& image) override;

		virtual float GetFloat(const std::string& name) override;
		virtual int32_t GetInt(const std::string& name) override;
		virtual uint32_t GetUInt(const std::string& name) override;
		virtual bool GetBool(const std::string& name) override;
		virtual glm::vec2 GetVector2(const std::string& name) override;
		virtual glm::vec3 GetVector3(const std::string& name) override;
		virtual glm::vec4 GetVector4(const std::string& name) override;
		virtual glm::mat3 GetMatrix3(const std::string& name) override;
		virtual glm::mat4 GetMatrix4(const std::string& name) override;

		virtual Ref<Texture2D> GetTexture2D(const std::string& name) override;
		virtual Ref<TextureCube> GetTextureCube(const std::string& name) override;

		virtual Ref<Texture2D> TryGetTexture2D(const std::string& name) override;
		virtual Ref<TextureCube> TryGetTextureCube(const std::string& name) override;

		template <typename T>
		void Set(const std::string& name, const T& value)
		{
			auto decl = FindUniformDeclaration(name);
			if (!decl)
			{
				// A shader without reflected uniform buffers (plain OpenGL GLSL) gives the material no uniform storage,
				// so there is nothing to write into; such values are set directly on the shader instead.
				if (m_UniformStorageBuffer.Size > 0)
				{
					Log::GetLogger()->error("Could not find uniform with name '{0}'!", name);
				}
				return;
			}

			auto& buffer = m_UniformStorageBuffer;
			buffer.Write((byte*)&value, decl->GetSize(), decl->GetOffset());
		}

		void Set(const std::string& name, const Ref<Texture>& texture)
		{
			auto decl = FindResourceDeclaration(name);
			if (!decl)
			{
				// HZ_CORE_WARN("Cannot find material property: ", name);
				Log::GetLogger()->error("Cannot find material property: ", name);
				return;
			}
			uint32_t slot = decl->GetRegister();
			if (m_Textures.size() <= slot)
				m_Textures.resize((size_t)slot + 1);
			m_Textures[slot] = texture;
		}

		template<typename T>
		T& Get(const std::string& name)
		{
			auto decl = FindUniformDeclaration(name);
			if (!decl)
			{
				// MORAVA_CORE_ASSERT(decl, "Could not find uniform with name 'x'");
				if (m_UniformStorageBuffer.Size > 0)
				{
					Log::GetLogger()->error("Could not find uniform with name '{0}'!", name);
				}
				static T s_Default{};
				s_Default = T{};
				return s_Default;
			}
			auto& buffer = m_UniformStorageBuffer;
			return buffer.Read<T>(decl->GetOffset());
		}

		template<typename T>
		Ref<T> GetResource(const std::string& name)
		{
			auto decl = FindResourceDeclaration(name);
			if (!decl)
			{
				// MORAVA_CORE_ASSERT(decl, "Could not find uniform with name 'x'");
				Log::GetLogger()->error("Could not find uniform with name '{0}'!", name);
				return Ref<T>();
			}
			uint32_t slot = decl->GetRegister();
			if (slot >= m_Textures.size())
			{
				// MORAVA_CORE_ASSERT(slot < m_Textures.size(), "Texture slot is invalid!");
				Log::GetLogger()->error("Texture slot '{0}' is invalid!", slot);
				return Ref<T>();
			}
			return Ref<T>(m_Textures[slot]);
		}

		template<typename T>
		Ref<T> TryGetResource(const std::string& name)
		{
			auto decl = FindResourceDeclaration(name);
			if (!decl) {
				return Ref<T>();
			}

			uint32_t slot = decl->GetRegister();
			if (slot >= m_Textures.size()) {
				return Ref<T>();
			}

			return Ref<T>(m_Textures[slot]);
		}

		virtual uint32_t GetFlags() const override { return m_MaterialFlags; }
		virtual bool GetFlag(MaterialFlag flag) const override { return (uint32_t)flag & m_MaterialFlags; }
		virtual void SetFlag(MaterialFlag flag, bool value = true) override
		{
			if (value)
			{
				m_MaterialFlags |= (uint32_t)flag;
			}
			else
			{
				m_MaterialFlags &= ~(uint32_t)flag;
			}
		}

		virtual Ref<Shader> GetShader() override { return m_Shader; }
		virtual const std::string& GetName() const override { return m_Name; }

		ByteBuffer GetUniformStorageBuffer() { return m_UniformStorageBuffer; }

		void UpdateForRendering();

	private:
		void AllocateStorage();
		void OnShaderReloaded();

		const ShaderUniform* FindUniformDeclaration(const std::string& name);
		const ShaderResourceDeclaration* FindResourceDeclaration(const std::string& name);

	private:
		Ref<Shader> m_Shader;
		std::string m_Name;

		uint32_t m_MaterialFlags = 0;

		ByteBuffer m_UniformStorageBuffer;
		std::vector<Ref<Texture>> m_Textures;
		std::map<uint32_t, Ref<Image2D>> m_Images;
		std::map<uint32_t, Ref<Texture2D>> m_Texture2Ds;

	};

}
