#pragma once

#include "RendererBasic.h"


class RendererLegacy : public RendererBasic
{

public:
	RendererLegacy();
	virtual void Init(AppScene* scene) override;
	virtual void SetUniforms() override;
	virtual void SetShaders() override;
	virtual void BeginFrame() override;
	virtual void WaitAndRender(float deltaTime, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix) override;
	void RenderPassMain(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderOmniShadows(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderWaterEffects(float deltaTime, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassShadow(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassOmniShadow(PointLightLegacy* light, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassWaterReflection(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassWaterRefraction(Window* mainWindow, AppScene* scene ,glm::mat4 projectionMatrix);
	~RendererLegacy();

};
