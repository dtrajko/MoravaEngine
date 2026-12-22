#include "MaterialLibraryLegacy.h"
#include "Core/EnginePaths.h"

#include "H2M/Scene/ComponentsH2M.h"

#include <map>


std::vector<H2M::RefH2M<MaterialData>> MaterialLibraryLegacy::s_MaterialData;
std::map<MaterialUUID, H2M::RefH2M<PBRMaterialLegacy>> MaterialLibraryLegacy::s_EnvMapMaterials;
std::map<SubmeshUUID, MaterialUUID> MaterialLibraryLegacy::s_SubmeshMaterialUUIDs;
TextureInfo MaterialLibraryLegacy::s_TextureInfoDefault;
std::map<std::string, TextureInfo> MaterialLibraryLegacy::s_TextureInfo;
uint32_t MaterialLibraryLegacy::s_MaterialIndex = 0;


void MaterialLibraryLegacy::Init()
{
    // Setup default texture info
    s_TextureInfoDefault = {};
    s_TextureInfoDefault.albedo    = TEXTURES_DIR "/default_material_albedo.png";
    s_TextureInfoDefault.normal    = TEXTURES_DIR "/PBR/non_reflective/normal.png";
    s_TextureInfoDefault.metallic  = TEXTURES_DIR "/PBR/non_reflective/metallic.png";
    s_TextureInfoDefault.roughness = TEXTURES_DIR "/PBR/non_reflective/roughness.png";
    s_TextureInfoDefault.emissive  = TEXTURES_DIR "/PBR/non_reflective/emissive.png";
    s_TextureInfoDefault.ao        = TEXTURES_DIR "/PBR/non_reflective/ao.png";
}

H2M::RefH2M<MaterialData> MaterialLibraryLegacy::AddNewMaterial(std::string name)
{
    if (name == "") {
        name = NewMaterialName();
    }

	return CreateMaterialData(name, H2M::RefH2M<H2M::MeshH2M>());
}

H2M::RefH2M<MaterialData> MaterialLibraryLegacy::AddNewMaterial(H2M::RefH2M<H2M::MaterialH2M> material, H2M::RefH2M<H2M::MeshH2M> submesh)
{
    return CreateMaterialData(material->GetName(), submesh);
}

H2M::RefH2M<MaterialData> MaterialLibraryLegacy::CreateMaterialData(std::string name, H2M::RefH2M<H2M::MeshH2M> submesh)
{
    H2M::RefH2M<MaterialData> materialData = H2M::RefH2M<MaterialData>::Create();

    // If material is "DefaultMaterial", try to assign more meaningful name from submesh info
    if ((
        name == "DefaultMaterial" ||
        name == "Material" ||
        name == ""
        ) && submesh)
    {
        materialData->Name = Util::SpaceToUnderscore(submesh->NodeName) + "__" + Util::SpaceToUnderscore(submesh->MeshName);
    }
    else {
        materialData->Name = name;
    }

    materialData->Submesh = submesh;
    s_MaterialData.push_back(materialData);

    H2M::RefH2M<PBRMaterialLegacy> defaultEnvMapMaterial = MaterialLibraryLegacy::CreateDefaultMaterial(materialData->Name);
    AddEnvMapMaterial(defaultEnvMapMaterial->GetUUID(), defaultEnvMapMaterial);
    materialData->EnvMapMaterialRef = defaultEnvMapMaterial;

    return materialData;
}

void MaterialLibraryLegacy::AddEnvMapMaterial(MaterialUUID UUID, H2M::RefH2M<PBRMaterialLegacy> envMapMaterial)
{
	if (s_EnvMapMaterials.find(envMapMaterial->GetName()) != s_EnvMapMaterials.end())
	{
		Log::GetLogger()->warn("Material name '{0}' already taken!", envMapMaterial->GetName());
		return;
	}

	s_EnvMapMaterials.insert(std::make_pair(UUID, envMapMaterial));
}

void MaterialLibraryLegacy::AddTextureToEnvMapMaterial(MaterialTextureType textureType, const std::string& texturePath, H2M::RefH2M<PBRMaterialLegacy> envMapMaterial)
{
    switch (textureType)
    {
    case MaterialTextureType::Albedo:
        envMapMaterial->GetAlbedoInput().TextureMap = ResourceManager::LoadMaterialMap(texturePath, TextureCook::MapKind::Color);
        envMapMaterial->GetAlbedoInput().UseTexture = true;
        break;
    case MaterialTextureType::Normal:
        envMapMaterial->GetNormalInput().TextureMap = ResourceManager::LoadMaterialMap(texturePath, TextureCook::MapKind::Normal);
        envMapMaterial->GetNormalInput().UseTexture = true;
        break;
    case MaterialTextureType::Metalness:
        envMapMaterial->GetMetalnessInput().TextureMap = ResourceManager::LoadMaterialMap(texturePath, TextureCook::MapKind::Data);
        envMapMaterial->GetMetalnessInput().UseTexture = true;
        break;
    case MaterialTextureType::Roughness:
        envMapMaterial->GetRoughnessInput().TextureMap = ResourceManager::LoadMaterialMap(texturePath, TextureCook::MapKind::Data);
        envMapMaterial->GetRoughnessInput().UseTexture = true;
        break;
    case MaterialTextureType::AO:
        envMapMaterial->GetAOInput().TextureMap = ResourceManager::LoadMaterialMap(texturePath, TextureCook::MapKind::Data);
        envMapMaterial->GetAOInput().UseTexture = true;
        break;
    case MaterialTextureType::Emissive:
        envMapMaterial->GetEmissiveInput().TextureMap = ResourceManager::LoadMaterialMap(texturePath, TextureCook::MapKind::Data);
        envMapMaterial->GetEmissiveInput().UseTexture = true;
        break;
    }
}

void MaterialLibraryLegacy::Cleanup()
{
	s_EnvMapMaterials.clear();
	s_MaterialData.clear();
	s_SubmeshMaterialUUIDs.clear();
}

void MaterialLibraryLegacy::RenameMaterial(H2M::RefH2M<PBRMaterialLegacy> envMapMaterial, std::string newName)
{
    Log::GetLogger()->debug("MaterialLibrary::RenameMaterial from '{0}' to '{1}'", envMapMaterial->GetName(), newName);

    std::string oldName = envMapMaterial->GetName();
    MaterialUUID materialUUID = envMapMaterial->GetUUID();

    // TODO: Make sure that the new material name is not already taken
    for (auto emm_it = s_EnvMapMaterials.begin(); emm_it != s_EnvMapMaterials.end(); emm_it++) {
        if (emm_it->second->GetName() == newName) {
            Log::GetLogger()->error("Material name is already taken [Name: '{0}', UUID: '{1}']!", newName, emm_it->second->GetUUID());
            return;
        }
    }

    // TODO: Rename object attribute
    envMapMaterial->SetName(newName);

    // TODO: Rename in s_EnvMapMaterials
    for (auto emm_it = s_EnvMapMaterials.begin(); emm_it != s_EnvMapMaterials.end();) {
        if (emm_it->second->GetUUID() == materialUUID) {
            emm_it->second->SetName(newName);
            Log::GetLogger()->error("s_EnvMapMaterials: '{0}' => '{1}'", oldName, newName);
            break;
        }
        else {
            ++emm_it;
        }
    }
}

void MaterialLibraryLegacy::AddSubmeshMaterialRelation(SubmeshUUID submeshUUID, MaterialUUID materialUUID)
{
    if (s_SubmeshMaterialUUIDs.find(submeshUUID) == s_SubmeshMaterialUUIDs.end())
    {
        s_SubmeshMaterialUUIDs.insert(std::make_pair(submeshUUID, materialUUID));
    }
    else {
        // Do we really want to overwrite the existing submesh/material relation?
        // s_SubmeshMaterialUUIDs.find(submeshUUID)->second = materialUUID;
    }
}

H2M::RefH2M<PBRMaterialLegacy> MaterialLibraryLegacy::CreateDefaultMaterial(std::string materialName)
{
    H2M::RefH2M<PBRMaterialLegacy> envMapMaterial = H2M::RefH2M<PBRMaterialLegacy>::Create(materialName);

    TextureInfo textureInfo;
    if (s_TextureInfo.find(materialName) != s_TextureInfo.end()) {
        textureInfo = s_TextureInfo.at(materialName);
    }
    else {
        textureInfo = s_TextureInfoDefault;
    }

    // Load Hazel/Renderer/HazelTexture
    if (textureInfo.albedo != "") {
        envMapMaterial->GetAlbedoInput().TextureMap = ResourceManager::LoadTexture2D_H2M(textureInfo.albedo, true);
        envMapMaterial->GetAlbedoInput().UseTexture = true;
    }
    if (textureInfo.normal != "")
    {
        envMapMaterial->GetNormalInput().TextureMap = ResourceManager::LoadTexture2D_H2M(textureInfo.normal, false);
        envMapMaterial->GetNormalInput().UseTexture = true;    
    }
    if (textureInfo.metallic != "")
    {
        envMapMaterial->GetMetalnessInput().TextureMap = ResourceManager::LoadTexture2D_H2M(textureInfo.metallic, false);
        envMapMaterial->GetMetalnessInput().UseTexture = true;
    }
    if (textureInfo.roughness != "")
    {
        envMapMaterial->GetRoughnessInput().TextureMap = ResourceManager::LoadTexture2D_H2M(textureInfo.roughness, false);
        envMapMaterial->GetRoughnessInput().UseTexture = true;
    }
    if (textureInfo.emissive != "")
    {
        envMapMaterial->GetEmissiveInput().TextureMap = ResourceManager::LoadTexture2D_H2M(textureInfo.emissive, false);
        envMapMaterial->GetEmissiveInput().UseTexture = true;
    }
    if (textureInfo.ao != "")
    {
        envMapMaterial->GetAOInput().TextureMap = ResourceManager::LoadTexture2D_H2M(textureInfo.ao, false);
        envMapMaterial->GetAOInput().UseTexture = true;
    }

    return envMapMaterial;
}

void MaterialLibraryLegacy::LoadEnvMapMaterials(H2M::RefH2M<H2M::ModelH2M> mesh, H2M::EntityH2M entity)
{
    //  for (auto material : m_EnvMapMaterials) {
    //      delete material.second;
    //  }
    //  
    //  m_EnvMapMaterials.clear();

    std::vector<H2M::RefH2M<H2M::MeshH2M>>& submeshes = mesh->GetMeshes();

    for (H2M::RefH2M<H2M::MeshH2M> submesh : submeshes)
    {
        std::string materialUUID = GetSubmeshMaterialUUID(mesh, submesh, entity);

        Log::GetLogger()->debug("EditorLayerLegacy::LoadEnvMapMaterials materialUUID = '{0}'", materialUUID);

        if (MaterialLibraryLegacy::s_EnvMapMaterials.find(materialUUID) != MaterialLibraryLegacy::s_EnvMapMaterials.end()) {
            continue;
        }

        H2M::RefH2M<PBRMaterialLegacy> envMapMaterial = MaterialLibraryLegacy::CreateDefaultMaterial(materialUUID);
        MaterialLibraryLegacy::AddEnvMapMaterial(materialUUID, envMapMaterial);
    }

    //  // If no submeshes, add a default material for entity
    //  if (submeshes.empty())
    //  {
    //      PBRMaterialLegacy* envMapMaterial = CreateDefaultMaterial(meshName);
    //      m_EnvMapMaterials.insert(std::make_pair(meshName, envMapMaterial));
    //  }

    for (auto& material : MaterialLibraryLegacy::s_EnvMapMaterials)
    {
        Log::GetLogger()->debug("EditorLayerLegacy::LoadEnvMapMaterials material name: '{0}' UUID: '{1}'", material.second->GetName(), material.first);
    }
}

SubmeshUUID MaterialLibraryLegacy::GetSubmeshUUID(H2M::EntityH2M entity, H2M::RefH2M<H2M::MeshH2M> submesh)
{
    std::string entityHandle = entity ? std::to_string(entity.GetHandle()) : "0000";
    SubmeshUUID submeshUUID = "E_" + entityHandle + "_S_" + submesh->MeshName;
    // Log::GetLogger()->debug("EditorLayerLegacy::GetSubmeshUUID: '{0}'", submeshUUID);
    return submeshUUID;
}

void MaterialLibraryLegacy::SetDefaultMaterialToSubmeshes(H2M::RefH2M<H2M::ModelH2M> mesh, H2M::EntityH2M entity, H2M::RefH2M<PBRMaterialLegacy> defaultMaterial)
{
    if (!defaultMaterial)
    {
        Log::GetLogger()->error("MaterialLibrary::SetDefaultMaterialToSubmeshes: defaultMaterial is undefined!");
        return;
    }

    for (auto submesh : mesh->GetMeshes())
    {
        SubmeshUUID submeshUUID = GetSubmeshUUID(entity, submesh);
        MaterialUUID materialUUID = defaultMaterial->GetUUID();
        MaterialLibraryLegacy::AddSubmeshMaterialRelation(submeshUUID, materialUUID);
    }
}

/****
 * The more intelligent version of SetDefaultMaterialToSubmeshes
 * Instead of just assigning the default material to each submesh, this method tries to detect the correct material and assign to the submesh
 * If it fails to do so, it loads the default material
 */
void MaterialLibraryLegacy::SetMaterialsToSubmeshes(H2M::RefH2M<H2M::ModelH2M> mesh, H2M::EntityH2M entity, H2M::RefH2M<PBRMaterialLegacy> defaultMaterial)
{
    for (H2M::RefH2M<H2M::MeshH2M> submesh : mesh->GetMeshes())
    {
        bool correctMaterialFound = false;
        // Let's try to detect a correct material from the list of loaded materials in MaterialLibrary
        for (auto materialData : s_MaterialData)
        {
            if (materialData->Submesh && materialData->EnvMapMaterialRef)
            {
                if (submesh->MeshName == materialData->Submesh->MeshName)
                {
                    SubmeshUUID submeshUUID = GetSubmeshUUID(entity, submesh);
                    MaterialUUID materialUUID = materialData->EnvMapMaterialRef->GetUUID();
                    MaterialLibraryLegacy::AddSubmeshMaterialRelation(submeshUUID, materialUUID);
                    correctMaterialFound = true;
                    break;
                }
            }
        }

        // If we fail to find a correct material for the submesh, fallback to default material
        if (!correctMaterialFound) {
            SetDefaultMaterialToSubmeshes(mesh, entity, defaultMaterial);
        }
    }
}

std::string MaterialLibraryLegacy::NewMaterialName()
{
    std::string materialName = "MAT_" + std::to_string(s_MaterialIndex);
    s_MaterialIndex++;

    return materialName;
}

void MaterialLibraryLegacy::AddMaterialFromComponent(H2M::EntityH2M entity)
{
    // If entity contains MaterialComponent, load generic material for the entire entity (all submeshes)
    if (entity.HasComponent<H2M::MaterialComponentH2M>())
    {
        if (entity.GetComponent<H2M::MaterialComponentH2M>().Material)
        {
            H2M::RefH2M<MaterialData> newMaterialData = AddNewMaterial("");
            auto material = entity.GetComponent<H2M::MaterialComponentH2M>().Material;
            material->SetName(newMaterialData->Name);
        }
    }
}

MaterialUUID MaterialLibraryLegacy::GetSubmeshMaterialUUID(H2M::RefH2M<H2M::ModelH2M> mesh, H2M::RefH2M<H2M::MeshH2M> submesh, H2M::EntityH2M entity)
{
    MaterialUUID materialUUID = "";

    PBRMaterialLegacy* envMapMaterial = nullptr;
    bool hasMaterialComponent = entity && entity.HasComponent<H2M::MaterialComponentH2M>();
    if (hasMaterialComponent) {
        H2M::MaterialComponentH2M materialComponent = entity.GetComponent<H2M::MaterialComponentH2M>();
        H2M::RefH2M<PBRMaterialLegacy> envMapMaterial = materialComponent.Material;
    }

    std::string submeshUUID = GetSubmeshUUID(entity, submesh);

    if (s_SubmeshMaterialUUIDs.find(submeshUUID) != s_SubmeshMaterialUUIDs.end()) {
        materialUUID = s_SubmeshMaterialUUIDs.at(submeshUUID);
    }
    else if (hasMaterialComponent && envMapMaterial) {
        materialUUID = envMapMaterial->GetUUID();
    }
    else {
        std::string meshName = Util::StripExtensionFromFileName(Util::GetFileNameFromFullPath(mesh->GetFilePath()));
        materialUUID = PBRMaterialLegacy::NewMaterialUUID();
    }

    return materialUUID;
}
