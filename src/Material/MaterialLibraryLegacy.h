#define _CRT_SECURE_NO_WARNINGS

#pragma once

/**
 * Contains all relevant info about all materials loaded through Assimp or some other asset loader
 * Manages relations between materials and submeshes
 */

#include "Core/Ref.h"
#include "Renderer/Resources/ShaderMaterial.h"

#include "EnvMap/PBRMaterialLegacy.h"
#include "EnvMap/EditorLayerLegacy.h"
#include "Renderer/Resources/Model.h"

#include <vector>
#include <string>


enum class MaterialTextureType {
	Albedo,
	Normal,
	Metalness,
	Roughness,
	AO,
	Emissive,
};

struct MaterialData : public H2M::RefCounted
{
	MaterialUUID UUID;
	std::string Name;
	H2M::Ref<H2M::ShaderMaterial> Material;
	H2M::Ref<PBRMaterialLegacy> EnvMapMaterialRef;
	H2M::Ref<H2M::MeshPart> Submesh;

};

class MaterialLibraryLegacy {

public:

	static void Init();
	static H2M::Ref<MaterialData> AddNewMaterial(std::string name = "");
	static H2M::Ref<MaterialData> AddNewMaterial(H2M::Ref<H2M::ShaderMaterial> material, H2M::Ref<H2M::MeshPart> submesh);
	static void RenameMaterial(H2M::Ref<PBRMaterialLegacy> envMapMaterial, std::string newName);
	static void LoadEnvMapMaterials(H2M::Ref<H2M::Model> mesh, H2M::EntityLegacy entity);
	static H2M::Ref<PBRMaterialLegacy> CreateDefaultMaterial(std::string materialName);
	static void AddEnvMapMaterial(MaterialUUID UUID, H2M::Ref<PBRMaterialLegacy> envMapMaterial);
	static std::string NewMaterialName();
	static SubmeshUUID GetSubmeshUUID(H2M::EntityLegacy entity, H2M::Ref<H2M::MeshPart> submesh);
	static void SetDefaultMaterialToSubmeshes(H2M::Ref<H2M::Model> mesh, H2M::EntityLegacy entity, H2M::Ref<PBRMaterialLegacy> defaultMaterial);
	static void SetMaterialsToSubmeshes(H2M::Ref<H2M::Model> mesh, H2M::EntityLegacy entity, H2M::Ref<PBRMaterialLegacy> defaultMaterial);
	static void AddMaterialFromComponent(H2M::EntityLegacy entity);
	static void AddTextureToEnvMapMaterial(MaterialTextureType textureType, const std::string& texturePath, H2M::Ref<PBRMaterialLegacy> envMapMaterial);
	static MaterialUUID GetSubmeshMaterialUUID(H2M::Ref<H2M::Model> mesh, H2M::Ref<H2M::MeshPart> submesh, H2M::EntityLegacy entity);
	static void Cleanup();

private:
	static H2M::Ref<MaterialData> CreateMaterialData(std::string name, H2M::Ref<H2M::MeshPart> submesh);
	static void AddSubmeshMaterialRelation(SubmeshUUID submeshUUID, MaterialUUID materialUUID);

public:
	static std::vector<H2M::Ref<MaterialData>> s_MaterialData;
	static std::map<MaterialUUID, H2M::Ref<PBRMaterialLegacy>> s_EnvMapMaterials;
	static std::map<SubmeshUUID, MaterialUUID> s_SubmeshMaterialUUIDs;
	static TextureInfo s_TextureInfoDefault;
	static std::map<std::string, TextureInfo> s_TextureInfo;
	static uint32_t s_MaterialIndex;

};
