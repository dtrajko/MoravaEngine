#pragma once

#include "Mesh/Mesh.h"
#include "Texture/MoravaTexture.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <vector>
#include <string>


class ModelLegacy
{
public:
	ModelLegacy();
	ModelLegacy(const std::string& fileName, const std::string& texturesPath = "");
	~ModelLegacy();

	void Update(glm::vec3 scale);
	void Render(uint32_t txSlotDiffuse, uint32_t txSlotNormal, bool useNormalMaps);
	void RenderPBR();

	// Getters
	inline const std::vector <Mesh*> GetMeshList() const { return m_MeshList; };

private:
	void LoadModel(const std::string& fileName, const std::string& texturesPath = "");
	void LoadNode(aiNode* node, const aiScene* scene);
	void LoadMesh(aiMesh* mesh, const aiScene* scene);
	void LoadMaterials(const aiScene* scene);
	void Clear();

private:
	std::vector<Mesh*> m_MeshList;
	std::vector<H2M::RefH2M<MoravaTexture>> m_TextureList;
	std::vector<H2M::RefH2M<MoravaTexture>> m_NormalMapList;
	std::vector<unsigned int> m_MeshToTexture;

	std::string m_TexturesPath;
	glm::vec3 m_Scale;

};
