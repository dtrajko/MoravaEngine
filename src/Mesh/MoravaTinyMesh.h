#pragma once

#include "Renderer/Resources/Model.h"


/**
 * This class shares the interface with HazelMesh, but uses tinyobjloader for loading meshes, instead of assimp
 */
class MoravaTinyMesh : public H2M::Model
{
public:
	MoravaTinyMesh(const std::string& filepath, H2M::Ref<MoravaShader> shader, H2M::Ref<H2M::ShaderMaterial> material, bool isAnimated);

public:
	std::vector<H2M::Vertex> vertices{};
	std::vector<uint32_t> indices{};

};
