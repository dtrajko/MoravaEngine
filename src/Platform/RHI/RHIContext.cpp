#include "Platform/RHI/RHIContext.h"

#include "Core/Application.h"
#include "Core/EnginePaths.h"
#include "Core/Log.h"
#include "Core/Window.h"

#include "Game/GameSettings.h"

#include "Project/Project.h"

#include "RHI/GpuChoice.h"

#if defined(GRAPHICS_API_WEBGPU)
#include "RHI/WebGPU/WebGPURHI.h"
#endif
#if defined(GRAPHICS_API_D3D12)
#include "RHI/D3D12/D3D12RHI.h"
#endif

#include <algorithm>
#include <cstdlib>


static RHI::GraphicsAPI s_GraphicsAPI = RHI::GraphicsAPI::VULKAN;
static void (*s_NoDeviceHandler)() = nullptr;

bool RHIContext::SelectGraphicsAPI(const ApplicationCommandLine& commandLine)
{
#if defined(GRAPHICS_API_D3D12)
	if (commandLine.NoD3D12)
	{
		RHI::D3D12::PretendMissing();
	}
#endif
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
	const char* webgpu = ", webgpu";
#else
	const char* webgpu = " (webgpu: a build with MORAVA_WEBGPU)";
#endif
#if defined(GRAPHICS_API_D3D12)
	if (commandLine.GraphicsAPI == "d3d12")
	{
		s_GraphicsAPI = RHI::GraphicsAPI::D3D12;
		return true;
	}
	const char* d3d12 = ", d3d12";
#else
	const char* d3d12 = " (d3d12: a build with MORAVA_D3D12)";
#endif
	Log::GetLogger()->error("Command line: --rhi '{0}': this build has vulkan{1}{2}", commandLine.GraphicsAPI, webgpu, d3d12);
	return false;
}

RHI::GraphicsAPI RHIContext::GetGraphicsAPI()
{
	return s_GraphicsAPI;
}

static const char* GetAPIName(RHI::GraphicsAPI api)
{
	return api == RHI::GraphicsAPI::WEBGPU ? "WebGPU" : api == RHI::GraphicsAPI::D3D12 ? "DirectX 12" : "Vulkan";
}

enum class GpuFound
{
	None,
	Software, // only the processor draws: far too slow for a game, but it runs (the CI)
	Yes,
};

static GpuFound LookForGpu(RHI::GraphicsAPI api, std::string& reason)
{
	const std::vector<RHI::GpuDescription> gpus = RHI::FindGpus(api, reason);
	const int best = RHI::ChooseGpu(gpus, std::string()).Index;
	return best < 0 ? GpuFound::None : gpus[best].Kind == RHI::GpuKind::Software ? GpuFound::Software : GpuFound::Yes;
}

bool RHIContext::FindGpu(bool mayChange, std::string& reason)
{
	const GpuFound found = LookForGpu(s_GraphicsAPI, reason);
	if (found == GpuFound::Yes || !mayChange)
	{
		return found != GpuFound::None;
	}
	const RHI::GraphicsAPI other = s_GraphicsAPI == RHI::GraphicsAPI::VULKAN ? RHI::GraphicsAPI::WEBGPU : RHI::GraphicsAPI::VULKAN;
#if defined(GRAPHICS_API_WEBGPU)
	if (other == RHI::GraphicsAPI::WEBGPU)
	{
		RHI::WebGPU::SetPreferDirect3D12(true); // (without a GPU for Vulkan, Vulkan is no use to WebGPU either)
	}
#endif
	std::string otherReason;
	if (LookForGpu(other, otherReason) > found)
	{
		Log::GetLogger()->warn("{0}: no GPU for it, going on with {1}. {2}", GetAPIName(s_GraphicsAPI), GetAPIName(other),
			found == GpuFound::Software ? "Only the processor could draw." : reason);
		s_GraphicsAPI = other;
		return true;
	}
	return found != GpuFound::None;
}

void RHIContext::ListGpus()
{
	std::string reason;
	const std::vector<RHI::GpuDescription> gpus = RHI::FindGpus(RHI::GraphicsAPI::VULKAN, reason);
	Log::GetLogger()->info("GPUs for Vulkan:{0}", gpus.empty() ? " " + reason : std::string());
	RHI::LogGpus(gpus, RHI::ChooseGpu(gpus, RHI::GetAskedGpu()));
#if defined(GRAPHICS_API_WEBGPU)
	for (const char* api : { "vulkan", "d3d12" })
	{
		RHI::WebGPU::SetNativeAPI(api);
		const std::vector<RHI::GpuDescription> webgpu = RHI::FindGpus(RHI::GraphicsAPI::WEBGPU, reason);
		Log::GetLogger()->info("GPUs for WebGPU on {0}:", api);
		RHI::LogGpus(webgpu, RHI::ChooseGpu(webgpu, RHI::GetAskedGpu()));
	}
#endif
#if defined(GRAPHICS_API_D3D12)
	const std::vector<RHI::GpuDescription> d3d12 = RHI::FindGpus(RHI::GraphicsAPI::D3D12, reason);
	Log::GetLogger()->info("GPUs for DirectX 12:{0}", d3d12.empty() ? " " + reason : std::string());
	RHI::LogGpus(d3d12, RHI::ChooseGpu(d3d12, RHI::GetAskedGpu()));
#endif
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
