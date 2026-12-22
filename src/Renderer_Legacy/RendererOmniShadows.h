#pragma once

#include "Renderer_Legacy/RendererBasic.h"


class RendererOmniShadows : public RendererBasic
{

public:
	RendererOmniShadows();
	~RendererOmniShadows();

	virtual void Init(AppScene* scene) override;

	virtual void BeginFrame() override;
	virtual void WaitAndRender(float deltaTime, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix) override;

	virtual void SetShaders() override;

	void RenderPassMain(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderOmniShadows(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void RenderPassOmniShadow(PointLightLegacy* light, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);

};
