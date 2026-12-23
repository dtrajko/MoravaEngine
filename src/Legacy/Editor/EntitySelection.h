#pragma once

#include "Renderer/Resources/Model.h"
#include "Legacy/Scene/EntityLegacy.h"
#include "Legacy/Scene/SceneLegacy.h"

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
