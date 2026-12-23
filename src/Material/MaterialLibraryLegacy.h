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

struct MaterialData : public RefCounted
{
	MaterialUUID UUID;
	std::string Name;
	Ref<ShaderMaterial> Material;
	Ref<PBRMaterialLegacy> EnvMapMaterialRef;
	Ref<MeshPart> Submesh;

};

class MaterialLibraryLegacy {

public:

	static void Init();
	static Ref<MaterialData> AddNewMaterial(std::string name = "");
	static Ref<MaterialData> AddNewMaterial(Ref<ShaderMaterial> material, Ref<MeshPart> submesh);
	static void RenameMaterial(Ref<PBRMaterialLegacy> envMapMaterial, std::string newName);
	static void LoadEnvMapMaterials(Ref<Model> mesh, EntityLegacy entity);
	static Ref<PBRMaterialLegacy> CreateDefaultMaterial(std::string materialName);
	static void AddEnvMapMaterial(MaterialUUID UUID, Ref<PBRMaterialLegacy> envMapMaterial);
	static std::string NewMaterialName();
	static SubmeshUUID GetSubmeshUUID(EntityLegacy entity, Ref<MeshPart> submesh);
	static void SetDefaultMaterialToSubmeshes(Ref<Model> mesh, EntityLegacy entity, Ref<PBRMaterialLegacy> defaultMaterial);
	static void SetMaterialsToSubmeshes(Ref<Model> mesh, EntityLegacy entity, Ref<PBRMaterialLegacy> defaultMaterial);
	static void AddMaterialFromComponent(EntityLegacy entity);
	static void AddTextureToEnvMapMaterial(MaterialTextureType textureType, const std::string& texturePath, Ref<PBRMaterialLegacy> envMapMaterial);
	static MaterialUUID GetSubmeshMaterialUUID(Ref<Model> mesh, Ref<MeshPart> submesh, EntityLegacy entity);
	static void Cleanup();

private:
	static Ref<MaterialData> CreateMaterialData(std::string name, Ref<MeshPart> submesh);
	static void AddSubmeshMaterialRelation(SubmeshUUID submeshUUID, MaterialUUID materialUUID);

public:
	static std::vector<Ref<MaterialData>> s_MaterialData;
	static std::map<MaterialUUID, Ref<PBRMaterialLegacy>> s_EnvMapMaterials;
	static std::map<SubmeshUUID, MaterialUUID> s_SubmeshMaterialUUIDs;
	static TextureInfo s_TextureInfoDefault;
	static std::map<std::string, TextureInfo> s_TextureInfo;
	static uint32_t s_MaterialIndex;

};
