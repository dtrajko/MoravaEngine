#pragma once

#include "Mesh/Mesh.h"
#include "Mesh/ModelLegacy.h"


class Ring90 : public Mesh
{
public:
	Ring90();
	Ring90(glm::vec3 scale);
	virtual void Generate(glm::vec3 scale) override;
	virtual ~Ring90() override;

private:
	ModelLegacy* m_Model;

};
