#pragma once

#include "Core/Application.h"


class PlayerLayer;

// The player on the application: the renderer (src/Renderer) and the PlayerLayer; no older scene class, no ImGui
class PlayerApplication : public ApplicationClient
{
public:
	virtual SceneProperties CreateScene() override;
	virtual RendererAPI* CreateRendererAPI() override;
	virtual void PushLayers(Application& application) override;
	virtual void Draw() override;
	virtual bool PausesWithoutFocus() override;

private:
	PlayerLayer* m_PlayerLayer = nullptr; // the application's layer stack owns it
};
