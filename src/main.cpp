#include "main.h"

#include "EditorApplication.h"

#include "Assets/ModelCook.h"
#include "Assets/ModelImport.h"
#include "H2M/Core/LogH2M.h"
#include "Project/AssetRegistry.h"
#if defined(GRAPHICS_API_VULKAN)
#include "Assets/GameBuilder.h"
#include "Assets/PackBuilder.h"
#include "Assets/ShaderCompile.h"
#include "Assets/TextureCook.h"
#include "Editor/Editor.h"
#include "H2M/Platform/Vulkan/VulkanDeviceH2M.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"
#endif

#include <memory>


void SelectRendererAPI()
{
#if defined(SCENE_HAZEL_VULKAN) ||\
	defined(SCENE_ENV_MAP_VULKAN)
	H2M::RendererAPI_H2M::SetAPI(H2M::RendererAPITypeH2M::Vulkan);
#elif defined(SCENE_DX11) 
	H2M::RendererAPI_H2M::SetAPI(H2M::RendererAPITypeH2M::DX11);
#else
	H2M::RendererAPI_H2M::SetAPI(H2M::RendererAPITypeH2M::OpenGL);
#endif
}


int main(int argc, char** argv)
{
	Log::Init();
#if defined(GRAPHICS_API_VULKAN)
	Editor::InstallConsole(); // the editor (src/Editor) is in Vulkan builds only
#endif
	AssetRegistry::SetWritable(true); // the editor makes the sidecars of assets; a game only reads them
	H2M::LogH2M::Init(); // H2M_ERROR / H2M_CORE_ERROR and failed H2M asserts log through these loggers

	if (!Application::IsWorkingDirectoryValid())
	{
		return 1;
	}

	// What only the editor can do: a player reads what is cooked
	ModelCook::SetImporter(&ModelImport::Import);
#if defined(GRAPHICS_API_VULKAN)
	ShaderCompile::Install();

	const ApplicationCommandLine options = ApplicationCommandLine::Parse(argc, argv);
	if (!options.BuildPackProject.empty())
	{
		PackBuilder::Options packOptions;
		packOptions.OutputFolder = options.PackOutputFolder;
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
	Application::Get()->SetCommandLine(ApplicationCommandLine::Parse(argc, argv)); // the options: see ApplicationCommandLine::Parse
#if defined(GRAPHICS_API_VULKAN)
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
	if (Application::Get()->GetCommandLine().NoRayTracing)
	{
		H2M::VulkanPhysicalDeviceH2M::DisableRayTracing(); // before the window creates the Vulkan device
	}
	H2M::VulkanFrameSync::SetFramesInFlight((uint32_t)Application::Get()->GetCommandLine().FramesInFlight); // before the swapchain
#endif

	WindowSpecification window("Morava Engine", 1280, 720);
	// Vulkan presents without waiting for the display (mailbox or immediate): the editor shows how fast a frame really is
	window.VSync = H2M::RendererAPI_H2M::Current() != H2M::RendererAPITypeH2M::Vulkan;
	Application::Get()->InitWindow(window);

	Application::Get()->Run();

	return 0;
}
