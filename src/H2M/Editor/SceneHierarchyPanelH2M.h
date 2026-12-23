/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "pch.h"

#include "H2M/Renderer/Model.h"
#include "H2M/Scene/SceneLegacy.h"
#include "H2M/Scene/EntityLegacy.h"

// ImGui
#define _CRT_SECURE_NO_WARNINGS
#include "imgui.h"

#include <imgui.h>
#include <imgui_internal.h>


struct aiNode;

namespace H2M
{

	class SceneHierarchyPanelH2M : public RefCounted // TODO: SceneHierarchyPanelH2M => EditorPanel => RefCounted
	{
	public:
		SceneHierarchyPanelH2M() = default;
		SceneHierarchyPanelH2M(Ref<SceneLegacy> scene);
		~SceneHierarchyPanelH2M();

		static void Init();
		static void Shutdown();

		void SetContext(Ref<SceneLegacy> scene);
		Ref<SceneLegacy> GetContext() { return m_Context; };
		void SetSelected(EntityLegacy entity);
		void SetSelectionChangedCallback(const std::function<void(EntityLegacy)>& func) { m_SelectionChangedCallback = func; }
		void SetEntityDeletedCallback(const std::function<void(EntityLegacy)>& func) { m_EntityDeletedCallback = func; }
		void SetMeshAssetConvertCallback(const std::function<void(EntityLegacy, Ref<Model>)>& func) { m_MeshAssetConvertCallback = func; } // TODO: Model => MeshSourceH2M
		void SetInvalidMetadataCallback(const std::function<void(EntityLegacy, AssetHandle)>& func) { m_InvalidMetadataCallback = func; }

		EntityLegacy GetSelectedEntity() const { return m_SelectionContext; }
		void SetSelectedEntity(EntityLegacy entity) { m_SelectionContext = entity; }

		void OnImGuiRender(bool* p_open = (bool*)0);

	private:
		void DrawEntityNode(EntityLegacy entity);
		void DrawMeshNode(Mesh* mesh, uint32_t& imguiMeshID);
		void MeshNodeHierarchy(Mesh* mesh, aiNode* node, const glm::mat4& parentTransform, uint32_t level);
		void DrawComponents(EntityLegacy entity);
		void DrawEntitySubmeshes(EntityLegacy entity);

	private:
		Ref<SceneLegacy> m_Context;
		EntityLegacy m_SelectionContext;

		std::function<void(EntityLegacy)> m_SelectionChangedCallback;
		std::function<void(EntityLegacy)> m_EntityDeletedCallback;
		std::function<void(EntityLegacy, Ref<Model>)> m_MeshAssetConvertCallback; // TODO: Model => MeshSourceH2M
		std::function<void(EntityLegacy, AssetHandle)> m_InvalidMetadataCallback;

		static Ref<Texture2D> s_PencilIcon;
		static Ref<Texture2D> s_PlusIcon;
		static Ref<Texture2D> s_GearIcon;

	};

}
