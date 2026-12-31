#include "EditorLayer.h"

#include "Core/Application.h"
#include "Scene/AppScene.h"

#include "RHIImGuiLayer.h"
#include "Renderer/Renderer.h"

#include "Editor/Editor.h"


void EditorLayer::OnAttach()
{
	Log::GetLogger()->debug("EditorLayer::OnAttach");

	Application::Get()->SetLostGpuHandler([]() { Editor::OnLostGpu(); });
	Editor::Init(); // the renderer is initialized: the editor's scene can be made and handed to it

	// The editor's windows over the scene: built before the frame is drawn (OnImGuiRender below), recorded here, while the
	// renderer records the window's image
	Renderer::SetUserInterface([](RHI::CommandList* commandList) { RHIImGuiLayer::RenderDrawData(commandList); });
}

void EditorLayer::OnDetach()
{
	Renderer::SetUserInterface({});
	Editor::Shutdown();
}

// Before the frame is drawn (Application::Run updates the layers, then draws)
void EditorLayer::OnUpdate(Timestep ts)
{
	Editor::OnUpdate(Application::Get()->GetScene()->GetCamera(), ts.GetSeconds());
}

// After the update, before the frame is drawn: a change made in a panel is in this frame's picture
void EditorLayer::OnImGuiRender()
{
	Editor::OnImGuiRender();
}
