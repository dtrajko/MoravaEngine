#include "MaterialEditorPanel.h"
#include "Core/EnginePaths.h"

#include "Material/MaterialLibraryLegacy.h"

#include "imgui.h"


MaterialEditorPanel::MaterialEditorPanel()
{
	m_CheckerboardTexture = ResourceManager::LoadTexture2D_H2M(TEXTURES_DIR "/Hazel/Checkerboard.png", true);
}

MaterialEditorPanel::~MaterialEditorPanel()
{
}

void MaterialEditorPanel::OnImGuiRender(bool* p_open)
{
	ImGui::Begin("Material Editor", p_open);

	unsigned int materialIndex = 0;
	for (auto material_it = MaterialLibraryLegacy::s_EnvMapMaterials.begin(); material_it != MaterialLibraryLegacy::s_EnvMapMaterials.end();)
	{
		H2M::RefH2M<PBRMaterialLegacy> material = material_it->second;
		std::string materialName = material->GetName();
		MaterialUUID materialUUID = material->GetUUID();

		// Material section
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
		bool opened = ImGui::TreeNodeEx((void*)(uint64_t)(uint32_t)materialIndex++, flags, "%s", materialName.c_str());

		bool materialDelete = false;
		bool materialClone = false;

		if (ImGui::BeginPopupContextItem())
		{
			if (ImGui::MenuItem("Delete Material"))
			{
				materialDelete = true;
			}

			if (ImGui::MenuItem("Clone Material"))
			{
				materialClone = true;
			}

			ImGui::EndPopup();
		}

		if (opened)
		{
			ImGuiWrapper::DrawMaterialUI(material, m_CheckerboardTexture);

			ImGui::TreePop();
		}

		if (materialClone) {
			auto envMapMaterialSrc = MaterialLibraryLegacy::s_EnvMapMaterials.at(materialUUID);
			H2M::RefH2M<PBRMaterialLegacy> envMapMaterialDst = H2M::RefH2M<PBRMaterialLegacy>::Create(MaterialLibraryLegacy::NewMaterialName(), envMapMaterialSrc);
			MaterialLibraryLegacy::AddEnvMapMaterial(envMapMaterialDst->GetUUID(), envMapMaterialDst);
		}

		if (materialDelete) {
			material_it = MaterialLibraryLegacy::s_EnvMapMaterials.erase(material_it++);
		}
		else {
			++material_it;
		}
	}

	// Right-click on blank space
	if (ImGui::BeginPopupContextWindow(0, 1))
	{
		if (ImGui::MenuItem("Create a Material"))
		{
			MaterialLibraryLegacy::AddNewMaterial("");
		}
		ImGui::EndPopup();
	}

	ImGui::End();
}
