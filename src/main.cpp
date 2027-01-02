#include "main.h"

#include "EditorApplication.h"

#include "Assets/ModelCook.h"
#include "Assets/ModelImport.h"
#include "Project/AssetRegistry.h"
#if defined(GRAPHICS_API_VULKAN)
#include "Assets/GameBuilder.h"
#include "Assets/PackBuilder.h"
#include "Assets/ShaderCompile.h"
#include "Assets/TextureCook.h"
#include "Editor/Editor.h"
#include "Editor/D3D12Tests.h"
#include "Editor/WebGPUTests.h"
#include "Platform/RHI/RHIContext.h"
#include "Platform/Vulkan/VulkanDevice.h"
#include "Platform/Vulkan/VulkanFrameSync.h"
#include "RHI/GpuChoice.h"
#include "RHI/GpuFeatures.h"
#include "RHI/Vulkan/VulkanSupport.h"
#include "RHI/Vulkan/VulkanTarget.h"
#endif

#include <memory>


void SelectRendererAPI()
{
#if defined(SCENE_ENV_MAP_VULKAN)
	RendererAPI::SetAPI(RendererAPIType::Vulkan);
#elif defined(SCENE_DX11) 
	RendererAPI::SetAPI(RendererAPIType::DX11);
#else
	RendererAPI::SetAPI(RendererAPIType::OpenGL);
#endif
}


int main(int argc, char** argv)
{
	Log::Init();
#if defined(GRAPHICS_API_VULKAN)
	Editor::InstallConsole(); // the editor (src/Editor) is in Vulkan builds only
#endif
	AssetRegistry::SetWritable(true); // the editor makes the sidecars of assets; a game only reads them

	if (!Application::IsWorkingDirectoryValid())
	{
		return 1;
	}

	// What only the editor can do: a player reads what is cooked
	ModelCook::SetImporter(&ModelImport::Import);
#if defined(GRAPHICS_API_VULKAN)
	ShaderCompile::Install();

	const ApplicationCommandLine options = ApplicationCommandLine::Parse(argc, argv);
	RHI::SetAskedGpu(options.Gpu); // (the tests' too)
	RHI::SwitchOffFeatures(options.Without);
	if (options.Basic)
	{
		RHI::UseBasicLevel("--basic");
	}
	if (WebGPUTests::IsAsked(options))
	{
		return WebGPUTests::Run(options);
	}
	if (D3D12Tests::IsAsked(options))
	{
		return D3D12Tests::Run(options);
	}
	if (!options.BuildPackProject.empty())
	{
		PackBuilder::Options packOptions;
		packOptions.OutputFolder = options.PackOutputFolder;
		packOptions.ForAndroid = options.PackPlatform == "android";
		if (!options.PackPlatform.empty() && !packOptions.ForAndroid)
		{
			spdlog::error("--pack-platform: '{0}' isn't a platform with a pack of its own (there is android; the desktop's need no option)", options.PackPlatform);
			return 1;
		}
		const int exitCode = PackBuilder::Run(options.BuildPackProject, packOptions);
		TextureCook::Shutdown();
		return exitCode;
	}
	if (!options.BuildGameProject.empty())
	{
		spdlog::set_pattern("[%l] %v"); // File > Build Game reads each line's level
		const int exitCode = GameBuilder::Run(options.BuildGameProject, options.BuildGameOutput, options.BuildGamePlatform);
		TextureCook::Shutdown();
		return exitCode;
	}
#endif

	SelectRendererAPI();

	Application::Get()->SetClient(std::make_unique<EditorApplication>());
	ApplicationCommandLine commandLine = ApplicationCommandLine::Parse(argc, argv); // the options: see ApplicationCommandLine::Parse
	if (!commandLine.ScriptLibrary.empty())
	{
		Log::GetLogger()->warn("Command line: --script-library is the player's: the editor loads the scripts it builds (ignored)");
		commandLine.ScriptLibrary.clear();
	}
	Application::Get()->SetCommandLine(commandLine);
#if defined(GRAPHICS_API_VULKAN)
	if (!RHIContext::SelectGraphicsAPI(options)) // --rhi
	{
		return 1;
	}
	if (options.NoVulkan)
	{
		VulkanSupport::PretendMissing();
	}
	if (!options.VulkanVersion.empty() && !VulkanTarget::SetHighest(options.VulkanVersion))
	{
		Log::GetLogger()->warn("Command line: --vulkan takes 1.1, 1.1-bare or 1.2, got '{0}' (ignored)", options.VulkanVersion);
	}
	if (options.ListGpus)
	{
		RHIContext::ListGpus();
		return 0;
	}
	std::string reason;
	if (RendererAPI::Current() == RendererAPIType::Vulkan && !RHIContext::FindGpu(options.GraphicsAPI.empty(), reason))
	{
		Log::GetLogger()->critical("The editor can't start: {0}", reason);
		return 1;
	}
	if (RendererAPI::Current() == RendererAPIType::Vulkan)
	{
		if (options.MeasureThisGpu)
		{
			return RHIContext::MeasureThisGpu();
		}
		RHIContext::MeasureGpus();
	}
	// View > Vulkan Validation off: as --no-validation (the command line's --validation or --no-validation wins)
	if (!Editor::ReadValidationSetting())
	{
		ApplicationCommandLine commandLine = Application::Get()->GetCommandLine();
		if (!commandLine.Validation)
		{
			commandLine.NoValidation = true;
			Application::Get()->SetCommandLine(commandLine);
		}
	}
	VulkanFrameSync::SetFramesInFlight((uint32_t)Application::Get()->GetCommandLine().FramesInFlight); // before the swapchain
#endif

	WindowSpecification window("Morava Engine", 1280, 720);
	// Vulkan presents without waiting for the display (mailbox or immediate): the editor shows how fast a frame really is
	window.VSync = RendererAPI::Current() != RendererAPIType::Vulkan;
	Application::Get()->InitWindow(window);

	Application::Get()->Run();

	return 0;
}
