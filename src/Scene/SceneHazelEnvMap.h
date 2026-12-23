#pragma once

#include "Core/Events/KeyEvent.h"
#include "Core/Ref.h"
#include "Renderer/Resources/Model.h"
#include "Legacy/Scene/EntityLegacy.h"

#include "Framebuffer/MoravaFramebuffer.h"
#include "Mesh/Grid.h"
#include "Scene/AppScene.h"
#include "Texture/MoravaTexture.h"

#if defined(MORAVA_MONO)
#include "Mono/GameInvoker/CsGame.h"
#endif

#include <map>
#include <string>


class EditorLayerLegacy;

class SceneHazelEnvMap : public AppScene
{

public:
	SceneHazelEnvMap();
	virtual ~SceneHazelEnvMap() override;

	virtual void Update(float timestep, Window* mainWindow) override;
	virtual void UpdateImGui(float timestep, Window* mainWindow) override;
	virtual void ShowExampleAppDockSpace(bool* p_open, Window* mainWindow) override;
	virtual void Render(Window* mainWindow, glm::mat4 projectionMatrix, std::string passType,
		std::map<std::string, H2M::Ref<MoravaShader>> shaders, std::map<std::string, int> uniforms) override;
	void SetupUniforms();

private:
	virtual void SetLightManager() override;
	virtual void SetWaterManager(int width, int height) override;
	virtual void SetupTextures() override;
	virtual void SetupTextureSlots() override;
	virtual void SetupMaterials() override;
	virtual void SetupMeshes() override;
	virtual void SetupModels() override;
	virtual void SetupFramebuffers() override;

	void SetupShaders(); // Usually in Renderer* classes

	bool OnKeyPressed(H2M::KeyPressedEvent& e);

	// Temporary/experimental
	virtual void OnEntitySelected(H2M::EntityLegacy entity) override;

private:
	EditorLayerLegacy* m_EnvMapEditorLayer;

	H2M::Ref<MoravaShader> m_ShaderBackground;
	H2M::Ref<MoravaShader> m_ShaderBasic;

	Grid* m_Grid;
	Pivot* m_PivotScene;

#if defined(MORAVA_MONO)
	CsGame* m_CsGame; // C# scripting (CMake: MORAVA_MONO)
#endif

	friend class EditorLayerLegacy;

};
