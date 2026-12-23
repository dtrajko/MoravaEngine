/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "EditorLayerVulkanLegacy.h"

#include "Renderer/Resources/Renderer2D.h"

#include "imgui.h"
#include "imgui_internal.h"

#include "ImGuizmo.h"


namespace H2M
{

#define MAX_PROJECT_NAME_LENGTH 255
#define MAX_PROJECT_FILEPATH_LENGTH 512

	static char* s_ProjectNameBuffer = new char[MAX_PROJECT_NAME_LENGTH];
	static char* s_ProjectFilePathBuffer = new char[MAX_PROJECT_FILEPATH_LENGTH];


	EditorLayerVulkanLegacy::EditorLayerVulkanLegacy(const Ref<UserPreferences>& userPreferences)
		: m_UserPreferences(userPreferences)
	{
		Log::GetLogger()->info("EditorLayerVulkanLegacy::EditorLayerVulkan method called!");
	}

	EditorLayerVulkanLegacy::~EditorLayerVulkanLegacy()
	{
		Log::GetLogger()->info("EditorLayerVulkanLegacy::~EditorLayerVulkan method called!");
	}

	auto operator < (const ImVec2& lhs, const ImVec2 rhs)
	{
		return lhs.x < rhs.x&& lhs.y < rhs.y;
	}

	static std::string s_HazelInstallPath = "";

	void EditorLayerVulkanLegacy::OnAttach()
	{
		Log::GetLogger()->info("EditorLayerVulkanLegacy::OnAttach method called!");
	}

	void EditorLayerVulkanLegacy::OnDetach()
	{
		Log::GetLogger()->info("EditorLayerVulkanLegacy::OnAttach method called!");
	}

	void EditorLayerVulkanLegacy::OnScenePlay()
	{
	}

	void EditorLayerVulkanLegacy::OnSceneStop()
	{
	}

	void EditorLayerVulkanLegacy::OnSceneStartSimulation()
	{
	}

	void EditorLayerVulkanLegacy::OnSceneStopSimulation()
	{
	}

	void EditorLayerVulkanLegacy::UpdateWindowTitle(const std::string& sceneName)
	{
		std::string rendererAPI = "";
		
		switch (RendererAPI::Current())
		{
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL:
				rendererAPI = "OpenGL";
				break;
#endif
			case RendererAPIType::Vulkan:
				rendererAPI = "Vulkan";
				break;
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:
				rendererAPI = "DirectX 11";
				break;
#endif
			default: break;
		}
	}

	void EditorLayerVulkanLegacy::UI_DrawMenubar()
	{
	}

	float EditorLayerVulkanLegacy::UI_DrawTitlebar()
	{
		return 0.0f;
	}

	void EditorLayerVulkanLegacy::UI_HandleManualWindowResize()
	{
	}

	bool EditorLayerVulkanLegacy::UI_TitleBarHitTest(int x, int y) const
	{
		return m_TitleBarHovered;
	}

	float EditorLayerVulkanLegacy::GetSnapValue()
	{
		switch (m_GizmoType)
		{
			case ImGuizmo::OPERATION::TRANSLATE: return 0.5f;
			case ImGuizmo::OPERATION::ROTATE: return 45.0f;
			case ImGuizmo::OPERATION::SCALE: return 0.5f;
		}
		return 0.0f;
	}

	void EditorLayerVulkanLegacy::DeleteEntity(EntityLegacy entity)
	{
	}

	void EditorLayerVulkanLegacy::UpdateSceneRendererSettings()
	{
	}

	void EditorLayerVulkanLegacy::OnUpdate(Timestep ts)
	{
	}

	void EditorLayerVulkanLegacy::OnImGuiRender()
	{
	}

	void EditorLayerVulkanLegacy::OnEvent(Event& e)
	{
	}

	void EditorLayerVulkanLegacy::OnRender2D()
	{
	}

	bool EditorLayerVulkanLegacy::OnKeyPressedEvent(KeyPressedEvent& e)
	{
		return false;
	}

	bool EditorLayerVulkanLegacy::OnMouseButtonPressed(MouseButtonPressedEvent& e)
	{
		return false;
	}

	void EditorLayerVulkanLegacy::SelectEntity(EntityLegacy entity)
	{
	}

	void EditorLayerVulkanLegacy::OpenProject()
	{
	}

	void EditorLayerVulkanLegacy::OpenProject(const std::string& filepath)
	{
	}

	void EditorLayerVulkanLegacy::CreateProject(std::filesystem::path projectPath)
	{
	}

	void EditorLayerVulkanLegacy::SaveProject()
	{
	}

	void EditorLayerVulkanLegacy::CloseProject(bool unloadProject)
	{
	}

	void EditorLayerVulkanLegacy::NewScene(const std::string& name)
	{
	}

	void EditorLayerVulkanLegacy::OpenScene()
	{
	}

	void EditorLayerVulkanLegacy::OpenScene(const std::string& filepath)
	{
	}

	void EditorLayerVulkanLegacy::SaveScene()
	{
	}

	void EditorLayerVulkanLegacy::SaveSceneAs()
	{
	}

	void EditorLayerVulkanLegacy::UI_WelcomePopup()
	{
	}

	void EditorLayerVulkanLegacy::UI_AboutPopup()
	{
	}

	void EditorLayerVulkanLegacy::UI_CreateNewMeshPopup()
	{
	}

	void EditorLayerVulkanLegacy::UI_InvalidAssetMetadataPopup()
	{
	}

	void EditorLayerVulkanLegacy::UI_NewScene()
	{
	}

	std::pair<float, float> EditorLayerVulkanLegacy::GetMouseViewportSpace(bool primaryViewport)
	{
		return std::pair<float, float>();
	}

	std::pair<glm::vec3, glm::vec3> EditorLayerVulkanLegacy::CastRay(const EditorCameraLegacy& camera, float mx, float my)
	{
		return std::pair<glm::vec3, glm::vec3>();
	}

	void EditorLayerVulkanLegacy::SceneHierarchyInvalidMetadataCallback(EntityLegacy entity, AssetHandle handle)
	{
	}

	void EditorLayerVulkanLegacy::OnSelected(const SelectedSubmesh& selectionContext)
	{
	}

	void EditorLayerVulkanLegacy::OnEntityDeleted(EntityLegacy e)
	{
	}

	Ray EditorLayerVulkanLegacy::CastMouseRay()
	{
		return Ray();
	}

}
