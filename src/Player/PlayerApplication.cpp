#include "PlayerApplication.h"

#include "PlayerLayer.h"

#include "Renderer/Renderer.h"


SceneProperties PlayerApplication::CreateScene()
{
	return { nullptr, nullptr, SceneName::ENV_MAP_VULKAN };
}

H2M::RendererAPI* PlayerApplication::CreateRendererAPI()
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
