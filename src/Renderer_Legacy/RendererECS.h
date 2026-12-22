#pragma once

#include "RendererBasic.h"


class RendererECS : public RendererBasic
{

public:
	RendererECS();
	~RendererECS();

	virtual void Init(AppScene* scene) override;

	virtual void BeginFrame() override;
	virtual void WaitAndRender(float deltaTime, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix) override;

	virtual void SetShaders() override;

	void RenderPassShadow(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderOmniShadows(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassCascadedShadowMaps(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix); // Working on lighting + shadows in Hazel (20.11.2020)
	void RenderPassOmniShadow(PointLightLegacy* light, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);

	void RenderWaterEffects(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassWaterReflection(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassWaterRefraction(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);

	void RenderPassMain(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void PostProcessing(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);


};
