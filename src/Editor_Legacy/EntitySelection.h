#pragma once

#include "H2M/Renderer/Model.h"
#include "H2M/Scene/EntityLegacy.h"
#include "H2M/Scene/SceneLegacy.h"

#include <vector>


struct SelectedSubmesh
{
	H2M::EntityLegacy Entity;
	H2M::Ref<H2M::MeshPart> Mesh;
	float Distance;
};

class EntitySelection
{

public:
	static std::vector<SelectedSubmesh> s_SelectionContext;

};
