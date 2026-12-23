#pragma once

#include "Renderer/Resources/ShaderMaterial.h"

#include "Material/MaterialLegacy.h"


class MaterialInstanceLegacy : public H2M::ShaderMaterial
{
public:
	MaterialInstanceLegacy(const H2M::Ref<H2M::ShaderMaterial>& material, const std::string& name = "");
	~MaterialInstanceLegacy();

	void Bind();
	H2M::Ref<H2M::Shader> GetShader() { return m_Material->GetShader(); }

private:
	H2M::Ref<H2M::ShaderMaterial> m_Material;
	std::string m_Name;

};
