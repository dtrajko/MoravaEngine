/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Core/Base.h"
#include "Core/Ref.h"
#include "Renderer/Resources/Texture.h"
#include "Renderer/Resources/Shader.h"

#include "Core/Log.h"

#include <unordered_set>


namespace H2M {

	enum class MaterialFlag
	{
		None       = BIT(0),
		DepthTest  = BIT(1),
		Blend      = BIT(2),
		TwoSided   = BIT(3),
	};

	class MaterialInstance;

	class ShaderMaterial : public RefCounted
	{
		friend class MaterialInstance; // Removed in more recent commits in Vulkan branch?

	public:
		ShaderMaterial();
		ShaderMaterial(const Ref<Shader>& shader, const std::string& name = "");
		static Ref<ShaderMaterial> Create(const Ref<Shader>& shader, const std::string& name = "");
		virtual ~ShaderMaterial();

		virtual void Invalidate() = 0;

		virtual void Set(const std::string& name, float value) = 0;
		virtual void Set(const std::string& name, int value) = 0;
		virtual void Set(const std::string& name, uint32_t value) = 0;
		virtual void Set(const std::string& name, bool value) = 0;
		virtual void Set(const std::string& name, const glm::ivec2& value) = 0;
		virtual void Set(const std::string& name, const glm::ivec3& value) = 0;
		virtual void Set(const std::string& name, const glm::ivec4& value) = 0;
		virtual void Set(const std::string& name, const glm::vec2& value) = 0;
		virtual void Set(const std::string& name, const glm::vec3& value) = 0;
		virtual void Set(const std::string& name, const glm::vec4& value) = 0;
		virtual void Set(const std::string& name, const glm::mat3& value) = 0;
		virtual void Set(const std::string& name, const glm::mat4& value) = 0;

		virtual void Set(const std::string& name, const Ref<Texture2D>& texture) = 0;
		virtual void Set(const std::string& name, const Ref<Texture2D>& texture, uint32_t arrayIndex) = 0;
		virtual void Set(const std::string& name, const Ref<TextureCube>& texture) = 0;
		virtual void Set(const std::string& name, const Ref<Image2D>& image) = 0;

		virtual float GetFloat(const std::string& name) = 0;
		virtual int32_t GetInt(const std::string& name) = 0;
		virtual uint32_t GetUInt(const std::string& name) = 0;
		virtual bool GetBool(const std::string& name) = 0;
		virtual glm::vec2 GetVector2(const std::string& name) = 0;
		virtual glm::vec3 GetVector3(const std::string& name) = 0;
		virtual glm::vec4 GetVector4(const std::string& name) = 0;
		virtual glm::mat3 GetMatrix3(const std::string& name) = 0;
		virtual glm::mat4 GetMatrix4(const std::string& name) = 0;

		virtual Ref<Texture2D> GetTexture2D(const std::string& name) = 0;
		virtual Ref<TextureCube> GetTextureCube(const std::string& name) = 0;

		virtual Ref<Texture2D> TryGetTexture2D(const std::string& name) = 0;
		virtual Ref<TextureCube> TryGetTextureCube(const std::string& name) = 0;

#if 0
		template<typename T>
		T& Get(const std::string& name)
		{
			auto decl = FindUniformDeclaration(name);
			MORAVA_CORE_ASSERT(decl, "Could not find uniform with name 'x'");
			auto& buffer = GetUniformBufferTarget(decl);
			return buffer.Read<T>(decl->GetOffset());
		}

		template<typename T>
		Ref<T> GetResource(const std::string& name)
		{
			auto decl = FindResourceDeclaration(name);
			uint32_t slot = decl->GetRegister();
			MORAVA_CORE_ASSERT(slot < m_Textures.size(), "Texture slot is invalid!");
			return m_Textures[slot];
		}
#endif

		virtual uint32_t GetFlags() const = 0;
		virtual bool GetFlag(MaterialFlag flag) const = 0;
		virtual void SetFlag(MaterialFlag flag, bool value = true) = 0;

		virtual Ref<Shader> GetShader() = 0;
		virtual const std::string& GetName() const = 0;

		virtual ByteBuffer GetUniformStorageBuffer() { return m_UniformStorageBuffer; }; // virtual: VulkanMaterial keeps its own storage buffer

		// A value of the material's uniform storage by its name ("u_MaterialUniforms.Roughness"), by reference: null when the
		// shader has none of that name (Vulkan: the push constant block's members; the other APIs: none)
		virtual uint8_t* FindValue(const std::string& name) { (void)name; return nullptr; }
		template<typename T>
		T& Value(const std::string& name)
		{
			if (uint8_t* value = FindValue(name))
			{
				return *reinterpret_cast<T*>(value);
			}
			static T s_Default{}; // (none of that name: logged by FindValue, a value that goes nowhere)
			s_Default = T{};
			return s_Default;
		}

		// TODO: obsolete?
		void Bind(); // Removed in more recent commits in Vulkan branch

	private:
		void AllocateStorage(); // Removed in more recent commits in Vulkan branch?
		void BindTextures(); // Removed in more recent commits in Vulkan branch?

		void OnShaderReloaded();

		ShaderUniformDeclaration* FindUniformDeclaration(const std::string& name);
		ShaderResourceDeclaration* FindResourceDeclaration(const std::string& name);
		ByteBuffer& GetUniformBufferTarget(ShaderUniformDeclaration* uniformDeclaration);

	protected:
		Ref<Shader> m_Shader;
		std::string m_Name;
		ByteBuffer m_UniformStorageBuffer; // should it be located in ShaderMaterial or VulkanMaterial?
		std::vector<Ref<Texture>> m_Textures;
		std::vector<Ref<Image>> m_Images;

	private:
		// std::unordered_set<ShaderMaterial*> m_MaterialInstances;
		std::unordered_set<MaterialInstance*> m_MaterialInstances;

		ByteBuffer m_VSUniformStorageBuffer;
		ByteBuffer m_PSUniformStorageBuffer;

		uint32_t m_MaterialFlags = 0;
	};

	class MaterialInstance : public RefCounted
	{
		friend class ShaderMaterial;

	public:
		MaterialInstance(const Ref<ShaderMaterial>& material, const std::string& name = "");
		virtual ~MaterialInstance();

		template <typename T>
		void Set(const std::string& name, const T& value)
		{
			m_OverriddenValues.insert(name);
		}

		void Set(const std::string& name, Texture* texture, uint32_t slot)
		{
			if (m_Textures.size() <= slot)
				m_Textures.resize((size_t)slot + 1);
			m_Textures[slot] = texture;
		}

		void Set(const std::string& name, Texture2D* texture)
		{
			Set(name, (Texture*)texture);
		}

		void Set(const std::string& name, TextureCube* texture)
		{
			Set(name, (Texture*)texture);
		}

		void Bind(); // Removed in more recent commits in Vulkan branch
		void AllocateStorage(); // Removed in more recent commits in Vulkan branch?

		uint32_t GetFlags() const { return m_Material->GetFlags(); }
		bool GetFlag(MaterialFlag flag) const { return (uint32_t)flag & m_Material->GetFlags(); }
		void SetFlag(MaterialFlag flag, bool value = true);

		Ref<Shader> GetShader() { return m_Material->GetShader(); }

		static MaterialInstance* Create(ShaderMaterial* material);

#if 0
		template<typename T>
		T& Get(const std::string& name)
		{
			auto decl = FindUniformDeclaration(name);
			MORAVA_CORE_ASSERT(decl, "Could not find uniform with name 'x'");
			auto& buffer = GetUniformBufferTarget(decl);
			return buffer.Read<T>(decl->GetOffset());
		}

		template<typename T>
		Ref<T> GetResource(const std::string& name)
		{
			auto decl = FindResourceDeclaration(name);
			uint32_t slot = decl->GetRegister();
			MORAVA_CORE_ASSERT(slot < m_Textures.size(), "Texture slot is invalid!");
			return m_Textures[slot];
		}
#endif

	public:
		static Ref<MaterialInstance> Create(const Ref<ShaderMaterial>& material);

	private:
		void OnShaderReloaded();
		ByteBuffer& GetUniformBufferTarget(ShaderUniformDeclaration* uniformDeclaration);
		void OnMaterialValueUpdated(ShaderUniformDeclaration* decl);

	private:
		std::string m_Name;
		Ref<ShaderMaterial> m_Material;

		std::vector<Ref<Texture>> m_Textures;

		// Buffer m_UniformStorageBuffer; // The property should be in parent ShaderMaterial
		std::vector<Ref<Image>> m_Images;

		ByteBuffer m_VSUniformStorageBuffer;
		ByteBuffer m_PSUniformStorageBuffer;

		ByteBuffer m_UniformStorageBuffer; // could be obsolete in later versions of the vulkan branch

		// TODO: This is temporary; come up with a proper system to track overrides
		std::unordered_set<std::string> m_OverriddenValues;

	};

}
