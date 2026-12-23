#include "RHIMaterial.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>


RHIMaterial::RHIMaterial(const Ref<Shader>& shader, const std::string& name)
	: ShaderMaterial(shader, name)
{
	uint32_t size = 0;
	for (const auto& [blockName, block] : m_Shader->GetShaderBuffers())
	{
		size += block.Size;
	}
	m_UniformStorageBuffer.Allocate(size);
	m_UniformStorageBuffer.ZeroInitialize();
}

RHIMaterial::~RHIMaterial()
{
	m_UniformStorageBuffer.Release();
}

const ShaderUniform* RHIMaterial::FindUniform(const std::string& name) const
{
	for (const auto& [blockName, block] : m_Shader->GetShaderBuffers())
	{
		auto found = block.Uniforms.find(name);
		if (found != block.Uniforms.end())
		{
			return &found->second;
		}
	}
	Log::GetLogger()->error("Could not find uniform with name '{0}'!", name);
	return nullptr;
}

uint8_t* RHIMaterial::FindValue(const std::string& name)
{
	const ShaderUniform* uniform = FindUniform(name);
	return uniform && m_UniformStorageBuffer.Data ? (uint8_t*)m_UniformStorageBuffer.Data + uniform->GetOffset() : nullptr;
}

void RHIMaterial::WriteValue(const ShaderUniform& uniform, const void* value, uint32_t size)
{
	if (m_UniformStorageBuffer.Data && uniform.GetOffset() + uniform.GetSize() <= m_UniformStorageBuffer.Size)
	{
		std::memcpy((uint8_t*)m_UniformStorageBuffer.Data + uniform.GetOffset(), value, std::min(size, uniform.GetSize()));
	}
}

Ref<Texture2D> RHIMaterial::TryGetTexture2D(const std::string& name)
{
	auto found = m_TexturesByName.find(name);
	return found != m_TexturesByName.end() ? found->second : Ref<Texture2D>();
}

Ref<TextureCube> RHIMaterial::TryGetTextureCube(const std::string& name)
{
	auto found = m_CubesByName.find(name);
	return found != m_CubesByName.end() ? found->second : Ref<TextureCube>();
}
