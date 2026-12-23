#pragma once

#include "pch.h"

#include "Legacy/Editor/ContentBrowserPanel.h"
#include "Legacy/Editor/SceneHierarchyPanel.h"
#include "Legacy/Renderer/SceneRendererLegacy.h"

#include "Legacy/Editor/EntitySelection.h"
#include "Legacy/Editor/MaterialEditorPanel.h"
#include "EnvMap/PBRMaterialLegacy.h"
#include "EnvMap/EditorSharedDataLegacy.h"
#include "Framebuffer/ShadowMapLegacy.h"


enum class SelectionMode
{
	None = 0,
	Entity = 1,
	SubMesh = 2,
};

using SubmeshUUID = std::string;

class EditorLayerLegacy
{
public:
	EditorLayerLegacy() = default;
	EditorLayerLegacy(const std::string& filepath, AppScene* scene);
	~EditorLayerLegacy();

	void Init();

	void OnAttach();
	void OnDetach();

	void OnUpdate(float timestep);
	void OnUpdateEditor(Ref<SceneLegacy> scene, float timestep);
	void OnUpdateRuntime(Ref<SceneLegacy> scene, float timestep);

	void OnRenderShadow(Window* mainWindow);
	void RenderSubmeshesShadowPass(Ref<MoravaShader> shader);

	void OnRenderShadowOmni(Window* mainWindow);
	void RenderShadowOmniSingleLight(Window* mainWindow, EntityLegacy lightEntity, Ref<OmniShadowMap> omniShadowMap);

	void OnRenderCascadedShadowMaps(Window* mainWindow);

	void OnRenderWaterReflection(Window* mainWindow);
	void OnRenderWaterRefraction(Window* mainWindow);

	void OnRender(Window* mainWindow);

	void PostProcessing(Window* mainWindow);

	// void RenderFullscreen(Window* mainWindow);
	// bool GetFullscreenEnabled() { return m_FullscreenEnabled; }

	void OnRenderEditor();
	void OnRenderRuntime();

	void OnImGuiRender(Window* mainWindow, AppScene* scene);
	void ShowExampleAppDockSpace(bool* p_open, Window* mainWindow);

	void DisplaySubmeshMaterialSelector(bool* p_open);

	void UpdateSubmeshMaterialMap(EntityLegacy entity, MeshPart* submesh);

	// EditorLayer
	void OnEvent(Event& e);

	bool OnKeyPressedEvent(KeyPressedEvent& e); // EditorLayer::OnKeyPressedEvent()
	bool OnMouseButtonPressed(MouseButtonPressedEvent& e); // EditorLayer::OnMouseButtonPressedEvent()
	bool OnMouseScrolled(MouseScrolledEvent& e);

	void OnOverlayRender();

	void NewScene();
	void OpenScene();
	void OpenScene(const std::filesystem::path& path);
	void SaveScene();
	void SaveSceneAs();

	void SerializeScene(Ref<SceneLegacy> scene, const std::filesystem::path& path);

	void OnScenePlay();
	void OnSceneStop();

	void OnDuplicateEntity();

	// UI Panels
	void UI_Toolbar();

	void OnNewScene(glm::vec2 viewportSize);

	void UpdateWindowTitle(const std::string& sceneName);

	void OnSelected(const SelectedSubmesh& selectionContext);
	void OnEntityDeleted(EntityLegacy e);

	void SelectEntity(EntityLegacy e);

	void CameraSyncECS();
	void UpdateImGuizmo(Window* mainWindow);
	EntityLegacy CreateEntity(const std::string& name);
	EntityLegacy LoadEntity(std::string fullPath);
	CameraComponentLegacy GetMainCameraComponent();

	void ShowBoundingBoxes(bool showBoundingBoxes, bool showBoundingBoxesOnTop);

	static void AddSubmeshToSelectionContext(SelectedSubmesh submesh);

	// Setters
	void SetSkyboxLOD(float LOD);

	// Getters
	Ref<MoravaShader> GetShaderPBR_Anim();
	Ref<MoravaShader> GetShaderPBR_Static();
	inline std::map<std::string, unsigned int>& GetSamplerSlots() { return EditorSharedDataLegacy::s_SamplerSlots; }
	inline bool& GetRadiancePrefilter() { return EditorSharedDataLegacy::s_RadiancePrefilter; }
	inline float& GetEnvMapRotation() { return EditorSharedDataLegacy::s_EnvMapRotation; }
	inline Ref<Texture2D> GetCheckerboardTexture() { return s_CheckerboardTexture; }
	inline Ref<TextureCube> GetSkyboxTexture() { return m_SkyboxTexture; }
	EntityLegacy GetMeshEntity();
	inline float& GetSkyboxExposureFactor() { return EditorSharedDataLegacy::s_SkyboxExposureFactor; };
	float& GetSkyboxLOD();
	void SetViewportBounds(glm::vec2* viewportBounds);
	inline bool* GetDisplayHazelGrid() { return &EditorSharedDataLegacy::s_DisplayHazelGrid; }
	inline bool* GetDisplayBoundingBoxes() { return &m_DisplayBoundingBoxes; };
	inline bool* GetDisplayRay() { return &EditorSharedDataLegacy::s_DisplayRay; };

	// Renderer
	void SubmitMesh(Model* mesh, const glm::mat4& transform, MaterialLegacy* overrideMaterial);

	// from SceneHazelEnvMap
	void SetupRenderFramebuffer();
	void ResizeViewport();

	Camera* GetActiveCamera() const { return m_ActiveCamera; }

	EditorCameraLegacy* GetEditorCamera() const { return m_EditorCamera; }

	Ref<SceneLegacy> GetActiveScene() { return m_ActiveScene; }

private:
	void SetupContextData(AppScene* scene);
	void SetupShaders();
	void UpdateUniforms();
	void SetSkybox(Ref<TextureCube> skybox);
	void SetupLights(); // temporary solution until lights are properly deserialized

	std::pair<glm::vec3, glm::vec3> CastRay(float mx, float my); // EditorLayer::CastRay()
	std::pair<float, float> GetMouseViewportSpace();
	std::vector<glm::mat4> CalculateLightTransform(glm::mat4 lightProj, glm::vec3 position);
	std::pair<int, int> GetMouseCoordsInViewport();
	std::pair<int, int> GetMouseCoordsInViewportFlipY();

	std::vector<EntityLegacy> GetDirectionalLightEntities();
	std::vector<EntityLegacy> GetPointLightEntities();
	std::vector<EntityLegacy> GetSpotLightEntities();

public:
	std::string m_Filepath;
	AppScene* m_Scene;

	static SelectionMode s_SelectionMode;
	static Ref<Texture2D> s_CheckerboardTexture;

	static Ref<PBRMaterialLegacy> s_DefaultMaterial;
	static Ref<PBRMaterialLegacy> s_LightMaterial;

	glm::mat4 m_CurrentlySelectedTransform;
	glm::mat4* m_RelativeTransform = nullptr;
	bool m_AllowViewportCameraEvents = true; // EditorLayer (Raypicking)

	// BEGIN Render Framebuffers
	Ref<MoravaFramebuffer> m_RenderFramebuffer;
	Ref<MoravaFramebuffer> m_PostProcessingFramebuffer;

	Ref<Framebuffer> m_RenderFramebufferTemp;
	// END Render Framebuffers

	// BEGIN Viewport
	struct Viewport
	{
		int X;
		int Y;
		int Width;
		int Height;
		int MouseX;
		int MouseY;
	};

	Viewport m_ImGuiViewport;
	Viewport m_ImGuiViewportEnvMap;

	// viewports private
	// -- viewport main
	// -- viewport environment map
	int m_ImGuiViewportEnvMapX;
	int m_ImGuiViewportEnvMapY;
	bool m_IsViewportEnvMapEnabled;
	bool m_ViewportEnvMapFocused;
	bool m_ViewportEnvMapHovered;
	glm::vec2 m_ViewportEnvMapSize;

	bool m_ViewportFocused = false;
	bool m_ViewportHovered = false;

	// Used in EditorLayerLegacy::CastRay
	glm::vec2 m_ViewportBounds[2];
	glm::vec2 m_ViewportSize = { 0.0f, 0.0f };
	glm::vec2 m_ViewportSizePrevious = { 0.0f, 0.0f };

	EventCooldown m_ResizeViewport;

	glm::vec2 m_ImGuiViewportMain;

	std::pair<uint32_t, uint32_t> m_MouseCoordsInViewport = { 0, 0 };
	std::pair<uint32_t, uint32_t> m_MouseCoordsInViewportFlipY = { 0, 0 };
	// END Viewport

	int m_EntityID = -1;

private:
	Ref<MoravaShader> m_ShaderShadow;
	Ref<MoravaShader> m_ShaderOmniShadow;
	Ref<MoravaShader> m_ShaderPostProcessing;
	Ref<MoravaShader> m_ShaderBloomBlur;

	int m_PostProcessingEffect = 0;
	bool m_PostProcessingEnabled = false;

	Ref<TextureCube> m_SkyboxTexture;

	// EntityLegacy m_DirectionalLightEntity;
	glm::mat4 m_LightProjectionMatrix;
	glm::vec3 m_LightDirection; // temporary, use DirectionalLightComponent
	/** END properties Hazelnut/EditorLayer **/

	// Materials
	float m_MaterialSpecular = 0.0f;
	float m_MaterialShininess = 0.0f;

	glm::vec3 m_NewDir;

	glm::vec2 m_WorkPosImGui; // window offset on monitor real estate

	bool m_ShowPhysicsColliders = true;

	enum class SceneState
	{
		Edit = 0,
		Play,
		Pause,
		Simulate,
	};
	SceneState m_SceneState = SceneState::Edit;

	bool m_DisplayBoundingBoxes;
	bool m_DrawOnTopBoundingBoxes; // obsolete?
	bool m_DisplayLineElements;

	// Hazel LIVE! #014
	bool m_ReloadScriptOnPlay = true;

	// Panels
	SceneHierarchyPanel* m_SceneHierarchyPanel;
	ContentBrowserPanel* m_ContentBrowserPanel;
	MaterialEditorPanel* m_MaterialEditorPanel;

	// Editor resources (BEGIN properties Hazelnut/EditorLayer)
	Ref<Texture2D> m_PlayButtonTex;

	Ref<Texture2D> m_IconPlay;
	Ref<Texture2D> m_IconStop;

	EditorCameraLegacy* m_EditorCamera;
	RuntimeCamera* m_RuntimeCamera;
	Camera* m_ActiveCamera;

	Ref<SceneLegacy> m_ActiveScene;
	Ref<SceneLegacy> m_EditorScene;

	std::filesystem::path m_EditorScenePath;

	float m_CameraMoveSpeed = 2.0f;

	// Hazel LIVE! #015
	bool m_UIShowBoundingBoxes;
	bool m_UIShowBoundingBoxesOnTop;

	std::string m_WindowTitleStatic = "";
	std::string m_WindowTitleDynamic = "";

	std::string m_StatusBarMessage = "";

	// bool m_FullscreenEnabled = false;

	bool m_ShowWindowSceneHierarchy = true;
	bool m_ShowWindowTransform      = true;
	bool m_ShowWindowMaterialEditor = true;
	bool m_ShowWindowAssetManager   = true;

	bool m_ShowWindowPostProcessing = false;
	bool m_ShowWindowShaderManager  = false;
	bool m_ShowWindowFramebuffers   = false;
	bool m_ShowWindowSettings       = false;
	bool m_ShowWindowRendererStats  = false;
	bool m_ShowWindowHelp           = false;
	bool m_ShowWindowMousePicker    = false;
	bool m_ShowWindowViewportInfo   = false;
	bool m_ShowWindowImGuiMetrics   = false;
	bool m_ShowViewportBounds       = true;

	std::string m_EnvMapFilename = "File Path";

	friend class SceneRendererOpenGLLegacy;

};
