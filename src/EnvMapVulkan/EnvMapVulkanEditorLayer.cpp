#include "EnvMapVulkanEditorLayer.h"

#include "Core/Application.h"
#include "Scene/AppScene.h"

#include "EnvMapVulkanImGuiLayer.h"
#include "EnvMapVulkanRenderer.h"

#include "Editor/Editor.h"


void EnvMapVulkanEditorLayer::OnAttach()
{
	Log::GetLogger()->debug("EnvMapVulkanEditorLayer::OnAttach");

	Editor::Init(); // the renderer is initialized: the editor's scene can be made and handed to it

	// The editor's windows over the scene: built (Editor::OnImGuiRender) and recorded with ImGui's Vulkan backend while the
	// renderer records the window's image
	EnvMapVulkanRenderer::SetUserInterface([](RHI::CommandList* commandList)
	{
		Editor::OnImGuiRender();
		EnvMapVulkanImGuiLayer::RenderDrawData(commandList);
	});
}

void EnvMapVulkanEditorLayer::OnDetach()
{
	EnvMapVulkanRenderer::SetUserInterface({});
	Editor::Shutdown();
}

// Before the frame is drawn (Application::Run updates the layers, then draws)
void EnvMapVulkanEditorLayer::OnUpdate(H2M::TimestepH2M ts)
{
	Editor::OnUpdate(Application::Get()->GetScene()->GetCamera(), ts.GetSeconds());
}
