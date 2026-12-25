#include "Platform/RHI/RHIContext.h"

#include "Core/Application.h"
#include "Core/EnginePaths.h"
#include "Core/Log.h"
#include "Core/Window.h"

#include "Game/GameSettings.h"

#include "Project/Project.h"

#if defined(GRAPHICS_API_WEBGPU)
#include "RHI/WebGPU/WebGPURHI.h"
#endif

#include <algorithm>
#include <cstdlib>


static RHI::GraphicsAPI s_GraphicsAPI = RHI::GraphicsAPI::VULKAN;
static void (*s_NoDeviceHandler)() = nullptr;

bool RHIContext::SelectGraphicsAPI(const ApplicationCommandLine& commandLine)
{
	if (commandLine.GraphicsAPI.empty() || commandLine.GraphicsAPI == "vulkan")
	{
		s_GraphicsAPI = RHI::GraphicsAPI::VULKAN;
		return true;
	}
#if defined(GRAPHICS_API_WEBGPU)
	if (commandLine.GraphicsAPI == "webgpu")
	{
		s_GraphicsAPI = RHI::GraphicsAPI::WEBGPU;
		RHI::WebGPU::SetNativeAPI(commandLine.WebGPUNativeAPI);
		RHI::WebGPU::SetPreferDirect3D12(Project::GetOpen() && Project::GetOpen()->Shipped);
		return true;
	}
	const char* available = "vulkan or webgpu";
#else
	const char* available = "vulkan (webgpu: a build with MORAVA_WEBGPU)";
#endif
	Log::GetLogger()->error("Command line: --rhi '{0}': this build has {1}", commandLine.GraphicsAPI, available);
	return false;
}

RHI::GraphicsAPI RHIContext::GetGraphicsAPI()
{
	return s_GraphicsAPI;
}

void RHIContext::SetNoDeviceHandler(void (*handler)())
{
	s_NoDeviceHandler = handler;
}

static RHI::Swapchain* GetSwapchain()
{
	return RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr;
}

RHIContext::~RHIContext()
{
	// Every RHI resource released so far is freed (the GPU waited for); one released after it is left to the process's end
	RHI::DestroyDevice(RHI::GetDevice());
}

void RHIContext::Init()
{
	CreateDevice();
}

void RHIContext::CreateDevice()
{
	const ApplicationCommandLine& commandLine = Application::Get()->GetCommandLine();
	RHI::DeviceDesc desc;
	desc.GraphicsAPI = s_GraphicsAPI;
	desc.WindowHandle = m_Window->GetHandle();
	desc.Swapchain.BackBufferWidth = m_Window->GetWidth();
	desc.Swapchain.BackBufferHeight = m_Window->GetHeight();
	desc.Swapchain.VSyncEnabled = m_Window->IsVSync();
	desc.FramesInFlight = (uint32_t)std::clamp(commandLine.FramesInFlight, 1, (int)RHI::MaxFramesInFlight);
	desc.EnableValidation = commandLine.Validation;
	// (As Vulkan's validation layer: VulkanContext)
	desc.SkipValidation = !commandLine.Validation && (commandLine.NoValidation || (Project::GetOpen() && Project::GetOpen()->Shipped));
	desc.EnableRayTracing = !commandLine.NoRayTracing;
	desc.PipelineCacheFolder = RESOURCES_DIR "/Cache/Pipelines";
	if (Project::GetOpen() && Project::GetOpen()->Shipped)
	{
		// A game's own folder may not be writable: its caches go where its log is (empty: not kept)
		const std::string folder = GameSettings::GetUserDataFolder(*Project::GetOpen());
		desc.PipelineCacheFolder = folder.empty() ? std::string() : folder + "/Pipelines";
	}
	if (!RHI::CreateDevice(desc))
	{
		Log::GetLogger()->critical("No graphics device for the window: the application ends");
		if (s_NoDeviceHandler)
		{
			s_NoDeviceHandler();
		}
		std::exit(EXIT_FAILURE);
	}
}

void RHIContext::OnResize(uint32_t width, uint32_t height)
{
	// The window resize event can arrive in the middle of a frame (the driver may dispatch window messages
	// during present), after an image was acquired from the current swapchain. Recreating the swapchain
	// then makes this frame submit to an image that was never acquired, so recreate it before the next acquire.
	m_ResizePending = true;
	m_PendingWidth = width;
	m_PendingHeight = height;
}

void RHIContext::BeginFrame()
{
	RHI::Swapchain* swapchain = GetSwapchain();
	if (!swapchain)
	{
		return;
	}
	if (m_ResizePending)
	{
		m_ResizePending = false;
		swapchain->ResizeSwapchain(m_PendingWidth, m_PendingHeight);
	}
	swapchain->BeginFrame();
}

void RHIContext::SwapBuffers()
{
	if (RHI::Swapchain* swapchain = GetSwapchain())
	{
		swapchain->Present();
	}
}
