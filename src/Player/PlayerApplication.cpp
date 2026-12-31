#include "PlayerApplication.h"

#include "PlayerLayer.h"

#include "Renderer/Renderer.h"


SceneProperties PlayerApplication::CreateScene()
{
	return { nullptr, nullptr, SceneName::ENV_MAP_VULKAN };
}

RendererAPI* PlayerApplication::CreateRendererAPI()
{
	return new Renderer();
}

void PlayerApplication::PushLayers(Application& application)
{
	m_PlayerLayer = new PlayerLayer();
	application.PushLayer(m_PlayerLayer);
}

void PlayerApplication::Draw()
{
	m_PlayerLayer->Draw();
}

// Nobody plays without the keyboard and the mouse. A run for a test or a measurement goes on: nobody watches it
bool PlayerApplication::PausesWithoutFocus()
{
	const ApplicationCommandLine& options = Application::Get()->GetCommandLine();
	return !options.Background && options.ExitAfterSeconds <= 0.0f && options.FrameStatsWarmup < 0.0f;
}
