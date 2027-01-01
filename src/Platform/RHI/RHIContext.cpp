#include "Platform/RHI/RHIContext.h"

#include "Core/Application.h"
#include "Core/EnginePaths.h"
#include "Core/Log.h"
#include "Core/Process.h"
#include "Core/Window.h"

#include "Game/GameSettings.h"

#include "Project/Project.h"

#include "Renderer/GpuSpeedTest.h"

#include "RHI/GpuSpeed.h"

#if defined(GRAPHICS_API_WEBGPU)
#include "RHI/WebGPU/WebGPURHI.h"
#endif
#if defined(GRAPHICS_API_D3D12)
#include "RHI/D3D12/D3D12RHI.h"
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>


static RHI::GraphicsAPI s_GraphicsAPI = RHI::GraphicsAPI::VULKAN;
static void (*s_NoDeviceHandler)() = nullptr;

// A game's own folder may not be writable: what it keeps goes where its log is (empty: not kept)
static std::string GetCacheFolder()
{
	if (Project::GetOpen() && Project::GetOpen()->Shipped)
	{
		return GameSettings::GetUserDataFolder(*Project::GetOpen());
	}
	return RESOURCES_DIR "/Cache";
}

static void SetGpuSpeedFile()
{
	const std::string folder = GetCacheFolder();
	RHI::SetGpuSpeedFile(folder.empty() ? std::string() : folder + "/GpuSpeeds.txt");
}

bool RHIContext::SelectGraphicsAPI(const ApplicationCommandLine& commandLine)
{
#if defined(GRAPHICS_API_D3D12)
	if (commandLine.NoD3D12)
	{
		RHI::D3D12::PretendMissing();
	}
#endif
	SetGpuSpeedFile();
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

static std::vector<RHI::GpuDescription> s_FoundGpus; // the last look's, for MeasureGpus: a look takes a tenth of a second

static GpuFound LookForGpu(RHI::GraphicsAPI api, std::string& reason)
{
	const std::vector<RHI::GpuDescription>& gpus = s_FoundGpus = RHI::FindGpus(api, reason);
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
	s_FoundGpus.clear(); // (the other API's)
	return found != GpuFound::None;
}

// The line MeasureThisGpu writes for MeasureGpus, and its exit codes
static constexpr const char* SpeedLine = "GPU-SPEED";
static constexpr int ExitNotMeasured = 5; // nothing is wrong with the GPU: a shader is missing, or it isn't there any more

void RHIContext::MeasureGpus()
{
	const ApplicationCommandLine& commandLine = Application::Get()->GetCommandLine();
	const std::vector<RHI::GpuDescription>& gpus = s_FoundGpus;
	std::vector<int> measured = RHI::FindGpusToMeasure(gpus, RHI::GetAskedGpu());
	if (commandLine.MeasureGpus)
	{
		measured.clear();
		for (int i = 0; i < (int)gpus.size(); i++)
		{
			if (gpus[i].Missing.empty()) // (the processor drawing too: to try this on a computer with one GPU)
			{
				measured.push_back(i);
			}
		}
	}
	for (int index : measured)
	{
		const RHI::GpuDescription& gpu = gpus[index];
		std::vector<std::string> arguments = { "--measure-this-gpu", "--no-validation", "--gpu", std::to_string(index + 1), "--rhi",
			s_GraphicsAPI == RHI::GraphicsAPI::WEBGPU ? "webgpu" : s_GraphicsAPI == RHI::GraphicsAPI::D3D12 ? "d3d12" : "vulkan" };
		if (s_GraphicsAPI == RHI::GraphicsAPI::WEBGPU)
		{
			arguments.insert(arguments.end(), { "--webgpu-api", gpu.API.find("D3D12") != std::string::npos ? "d3d12" : "vulkan" });
		}
		// The same game: its pack has the test's shaders (a finished game finds its pack by itself)
		if (!commandLine.PackPath.empty())
		{
			arguments.insert(arguments.end(), { "--pack", commandLine.PackPath });
		}
		if (!commandLine.ProjectPath.empty())
		{
			arguments.insert(arguments.end(), { "--project", commandLine.ProjectPath });
		}
		else if (!commandLine.ScenePath.empty())
		{
			arguments.insert(arguments.end(), { "--scene", commandLine.ScenePath });
		}
		const auto start = std::chrono::steady_clock::now();
		RHI::GpuSpeed speed;
		bool hasLine = false;
		std::string error;
		const int exitCode = Process::Run(Process::GetExecutablePath().u8string(), arguments, std::string(), [&](const std::string& line)
		{
			if (line.compare(0, std::string(SpeedLine).size(), SpeedLine) == 0)
			{
				hasLine = std::sscanf(line.c_str() + std::string(SpeedLine).size(), "%f %f", &speed.Speed, &speed.RayTracingSpeed) == 2;
			}
		}, error);
		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		if (hasLine)
		{
			Log::GetLogger()->info("GPU {0}, {1}: speed {2:.1f}, ray tracing {3:.1f} (an RTX 3070 Ti has 100), measured in {4:.1f} s", index + 1, gpu.Name,
				speed.Speed, speed.RayTracingSpeed, seconds);
		}
		else if (exitCode == ExitNotMeasured || exitCode == -1)
		{
			Log::GetLogger()->warn("GPU {0}, {1}: its speed wasn't measured{2}", index + 1, gpu.Name, error.empty() ? "" : " (" + error + ")");
			continue; // (tried again in the next run)
		}
		else
		{
			speed.Failed = true;
			Log::GetLogger()->warn("GPU {0}, {1}: the speed test failed on it after {2:.1f} s (exit code {3}); not tried again with this driver", index + 1, gpu.Name,
				seconds, exitCode);
		}
		RHI::KeepGpuSpeed(gpu, speed);
	}
}

int RHIContext::MeasureThisGpu()
{
	// A driver can hang: then this process ends all the same, and the game starts. (A first start can take seconds)
	std::thread([]()
	{
		std::this_thread::sleep_for(std::chrono::seconds(15));
		std::_Exit(3);
	}).detach();
	// To see what happens then: MORAVA_GPU_SPEED_TEST=crash or hang in the environment
	if (const char* test = std::getenv("MORAVA_GPU_SPEED_TEST"))
	{
		if (std::string(test) == "crash")
		{
			std::_Exit(4);
		}
		while (std::string(test) == "hang")
		{
			std::this_thread::sleep_for(std::chrono::seconds(1));
		}
	}

	WindowSpecification window("Morava GPU speed test", 320, 200);
	window.VSync = false;
	window.Hidden = true;
	Application::Get()->InitWindow(window);
	std::optional<RHI::GpuSpeed> speed;
	if (RHI::GetGpuChoice().AskedProblem.empty())
	{
		speed = RHI::GetDevice()->QueryFeatureSupport(RHI::Feature::TimerQueries) ? GpuSpeedTest::Measure() : RHI::GpuSpeed();
	}
	if (speed)
	{
		std::printf("\n%s %.3f %.3f\n", SpeedLine, speed->Speed, speed->RayTracingSpeed);
	}
	std::fflush(stdout);
	std::_Exit(speed ? 0 : ExitNotMeasured); // (at once: there is nothing to save)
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
#if defined(__ANDROID__)
	desc.Swapchain.PreRotation = true; // (Renderer::CompositePass turns the picture; ImGui, which can't, isn't on a phone)
#endif
	desc.FramesInFlight = (uint32_t)std::clamp(commandLine.FramesInFlight, 1, (int)RHI::MaxFramesInFlight);
	desc.EnableValidation = commandLine.Validation;
	desc.RecordLostWork = !commandLine.AfterLostGpu.empty(); // (it happened a moment ago: if it does again, the log says where)
	// (As Vulkan's validation layer: VulkanContext)
	desc.SkipValidation = !commandLine.Validation && (commandLine.NoValidation || (Project::GetOpen() && Project::GetOpen()->Shipped));
	const std::string cacheFolder = GetCacheFolder();
	desc.PipelineCacheFolder = cacheFolder.empty() ? std::string() : cacheFolder + "/Pipelines";
#if !defined(__ANDROID__)
	if (s_GraphicsAPI == RHI::GraphicsAPI::VULKAN)
	{
		desc.PipelineCacheFolder.clear(); // (a PC's drivers keep the compiled pipelines themselves; a phone's may not)
	}
#endif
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
