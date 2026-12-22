#include "Material/MaterialInstanceLegacy.h"


MaterialInstanceLegacy::MaterialInstanceLegacy(const H2M::Ref<H2M::ShaderMaterial>& material, const std::string& name)
	: H2M::ShaderMaterial(material, name)
{
}

MaterialInstanceLegacy::~MaterialInstanceLegacy()
{
}

void MaterialInstanceLegacy::Bind()
{
	m_Material->GetShader()->Bind();
}
