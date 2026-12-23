#pragma once

#include "Core/Layer.h"

#include "Core/Window.h"
#include "Scene/AppScene.h"


/***
 * Slightly modified version of Layer to be used in MoravaEngine environment
 */
class MoravaLayer : public Layer
{
public:
	MoravaLayer(const std::string& name = "MoravaLayer");
	virtual ~MoravaLayer();

	virtual void OnAttach() override = 0;
	virtual void OnDetach() override = 0;
	virtual void OnUpdate(Timestep ts) override = 0;
	virtual void OnEvent(Event& event) override = 0;
	virtual void OnImGuiRender() override {}; // Hazel version
	virtual void OnImGuiRender(Window* mainWindow, AppScene* scene) = 0; // MoravaEngine version

};
