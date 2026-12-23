#pragma once

#include "Renderer/Resources/Model.h"
#include "Legacy/Scene/EntityLegacy.h"
#include "Legacy/Scene/SceneLegacy.h"

#include <vector>


struct SelectedSubmesh
{
	EntityLegacy Entity;
	Ref<MeshPart> Mesh;
	float Distance;
};

class EntitySelection
{

public:
	static std::vector<SelectedSubmesh> s_SelectionContext;

};
