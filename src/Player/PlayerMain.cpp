// MoravaPlayer: runs a game on MoravaCore alone, without the editor and without ImGui
// (docs/engine/Game_Engine_Runtime_Guide.html, Phase 1): MoravaPlayer --project <file.mproject> plays the project's start
// scene in the project's window; MoravaPlayer --scene <file.mscene> plays a scene (see PlayerLayer).

#include "PlayerMain.h"

#include "PlayerApplication.h"
#include "PlayerProduct.h"

#include "Assets/AssetFiles.h"
#include "Core/AppFiles.h"
#include "Core/Application.h"
#include "Core/FrameLimiter.h"
#include "Core/Log.h"

#include "Game/GameSettings.h"

#include "Platform/RHI/RHIContext.h"
#include "Platform/Vulkan/VulkanDevice.h"
#include "Platform/Vulkan/VulkanFrameSync.h"
#include "Renderer/Resources/RendererAPI.h"

#include "Project/Project.h"

#include "RHI/GpuFeatures.h"
#include "RHI/Vulkan/VulkanSupport.h"
#include "RHI/Vulkan/VulkanTarget.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>


#if !defined(__ANDROID__) // (an app's start: Platform/Android/AndroidMain.cpp)
int main(int argc, char** argv)
{
	Log::Init();
	return RunPlayer(argc, argv);
}
#endif

int RunPlayer(int argc, char** argv)
{
	// The game's pack: named, or when nothing else is named Game.mpak beside the executable (in a macOS app: in its Resources),
	// or else in the current folder. A game beside its pack works in that folder, so a shortcut or another folder it is started
	// from doesn't matter
	const ApplicationCommandLine commandLine = ApplicationCommandLine::Parse(argc, argv);
	const bool startedAsGame = commandLine.PackPath.empty() && commandLine.ProjectPath.empty() && commandLine.ScenePath.empty();
	PlayerProduct::SetMessagesShown(startedAsGame && commandLine.ExitAfterSeconds <= 0.0f && !commandLine.MeasureThisGpu);
	std::string packPath = commandLine.PackPath;
	if (packPath.empty() && commandLine.ProjectPath.empty())
	{
		std::error_code error;
		packPath = AppFiles::FindInstalledPack(AssetFiles::DefaultPackName);
		if (packPath.empty() && commandLine.ScenePath.empty() && std::filesystem::is_regular_file(AssetFiles::DefaultPackName, error))
		{
			packPath = AssetFiles::DefaultPackName;
		}
	}
	if (!packPath.empty())
	{
		std::string error;
		if (!AssetFiles::MountPack(packPath, error))
		{
			PlayerProduct::ShowFatalMessage("The game's data file can't be read (" + error + "). Please install the game again.\n\n" + packPath);
			return 1;
		}
	}
	else if (startedAsGame)
	{
		Log::GetLogger()->info("To play something else than a built game: --project <file.mproject> or --scene <file.mscene>");
		PlayerProduct::ShowFatalMessage(std::string("The game's data file (") + AssetFiles::DefaultPackName + ") is missing. Please install the game again.");
		return 1;
	}
	else if (!Application::IsWorkingDirectoryValid())
	{
		return 1;
	}

	RendererAPI::SetAPI(RendererAPIType::Vulkan);

	Application::Get()->SetClient(std::make_unique<PlayerApplication>());
	Application::Get()->SetCommandLine(commandLine); // the options: see ApplicationCommandLine::Parse
	RHI::SwitchOffFeatures(commandLine.Without); // before the window creates the device
	if (commandLine.Basic)
	{
		RHI::UseBasicLevel("--basic");
	}
	if (commandLine.NoBasic)
	{
		RHI::KeepNormalLevel();
	}
	if (commandLine.NoVulkan)
	{
		VulkanSupport::PretendMissing();
	}
	if (!commandLine.VulkanVersion.empty() && !VulkanTarget::SetHighest(commandLine.VulkanVersion))
	{
		Log::GetLogger()->warn("Command line: --vulkan takes 1.1, 1.1-bare or 1.2, got '{0}' (ignored)", commandLine.VulkanVersion);
	}
	RHI::SetAskedGpu(commandLine.Gpu); // (without --gpu: the player's, below)
	VulkanFrameSync::SetFramesInFlight((uint32_t)Application::Get()->GetCommandLine().FramesInFlight); // before the swapchain
	FrameLimiter::ForceOnBattery(commandLine.OnBattery);

	// The project's window; without a project (a scene alone, as in tests) a window that presents without waiting for the
	// display, as the editor's
	WindowSpecification window("Morava Player", 1280, 720);
	window.VSync = false;
	std::string graphicsAPI = commandLine.GraphicsAPI; // --rhi, else a packed game's own (Build Game)
	const std::string& projectPath = Application::Get()->GetCommandLine().ProjectPath;
	if (AssetFiles::IsPackMounted() || !projectPath.empty())
	{
		Project project;
		std::string error;
		if (!(AssetFiles::IsPackMounted() ? Project::LoadFromPack(project, error) : Project::Load(projectPath, project, error)))
		{
			PlayerProduct::ShowFatalMessage("The game's project could not be opened (" + error + "). Please install the game again.");
			return 1;
		}
		Project::SetOpen(project);
		PlayerProduct::SetProject(project);
		if (graphicsAPI.empty() && AssetFiles::IsPackMounted())
		{
			graphicsAPI = project.Build.GetFirstAPI();
		}
		if (project.Shipped && !commandLine.MeasureThisGpu) // (the log file is the game's that waits for this one)
		{
			PlayerProduct::StartLogFile(project, commandLine.Verbose);
			PlayerProduct::InstallCrashHandler(project);
			PlayerProduct::StopOnDamagedFiles();
		}
		// The project's window, as the player last chose it (11.4: the settings in the user's folder)
		const PlayerSettings player = GameSettings::ReadPlayerSettings(GameSettings::GetUserFile(project, GameSettings::SettingsFile));
		// A developer's pack older than its project (a scene, a model or the scripts changed since it was built): the game runs as
		// the pack has it, not as the editor shows it. Said in the log and in the window's title
		std::string title = project.GetWindowTitle();
		if (AssetFiles::IsPackMounted() && !project.Shipped)
		{
			const std::vector<std::string> changed = AssetFiles::FindChangedPackSources();
			if (!changed.empty())
			{
				constexpr size_t Named = 10;
				Log::GetLogger()->warn("The pack '{0}' is older than its project: {1} file(s) changed since it was built. Build it again "
					"(MoravaEngine --build-pack <file.mproject>)", AssetFiles::GetPackFile(), changed.size());
				for (size_t i = 0; i < changed.size() && i < Named; i++)
				{
					Log::GetLogger()->warn("  changed: {0}", changed[i]);
				}
				if (changed.size() > Named)
				{
					Log::GetLogger()->warn("  and {0} more", changed.size() - Named);
				}
				title += " (the pack is out of date: " + std::to_string(changed.size()) + " file(s) changed)";
			}
		}
		window = WindowSpecification(title, project.Window.Width, project.Window.Height);
		window.Fullscreen = player.Fullscreen.value_or(project.Window.Fullscreen);
		if (commandLine.Gpu.empty())
		{
			// The player's own choice wins over every measurement
			RHI::SetAskedGpu(player.Gpu.value_or(""));
		}
		window.VSync = !commandLine.NoVSync && player.VSync.value_or(project.Window.VSync);
		// The frame rate limits (FrameLimiter): the player's, else the project's; --fps-limit for this run
		FrameLimiter::SetLimit(commandLine.FrameRateLimit >= 0 ? commandLine.FrameRateLimit : player.FrameRateLimit.value_or(project.Window.GetFrameRateLimit()));
		FrameLimiter::SetBatteryLimit(player.BatteryFrameRateLimit.value_or(project.Window.BatteryFrameRateLimit));
		if (player.Resolution)
		{
			window.FullscreenWidth = player.Resolution->Width;
			window.FullscreenHeight = player.Resolution->Height;
			if (!window.Fullscreen)
			{
				// A window of that size (PlayerLayer fits it to the monitor and centers it)
				window.Width = player.Resolution->Width;
				window.Height = player.Resolution->Height;
			}
		}
	}
	// (frame, gpu and gpu-restart: once the game runs, PlayerLayer)
	if (!commandLine.CrashTest.empty() && commandLine.CrashTest != "frame" && commandLine.CrashTest != "gpu" && commandLine.CrashTest != "gpu-restart")
	{
		PlayerProduct::Crash(commandLine.CrashTest);
	}

	ApplicationCommandLine options = commandLine;
	options.GraphicsAPI = graphicsAPI;
	if (!RHIContext::SelectGraphicsAPI(options))
	{
		PlayerProduct::ShowFatalMessage("This game can't start with the graphics API '" + graphicsAPI + "'. Please install the game again.");
		return 1;
	}
	// A pack has Vulkan's shaders, and those of one more API if it was built for that (PackBuilder)
	if (AssetFiles::IsPackMounted())
	{
		const ProjectBuild& build = Project::GetOpen()->Build;
		const RHI::GraphicsAPI api = RHIContext::GetGraphicsAPI();
		if ((api == RHI::GraphicsAPI::WEBGPU && !build.UsesWebGPU()) || (api == RHI::GraphicsAPI::D3D12 && !build.UsesD3D12()))
		{
			PlayerProduct::ShowFatalMessage("--rhi " + graphicsAPI + ": this game was built for " + build.GetGraphicsAPIName() + ". Build it with " +
				(api == RHI::GraphicsAPI::D3D12 ? "DirectX 12" : "WebGPU") + " as its Graphics API (Build Game), or run it without the option.");
			return 1;
		}
	}

	if (commandLine.ListGpus)
	{
		RHIContext::ListGpus();
		return 0;
	}
	// Before a window: a machine that can't run the renderer is told so. A pack with both APIs' shaders goes on with the other
	// API, unless --rhi asked for this one
	std::string reason;
	const bool hasBothAPIs = !AssetFiles::IsPackMounted() || Project::GetOpen()->Build.UsesWebGPU() || Project::GetOpen()->Build.UsesD3D12();
	if (!RHIContext::FindGpu(commandLine.GraphicsAPI.empty() && hasBothAPIs, reason))
	{
		PlayerProduct::ShowFatalMessage(reason + "\n\nInstalling the latest driver for the graphics card may help.");
		return 1;
	}
	if (commandLine.MeasureThisGpu)
	{
		return RHIContext::MeasureThisGpu();
	}
	RHIContext::MeasureGpus();

	RHIContext::SetNoDeviceHandler([]()
	{
		PlayerProduct::ShowFatalMessage("This computer has no graphics card that can run this game.\n\nInstalling the latest driver for the graphics card may help.");
	});
	Application::Get()->InitWindow(window);

	Application::Get()->Run();
	if (Application::Get()->GetExitCode() == Application::LostGpuExitCode)
	{
		// (Everything is saved and the GPU is free: the next run may start)
		PlayerProduct::RestartAfterLostGpu(std::vector<std::string>(argv + 1, argv + argc));
	}

	PlayerProduct::FlushLog();
	return Application::Get()->GetExitCode();
}
