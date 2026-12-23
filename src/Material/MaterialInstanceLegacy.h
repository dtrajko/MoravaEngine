#pragma once

#include "Renderer/Resources/ShaderMaterial.h"

#include "Material/MaterialLegacy.h"


class MaterialInstanceLegacy : public ShaderMaterial
{
public:
	MaterialInstanceLegacy(const Ref<ShaderMaterial>& material, const std::string& name = "");
	~MaterialInstanceLegacy();

	void Bind();
	Ref<Shader> GetShader() { return m_Material->GetShader(); }

private:
	Ref<ShaderMaterial> m_Material;
	std::string m_Name;

};
