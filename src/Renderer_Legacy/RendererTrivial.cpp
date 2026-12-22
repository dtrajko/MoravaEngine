#include "RendererTrivial.h"

#if defined(GRAPHICS_API_VULKAN)
#endif

#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Renderer.h"
#endif


RendererTrivial::RendererTrivial()
{
}

RendererTrivial::~RendererTrivial()
{
}

void RendererTrivial::Init(AppScene* scene)
{
	SetShaders();
}

void RendererTrivial::SetShaders()
{
}

void RendererTrivial::RenderOmniShadows(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix)
{
}

void RendererTrivial::RenderPassOmniShadow(PointLightLegacy* light, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix)
{
}

void RendererTrivial::RenderPassMain(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix)
{
	glViewport(0, 0, (GLsizei)mainWindow->GetWidth(), (GLsizei)mainWindow->GetHeight());

	// Clear the window
	RendererBasic::Clear();

	// ...

	scene->GetSettings().enableCulling ? EnableCulling() : DisableCulling();
	std::string passType = "main";
	scene->Render(mainWindow, projectionMatrix, passType, RendererBasic::GetShaders(), RendererBasic::GetUniforms());
}

void RendererTrivial::BeginFrame()
{
}

void RendererTrivial::WaitAndRender(float deltaTime, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix)
{
	// In Hazel: s_Data.m_CommandQueue.Execute()

	RendererBasic::UpdateProjectionMatrix(&projectionMatrix, scene);

	RenderPassMain(mainWindow, scene, projectionMatrix);
}
