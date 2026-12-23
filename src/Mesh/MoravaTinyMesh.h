#pragma once

#include "Renderer/Resources/Model.h"


/**
 * This class shares the interface with HazelMesh, but uses tinyobjloader for loading meshes, instead of assimp
 */
class MoravaTinyMesh : public Model
{
public:
	MoravaTinyMesh(const std::string& filepath, Ref<MoravaShader> shader, Ref<ShaderMaterial> material, bool isAnimated);

public:
	std::vector<Vertex> vertices{};
	std::vector<uint32_t> indices{};

};
