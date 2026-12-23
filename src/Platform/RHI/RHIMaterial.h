#pragma once

#include "Renderer/Resources/ShaderMaterial.h"

#include <map>


/**
 * A material's values, by the names its shader gives them ("u_MaterialUniforms.Roughness"): the memory of the shader's draw
 * constants blocks, which the renderer copies into its material buffer (docs/rendering/RHI_Plan.html, W1.3). It binds nothing:
 * the binding sets are the renderer's (MaterialLibrary).
 */
class RHIMaterial : public ShaderMaterial
{
public:
	RHIMaterial(const Ref<Shader>& shader, const std::string& name = "");
	~RHIMaterial() override;

	void Invalidate() override {}

	void Set(const std::string& name, float value) override { SetValue(name, value); }
	void Set(const std::string& name, int value) override { SetValue(name, value); }
	void Set(const std::string& name, uint32_t value) override { SetValue(name, value); }
	void Set(const std::string& name, bool value) override { SetValue(name, (int)value); } // (a shader's bool is 4 bytes)
	void Set(const std::string& name, const glm::ivec2& value) override { SetValue(name, value); }
	void Set(const std::string& name, const glm::ivec3& value) override { SetValue(name, value); }
	void Set(const std::string& name, const glm::ivec4& value) override { SetValue(name, value); }
	void Set(const std::string& name, const glm::vec2& value) override { SetValue(name, value); }
	void Set(const std::string& name, const glm::vec3& value) override { SetValue(name, value); }
	void Set(const std::string& name, const glm::vec4& value) override { SetValue(name, value); }
	void Set(const std::string& name, const glm::mat3& value) override { SetValue(name, value); }
	void Set(const std::string& name, const glm::mat4& value) override { SetValue(name, value); }

	// Kept by name, for GetTexture2D and GetTextureCube
	void Set(const std::string& name, const Ref<Texture2D>& texture) override { m_TexturesByName[name] = texture; }
	void Set(const std::string& name, const Ref<Texture2D>& texture, uint32_t arrayIndex) override { m_TexturesByName[name + "[" + std::to_string(arrayIndex) + "]"] = texture; }
	void Set(const std::string& name, const Ref<TextureCube>& texture) override { m_CubesByName[name] = texture; }
	void Set(const std::string& name, const Ref<Image2D>& image) override { (void)name; (void)image; }

	float GetFloat(const std::string& name) override { return Value<float>(name); }
	int32_t GetInt(const std::string& name) override { return Value<int32_t>(name); }
	uint32_t GetUInt(const std::string& name) override { return Value<uint32_t>(name); }
	bool GetBool(const std::string& name) override { return Value<int32_t>(name) != 0; }
	glm::vec2 GetVector2(const std::string& name) override { return Value<glm::vec2>(name); }
	glm::vec3 GetVector3(const std::string& name) override { return Value<glm::vec3>(name); }
	glm::vec4 GetVector4(const std::string& name) override { return Value<glm::vec4>(name); }
	glm::mat3 GetMatrix3(const std::string& name) override { return Value<glm::mat3>(name); }
	glm::mat4 GetMatrix4(const std::string& name) override { return Value<glm::mat4>(name); }

	Ref<Texture2D> GetTexture2D(const std::string& name) override { return TryGetTexture2D(name); }
	Ref<TextureCube> GetTextureCube(const std::string& name) override { return TryGetTextureCube(name); }
	Ref<Texture2D> TryGetTexture2D(const std::string& name) override;
	Ref<TextureCube> TryGetTextureCube(const std::string& name) override;

	uint32_t GetFlags() const override { return m_Flags; }
	bool GetFlag(MaterialFlag flag) const override { return ((uint32_t)flag & m_Flags) != 0; }
	void SetFlag(MaterialFlag flag, bool value = true) override { m_Flags = value ? m_Flags | (uint32_t)flag : m_Flags & ~(uint32_t)flag; }

	Ref<Shader> GetShader() override { return m_Shader; }
	const std::string& GetName() const override { return m_Name; }

	uint8_t* FindValue(const std::string& name) override;

private:
	const ShaderUniform* FindUniform(const std::string& name) const; // (null: logged)

	template<typename T>
	void SetValue(const std::string& name, const T& value)
	{
		if (const ShaderUniform* uniform = FindUniform(name))
		{
			WriteValue(*uniform, &value, sizeof(T));
		}
	}
	void WriteValue(const ShaderUniform& uniform, const void* value, uint32_t size);

	uint32_t m_Flags = (uint32_t)MaterialFlag::DepthTest | (uint32_t)MaterialFlag::Blend;
	std::map<std::string, Ref<Texture2D>> m_TexturesByName;
	std::map<std::string, Ref<TextureCube>> m_CubesByName;
};
