#include "EditorLayer.h"

#include "Core/Application.h"
#include "Scene/AppScene.h"

#include "RHIImGuiLayer.h"
#include "Renderer/Renderer.h"

#include "Editor/Editor.h"


void EditorLayer::OnAttach()
{
	Log::GetLogger()->debug("EditorLayer::OnAttach");

	Editor::Init(); // the renderer is initialized: the editor's scene can be made and handed to it

	// The editor's windows over the scene: built (Editor::OnImGuiRender) and recorded with ImGui's Vulkan backend while the
	// renderer records the window's image
	Renderer::SetUserInterface([](RHI::CommandList* commandList)
	{
		Editor::OnImGuiRender();
		RHIImGuiLayer::RenderDrawData(commandList);
	});
}

void EditorLayer::OnDetach()
{
	Renderer::SetUserInterface({});
	Editor::Shutdown();
}

// Before the frame is drawn (Application::Run updates the layers, then draws)
void EditorLayer::OnUpdate(H2M::Timestep ts)
{
	Editor::OnUpdate(Application::Get()->GetScene()->GetCamera(), ts.GetSeconds());
}
