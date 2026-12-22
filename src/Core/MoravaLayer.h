#pragma once

#include "H2M/Core/LayerH2M.h"

#include "Core/Window.h"
#include "Scene/AppScene.h"


/***
 * Slightly modified version of H2M::Layer to be used in MoravaEngine environment
 */
class MoravaLayer : public H2M::LayerH2M
{
public:
	MoravaLayer(const std::string& name = "MoravaLayer");
	virtual ~MoravaLayer();

	virtual void OnAttach() override = 0;
	virtual void OnDetach() override = 0;
	virtual void OnUpdate(H2M::TimestepH2M ts) override = 0;
	virtual void OnEvent(H2M::EventH2M& event) override = 0;
	virtual void OnImGuiRender() override {}; // Hazel version
	virtual void OnImGuiRender(Window* mainWindow, AppScene* scene) = 0; // MoravaEngine version

};
