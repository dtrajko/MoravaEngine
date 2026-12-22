/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "EnvMapVulkanImGuiLayer.h"

#include "RHI/RHIDevice.h"

#include "Core/Application.h"
#include "Core/Log.h"

#include "imgui.h"
#include "ImGuizmo.h" // (after imgui.h: it uses its types)

#include <GLFW/glfw3.h>

#include <glm/glm.hpp>


// ImGui's backends for the graphics API (the layer's RHI::ImGuiRenderer, the platform's GLFW backend with it), as attached
// to the device
static RHI::ImGuiRenderer* GetRenderer()
{
	RHI::Device* device = RHI::GetDevice();
	return device ? device->GetImGuiRenderer() : nullptr;
}

EnvMapVulkanImGuiLayer::EnvMapVulkanImGuiLayer()
{
	Log::GetLogger()->info("EnvMapVulkanImGuiLayer created!");
}

EnvMapVulkanImGuiLayer::EnvMapVulkanImGuiLayer(const std::string& name)
{
	Log::GetLogger()->info("EnvMapVulkanImGuiLayer('{0}') created!", name);
}

EnvMapVulkanImGuiLayer::~EnvMapVulkanImGuiLayer()
{
	Log::GetLogger()->info("EnvMapVulkanImGuiLayer destroyed!");
	OnDetach();
}

void EnvMapVulkanImGuiLayer::OnAttach()
{
	// Setup Dear ImGui context
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;       // Enable Keyboard Controls
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;           // Enable Docking
	io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;         // Enable Multi-Viewport / Platform Windows

	// The platform's and the renderer's backends (ImGui draws in the window's back buffer, in the renderer's render pass
	// there: EnvMapVulkanRenderer::CompositePass)
	RHI::Device* device = RHI::GetDevice();
	m_Renderer = RHI::CreateImGuiRenderer(device);
	if (!m_Renderer || !m_Renderer->Init(Application::Get()->GetWindow()->GetHandle()))
	{
		Log::GetLogger()->error("EnvMapVulkanImGuiLayer: ImGui's backends not initialized");
	}
	else
	{
		device->SetImGuiRenderer(m_Renderer.get());
	}

	// Setup Dear ImGui style
	ImGui::StyleColorsDark();

	// When viewports are enabled we tweak WindowRounding/WindowBg so platform windows can look identical to regular ones.
	ImGuiStyle& style = ImGui::GetStyle();
	if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
	{
		style.WindowRounding = 0.0f;
		style.Colors[ImGuiCol_WindowBg].w = 1.0f;
	}
}

void EnvMapVulkanImGuiLayer::OnDetach()
{
	if (!ImGui::GetCurrentContext())
	{
		return; // (detached already)
	}
	if (RHI::Device* device = RHI::GetDevice(); device && device->GetImGuiRenderer() == m_Renderer.get())
	{
		device->SetImGuiRenderer(nullptr);
	}
	if (m_Renderer)
	{
		m_Renderer->Shutdown();
		m_Renderer = nullptr;
	}
	ImGui::DestroyContext();
}

void EnvMapVulkanImGuiLayer::Begin()
{
	ImGuiIO& io = ImGui::GetIO();

	float time = (float)glfwGetTime();
	io.DeltaTime = m_Time > 0.0f ? (time - m_Time) : (1.0f / 60.0f);
	m_Time = time;

	// ImGui hands queued input over one mouse change per frame, and measures a double-click by its frame clock:
	// a double-click (down, up, down) takes at least two frames to arrive. At a low frame rate (software rendering
	// in WSL) the default 0.30 s window is too short for that, and double-click to edit a drag field never works.
	// Allow three frames, up to one second; at normal frame rates it stays the default. The delayed single click
	// waits out a possible double-click, so it stays longer by the default 0.2 s (ImGui asserts it).
	io.MouseDoubleClickTime = glm::clamp(3.0f * io.DeltaTime, 0.30f, 1.0f);
	io.MouseSingleClickDelay = io.MouseDoubleClickTime + 0.20f;

	// Start the Dear ImGui frame
	if (RHI::ImGuiRenderer* renderer = GetRenderer())
	{
		renderer->NewFrame();
	}
	ImGui::NewFrame();
	// Required once per frame: without it ImGuizmo draws the gizmo but never registers hovering/dragging
	ImGuizmo::BeginFrame();
}

void EnvMapVulkanImGuiLayer::End()
{
	ImGuiIO& io = ImGui::GetIO();
	Application* app = Application::Get();
	io.DisplaySize = ImVec2(static_cast<float>(app->GetWindow()->GetWidth()), static_cast<float>(app->GetWindow()->GetHeight()));

	// Update and Render additional Platform Windows
	if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
	{
		GLFWwindow* backup_current_context = glfwGetCurrentContext();
		ImGui::UpdatePlatformWindows();
		ImGui::RenderPlatformWindowsDefault();
		glfwMakeContextCurrent(backup_current_context);
	}
}

void EnvMapVulkanImGuiLayer::RenderDrawData(RHI::CommandList* commandList)
{
	ImGui::Render();
	if (RHI::ImGuiRenderer* renderer = GetRenderer())
	{
		renderer->Render(commandList);
	}
}

void EnvMapVulkanImGuiLayer::OnUpdate(H2M::TimestepH2M ts)
{
}

void EnvMapVulkanImGuiLayer::OnEvent(H2M::EventH2M& event)
{
}

void EnvMapVulkanImGuiLayer::OnImGuiRender()
{
}
