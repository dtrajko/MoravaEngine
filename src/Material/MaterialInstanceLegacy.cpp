#include "Material/MaterialInstanceLegacy.h"


MaterialInstanceLegacy::MaterialInstanceLegacy(const Ref<ShaderMaterial>& material, const std::string& name)
	: ShaderMaterial(material, name)
{
}

MaterialInstanceLegacy::~MaterialInstanceLegacy()
{
}

void MaterialInstanceLegacy::Bind()
{
	m_Material->GetShader()->Bind();
}
