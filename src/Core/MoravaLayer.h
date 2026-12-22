#pragma once

#include "H2M/Core/Layer.h"

#include "Core/Window.h"
#include "Scene/AppScene.h"


/***
 * Slightly modified version of H2M::Layer to be used in MoravaEngine environment
 */
class MoravaLayer : public H2M::Layer
{
public:
	MoravaLayer(const std::string& name = "MoravaLayer");
	virtual ~MoravaLayer();

	virtual void OnAttach() override = 0;
	virtual void OnDetach() override = 0;
	virtual void OnUpdate(H2M::Timestep ts) override = 0;
	virtual void OnEvent(H2M::Event& event) override = 0;
	virtual void OnImGuiRender() override {}; // Hazel version
	virtual void OnImGuiRender(Window* mainWindow, AppScene* scene) = 0; // MoravaEngine version

};
