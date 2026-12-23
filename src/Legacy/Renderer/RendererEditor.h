#pragma once

#include "Legacy/Renderer/RendererBasic.h"


class RendererEditor : public RendererBasic
{

public:
	RendererEditor();
	~RendererEditor();

	virtual void Init(AppScene* scene) override;

	virtual void BeginFrame() override;
	virtual void WaitAndRender(float deltaTime, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix) override;

	virtual void SetUniforms() override;
	virtual void SetShaders() override;
	void RenderPassMain(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassShadow(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderOmniShadows(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderWaterEffects(float deltaTime, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassOmniShadow(PointLightLegacy* light, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassWaterReflection(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassWaterRefraction(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);

private:
	void RenderStageSetUniforms(AppScene* scene, glm::mat4* projectionMatrix);

private:
	std::map<std::string, int> m_OmniShadowTxSlots;

	bool m_IsViewportEnabled;

};
