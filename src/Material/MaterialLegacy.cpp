#include "Material/MaterialLegacy.h"
#include "Core/EnginePaths.h"

#include "Texture/TextureLoader.h"

#include <GL/glew.h>


MaterialLegacy::MaterialLegacy() : H2M::ShaderMaterial(H2M::Ref<H2M::Shader>())
{
	m_SpecularIntensity = 0.0f;
	m_Shininess = 0.0f;

	m_Maps = std::map<int, MapType>();

	m_Ambient  = glm::vec3(0.0f);
	m_Diffuse  = glm::vec3(0.0f);
	m_Specular = glm::vec3(0.0f);

	m_AlbedoColor = glm::vec3(0.0f);

	m_AlbedoMap           = -1;
	m_MetalnessMap        = -1;
	m_RoughnessMap        = -1;
	m_NormalMap           = -1;
	m_HeightMap           = -1;
	m_AmbientOcclusionMap = -1;
	m_EmissionMap         = -1;

	m_TexturePlaceholder = TextureLoader::Get()->GetTexture(TEXTURES_DIR "/plain.png", false, false);

	m_MaterialFlags |= (uint32_t)MaterialFlagLegacy::DepthTest;
	m_MaterialFlags |= (uint32_t)MaterialFlagLegacy::Blend;
}

MaterialLegacy::MaterialLegacy(TextureInfo textureInfo, float specularIntensity, float shininess) : MaterialLegacy(specularIntensity, shininess)
{
	m_TextureAlbedo    = TextureLoader::Get()->GetTexture(textureInfo.albedo.c_str(), false, false);
	m_TextureNormal    = TextureLoader::Get()->GetTexture(textureInfo.normal.c_str(), false, false);
	m_TextureMetallic  = TextureLoader::Get()->GetTexture(textureInfo.metallic.c_str(), false, false);
	m_TextureRoughness = TextureLoader::Get()->GetTexture(textureInfo.roughness.c_str(), false, false);
	m_TextureEmissive  = TextureLoader::Get()->GetTexture(textureInfo.emissive.c_str(), false, false);
	m_TextureAO        = TextureLoader::Get()->GetTexture(textureInfo.ao.c_str(), false, false);
}

MaterialLegacy::MaterialLegacy(float specularIntensity, float shininess) : MaterialLegacy()
{
	m_SpecularIntensity = specularIntensity;
	m_Shininess = shininess;
}

MaterialLegacy::MaterialLegacy(glm::vec3 ambient, glm::vec3 diffuse, glm::vec3 specular, float shininess) : MaterialLegacy()
{
	m_Ambient = ambient;
	m_Diffuse = diffuse;
	m_Specular = specular;
	m_Shininess = shininess;
}

MaterialLegacy::MaterialLegacy(int txSlotAlbedo, int txSlotSpecular, int txSlotNormalMap, float shininess) : MaterialLegacy()
{
	m_AlbedoMap = txSlotAlbedo;
	m_SpecularMap = txSlotSpecular;
	m_NormalMap = txSlotNormalMap;
	m_Shininess = shininess;
}

MaterialLegacy::MaterialLegacy(H2M::Ref<H2M::Shader> shader) : MaterialLegacy()
{
	m_Shader = shader;

	m_MaterialFlags |= (uint32_t)MaterialFlagLegacy::DepthTest;
	m_MaterialFlags |= (uint32_t)MaterialFlagLegacy::Blend;
}

void MaterialLegacy::SetFlag(MaterialFlagLegacy flag, bool value)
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

void MaterialLegacy::BindTextures(unsigned int slot)
{
	glActiveTexture(GL_TEXTURE0 + slot + 0);
	if (m_TextureAlbedo) {
		glBindTexture(GL_TEXTURE_2D, m_TextureAlbedo->GetID());
	}
	else {
		glBindTexture(GL_TEXTURE_2D, m_TexturePlaceholder->GetID());
	}

	glActiveTexture(GL_TEXTURE0 + slot + 1);
	if (m_TextureNormal) {
		glBindTexture(GL_TEXTURE_2D, m_TextureNormal->GetID());
	}
	else {
		glBindTexture(GL_TEXTURE_2D, m_TexturePlaceholder->GetID());
	}

	glActiveTexture(GL_TEXTURE0 + slot + 2);
	if (m_TextureMetallic) {
		glBindTexture(GL_TEXTURE_2D, m_TextureMetallic->GetID());
	}
	else {
		glBindTexture(GL_TEXTURE_2D, m_TexturePlaceholder->GetID());
	}

	glActiveTexture(GL_TEXTURE0 + slot + 3);
	if (m_TextureRoughness) {
		glBindTexture(GL_TEXTURE_2D, m_TextureRoughness->GetID());
	}
	else {
		glBindTexture(GL_TEXTURE_2D, m_TexturePlaceholder->GetID());
	}

	glActiveTexture(GL_TEXTURE0 + slot + 4);
	if (m_TextureAO) {
		glBindTexture(GL_TEXTURE_2D, m_TextureAO->GetID());
	}
	else {
		glBindTexture(GL_TEXTURE_2D, m_TexturePlaceholder->GetID());
	}
}

void MaterialLegacy::UseMaterial(int specularIntensityLocation, int shininessLocation)
{
	glUniform1f(specularIntensityLocation, m_SpecularIntensity);
	glUniform1f(shininessLocation, m_Shininess);
}

void MaterialLegacy::AddMap(MapType mapType, int textureSlot)
{
	m_Maps.insert(std::make_pair(textureSlot, mapType));
}

MaterialLegacy::~MaterialLegacy()
{
	m_Maps.clear();
}
