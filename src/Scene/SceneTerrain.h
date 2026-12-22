#pragma once

#include "Scene/AppScene.h"


class SceneTerrain : public AppScene
{

public:
	SceneTerrain();
	virtual ~SceneTerrain() override;

	virtual void Update(float timestep, Window* mainWindow) override;
	virtual void UpdateImGui(float timestep, Window* mainWindow) override;

	virtual void ShowExampleAppDockSpace(bool* p_open, Window* mainWindow) override;
	virtual void RenderImGuiMenu(Window* mainWindow, ImGuiDockNodeFlags dockspaceFlags) override;

	virtual void Render(Window* mainWindow, glm::mat4 projectionMatrix, std::string passType,
		std::map<std::string, H2M::RefH2M<MoravaShader>> shaders, std::map<std::string, int> uniforms) override;
	virtual void RenderWater(glm::mat4 projectionMatrix, std::string passType,
		std::map<std::string, H2M::RefH2M<MoravaShader>> shaders, std::map<std::string, int> uniforms) override;
	virtual bool IsWaterOnScene() override { return true; } // a water surface at waterHeight (see RenderWater)

private:
	virtual void SetSkybox() override;
	virtual void SetupTextures() override;
	virtual void SetupMeshes() override;
	virtual void SetupModels() override;

	glm::vec3 m_TerrainScale;
	float m_Tiling_Factor;

	bool m_ShowWindowSceneSettings = true;
	bool m_ShowWindowFramebuffers = true;

};
