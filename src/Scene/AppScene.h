#pragma once

#include "H2M/Core/Events/ApplicationEvent.h"
#include "H2M/Scene/SceneLegacy.h"

#include "Camera/FlyCamera.h"
#include "Camera/CameraController.h"
#include "Core/AABBLegacy.h"
#include "Core/CommonStructs.h"
#include "Core/CommonValues.h"
#include "Core/ResourceManager.h"
#include "Core/Window.h"
#include "Editor_Legacy/Pivot.h"
#include "Editor_Legacy/SceneObject.h"
#include "ImGui/ImGuiWrapper.h"
#include "Light/DirectionalLightLegacy.h"
#include "Light/LightManager.h"
#include "Light/PointLightLegacy.h"
#include "Light/SpotLightLegacy.h"
#include "Material/MaterialLegacy.h"
#include "Mesh/Mesh.h"
#include "Mesh/ModelLegacy.h"
#include "Renderer_Legacy/RendererBasic.h"
#include "Skybox/Skybox.h"
#include "Texture/MoravaTexture.h"
#include "Texture/TextureLoader.h"
#include "Water/WaterManager.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>

#include <vector>
#include <map>
#include <string>

#include "../vendor/ImGui/imgui_internal.h"

struct SceneSettings
{
	// features
	bool enableShadows;
	bool enableOmniShadows;
	bool enableCascadedShadowMaps;
	bool enablePointLights;
	bool enableSpotLights;
	bool enableWaterEffects;
	bool enableSkybox;
	bool enableNormalMaps;
	bool enableCulling;
	bool enableParticles;

	// camera
	glm::vec3 cameraPosition;
	float cameraStartYaw;
	float cameraStartPitch;
	float cameraMoveSpeed;
	float nearPlane;
	float farPlane;

	// directional light
	SDirectionalLight directionalLight;
	glm::mat4 lightProjectionMatrix;

	// point lights
	SPointLight pointLights[MAX_POINT_LIGHTS];

	// spot lights
	SSpotLight spotLights[MAX_POINT_LIGHTS];

	// shadow
	unsigned int shadowMapWidth;
	unsigned int shadowMapHeight;

	// omni shadows
	unsigned int omniShadowMapWidth;
	unsigned int omniShadowMapHeight;

	float shadowSpeed;

	// water
	float waterHeight;
	float waterWaveSpeed;
	float underwaterFogDensity = 0.06f; // fog when the camera is below waterHeight
};

class LightManager;

class AppScene : public H2M::SceneLegacy
{
public:
	AppScene();
	virtual ~AppScene();

	virtual void Update(float timestep, Window* mainWindow);
	virtual void UpdateImGui(float timestep, Window* mainWindow) = 0;

	virtual void ShowExampleAppDockSpace(bool* p_open, Window* mainWindow);
	virtual void RenderImGuiMenu(Window* mainWindow, ImGuiDockNodeFlags dockspaceFlags);

	virtual void Render(Window* mainWindow, glm::mat4 projectionMatrix, std::string passType,
		std::map<std::string, H2M::Ref<MoravaShader>> shaders, std::map<std::string, int> uniforms) = 0;
	virtual void RenderWater(glm::mat4 projectionMatrix, std::string passType,
		std::map<std::string, H2M::Ref<MoravaShader>> shaders, std::map<std::string, int> uniforms) {}

	virtual void OnWindowResize(H2M::WindowResizeEvent& e);

	// The scene has a water surface: scenes that draw one override this (a quad or a ground plane is not water)
	virtual inline bool IsWaterOnScene() { return false; }
	// Water reflection / refraction passes and underwater effects: enabled in the settings and a water surface on the scene
	bool HasWaterEffects() { return sceneSettings.enableWaterEffects && IsWaterOnScene(); }
	// The camera is below the water surface (never in a scene without water effects): underwater tint and fog
	bool IsCameraUnderwater();

	inline bool IsWireframeEnabled() { return m_WireframeEnabled; }

	// Getters
	FlyCamera* GetCamera();
	inline CameraController* GetCameraController() const { return m_CameraController; }
	static inline SceneSettings GetSettings() { return sceneSettings; }
	std::map<std::string, H2M::Ref<MoravaTexture>> GetTextures() const { return textures; }
	std::map<std::string, GLuint> GetTextureSlots() const { return textureSlots; }
	inline std::map<std::string, MaterialLegacy*> GetMaterials() const { return materials; }
	inline std::map<std::string, ModelLegacy*> GetModels() const { return models; }
	inline std::map<std::string, Mesh*> GetMeshes() const { return meshes; }
	inline WaterManager* GetWaterManager() const { return m_WaterManager; }
	inline std::shared_ptr<Skybox> GetSkybox() const { return m_Skybox; }
	inline float GetFOV() { return m_FOV; };
	inline std::map<std::string, float>* GetProfilerResults() { return &m_ProfilerResults; }

	// Setters
	virtual void SetCamera();
	virtual void SetLightManager();
	virtual void SetWaterManager(int width, int height);
	inline void SetWireframeEnabled(bool wireframeEnabled) { m_WireframeEnabled = wireframeEnabled; }
	inline void SetFOV(float FOV) { m_FOV = FOV; }

private:
	virtual void SetupTextures();
	virtual void SetupTextureSlots();
	virtual void SetupMaterials();
	virtual void SetupMeshes();
	virtual void SetupParticles();
	virtual void SetupModels();
	virtual void SetupFramebuffers();
	virtual void SetupShaders();
	virtual void SetSkybox();

public:
	static glm::mat4* s_ImGuizmoTransform;
	static int s_ImGuizmoType;
	inline static SceneSettings sceneSettings;

protected:

	float m_FOV;
	float m_AspectRatio;

	FlyCamera* m_Camera = nullptr;
	CameraController* m_CameraController = nullptr;

	std::shared_ptr<Skybox> m_Skybox;
	std::vector<std::string> skyboxFaces;

	WaterManager* m_WaterManager = nullptr; // stays null in scenes whose SetWaterManager() creates none

	std::map<std::string, H2M::Ref<MoravaTexture>> textures;
	std::map<std::string, GLuint> textureSlots;
	std::map<std::string, Mesh*> meshes;
	std::map<std::string, ModelLegacy*> models;
	std::map<std::string, MaterialLegacy*> materials;

	std::map<std::string, float> m_ProfilerResults;

	ImGuiID m_DockspaceID = 0; // the dockspace of ShowExampleAppDockSpace (0 until it ran), for docking a scene's panels

private:
	DirectionalLightLegacy directionalLight;
	PointLightLegacy pointLights[MAX_POINT_LIGHTS];
	SpotLightLegacy spotLights[MAX_SPOT_LIGHTS];

	std::map<std::string, H2M::Ref<MoravaShader>> shaders;
	std::map<std::string, int> uniforms;

	unsigned int shadowMapWidth;
	unsigned int shadowMapHeight;

	unsigned int omniShadowMapWidth;
	unsigned int omniShadowMapHeight;

	bool m_WireframeEnabled;

	EventCooldown m_KeyPressCooldown;

};
