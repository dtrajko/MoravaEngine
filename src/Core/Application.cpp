#include "Core/Application.h"
#include "Core/EnginePaths.h"

#include "Core/Base.h"
#include "ImGui/ImGuiLayer.h"
#if defined(GRAPHICS_API_VULKAN)
#include "Platform/Vulkan/VulkanFrameSync.h"
#include "RHI/DeviceLost.h"
#include "RHI/GpuHealth.h"
#include "RHI/GpuMemory.h"
#include "RHI/RHIDevice.h"
#endif
#include "Renderer/Resources/RendererAPI.h"
#include "Renderer/Resources/RenderServices.h"

#include "Core/CpuStats.h"
#include "Core/FailureLog.h"
#include "Core/FrameLimiter.h"
#include "Core/FileDialogs.h"
#include "Core/ResourceManager.h"
#include "Core/Timer.h"
#include "Material/MaterialLibraryLegacy.h"
#include "Core/Util.h"
#include "Audio/AudioEngine.h"
#include "Physics/PhysicsWorld.h"
#include "Scripting/ScriptHost.h"
#include "Legacy/Renderer/RendererBasic.h"
#include "Scene/AppScene.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <thread>
#include <vector>


Application* Application::s_Instance = nullptr;

Application::Application()
{
}

Application* Application::Create(const ApplicationSpecification& specification, std::string projectPath)
{
	Application::Get()->m_Specification = specification;
	Application::Get()->m_ProjectPath = projectPath;

	Application::Get()->InitWindow(WindowSpecification{});

	return Application::Get();
}

Application* Application::Get()
{
	if (s_Instance == nullptr)
	{
		s_Instance = new Application();
		s_Instance->m_Window = nullptr;
		s_Instance->m_Scene = nullptr;
		s_Instance->m_Renderer = nullptr;
	}

	return s_Instance;
}

// Command line options:
//   --project <file>        open this project at startup (a .mproject file), and its start scene unless --scene names one
//                           (the player: the project's start scene, in the project's window). Or just the project's name,
//                           for one in the repository's Projects folder: --project Racing is Projects/Racing/Racing.mproject
//   --scene <file>          open this scene at startup (EditorAppScene: an .mscene file, e.g. Scenes/Old_Stove_Corner.mscene).
//                           Or just its name: with --project, from the project's Scenes folder (--project Racing --scene
//                           TestTrack is Projects/Racing/Scenes/TestTrack.mscene), without it from the repository's Scenes
//                           folder (--scene Old_Stove_Corner). See ResolveProjectName and ResolveSceneName
//   --exit-after <seconds>  close the application after this time in the main loop
//   --debug-view <number>   start with this debug view (EditorAppScene: the entry of the Environment panel's Debug View
//                           list, 0 = Off, e.g. 8 = Probe Irradiance Only, 10 = Ambient Occlusion)
//   --background            for test runs while someone works on the computer: the window opens behind all others and never
//                           takes the focus, the mouse isn't captured, no sound, no fullscreen; a failed check of a Debug
//                           build goes to the log and ends the program (FailureLog)
//   --wireframe             the editor starts with every model's wireframe (the Environment panel's Wireframe: All)
//   --model-lod <n>         the editor draws every model with levels of detail at level n (0 to 3, a model with fewer at its
//                           last; the Renderer Stats panel's Model LOD), to look at a level up close
//   --show-model-lod        the editor starts with Show Model LOD: the models at a lower level of detail in a plain color
//   --camera x,y,z,pitch,yaw  the editor's view of the scene opened at startup from this place (meters), turned so (degrees,
//                           as the scene's EditorCamera Rotation; pitch up from level): photos of a place in test runs, in Edit
//   --clean-view            the editor's viewport without its overlays (the nav mesh, the scripts' drawings, the light and
//                           sound icons, the colliders): the scene as the game shows it, for photos
//   --no-occlusion-culling  what is hidden behind walls is drawn too (the Renderer Stats panel's Occlusion Culling off): to
//                           compare the frame rates and the pictures, or if something visible is missing
//   --without <feature>[,<feature>]   as on a GPU without these optional features, to see and check what replaces them: ray-tracing,
//                           texture-compression, astc-textures, read-write-textures, float32-filter, depth-clamp, wireframe, wide-lines, timers,
//                           statistics, or all (src/RHI/GpuFeatures.cpp has the table)
//   --no-ray-tracing        the same as --without ray-tracing
//   --basic                 the renderer's Basic level, as on a GPU that allows 16 textures in a shader and has no cube map arrays: no
//                           ambient occlusion, no reflections but the environment's, no caustics, no shadows of point lights and
//                           tinted glass, no ray tracing (src/RHI/GpuFeatures.h). With WebGPU: its guaranteed limits only
//   --no-basic              the normal level on a phone too, which draws at the Basic one unless its GPU is very fast
//   --gpu <number or name>  the GPU that draws, by its number in --list-gpus or a part of its name (default: the player's
//                           choice in the settings, else the best one that can run the engine)
//   --list-gpus             the computer's GPUs with what each can do and which one would be used, in the log; nothing starts
//   --measure-gpus          measures the speed of every GPU now, each in a hidden run of this program (RHI/GpuSpeed.h; else only
//                           with two or more GPUs, once for each driver)
//   --after-lost-gpu <scene>   what a game starts itself with when the driver had stopped the GPU and the player wants to go on: in this
//                           scene, else as if started by a click (RHI/DeviceLost.h)
//   --gpu-memory            what is in the GPU's memory when the program ends, the largest first, in the log (RHI/GpuMemory.h)
//   --texture-detail full|reduced|swap   material maps whole, or without their largest levels as at Low, whatever the quality
//                           level; swap: the editor changes between the two every two seconds, to test reading them again
//   --slow-gpu <factor>[:<seconds>]   the automatic render scale takes the GPU for this many times slower than it is, to see it work
//                           on a fast one; with seconds: slow and as it is in turn, that long each (Renderer/AutoRenderScale.h)
//   --no-vulkan             as on a computer without Vulkan: the engine goes on with WebGPU where it can (to test that)
//   --vulkan 1.1|1.1-bare   the renderer as on a phone with this Vulkan version: no ray tracing; bare: also without the extensions
//                           for timeline semaphores and query resets, as on an old one (RHI/Vulkan/VulkanTarget.h)
//   --lose-window <seconds> after each such time the application is paused and its window has nothing to draw into for a second,
//                           as when an app leaves a phone's screen and comes back (Vulkan only)
//   --pause-app <seconds>   the same with the window staying: paused for a second, as when a call comes in over the app
//   --no-d3d12              as on a computer without a GPU for DirectX 12: a game built for it goes on with Vulkan
//   --rhi vulkan|webgpu|d3d12   the graphics API of the editor or the player: Vulkan (default), DirectX 12 (a build with
//                           MORAVA_D3D12), or WebGPU (Dawn; a build with MORAVA_WEBGPU), which has no ray tracing. A finished
//                           game's default is its project's Build setting; it has the shaders of that API and Vulkan's
//   --webgpu-api vulkan|d3d12   what WebGPU itself runs on (default: Vulkan, or what the computer has; a finished game tries
//                           Direct3D 12 first)
//   --webgpu-test vulkan|d3d12   the editor runs the RHI's self-test on its WebGPU backend, which uses this API, and
//                           exits without a window: 0 passed, 1 failed (a build with MORAVA_WEBGPU)
//   --webgpu-shaders vulkan|d3d12   the same for the shaders: each made into WGSL and given to WebGPU
//   --webgpu-resources vulkan|d3d12   the same for the renderer's resources (textures, buffers, framebuffers, materials)
//   --d3d12-test            the editor runs the RHI's self-test on its DirectX 12 backend and exits without a window: 0 passed,
//                           1 failed (a build with MORAVA_D3D12; --validation: checked by DirectX 12's debug layer)
//   --d3d12-shaders         the same for the shaders: each made into DXIL, and its stages into a pipeline
//   --d3d12-resources       the same for the renderer's resources (textures, buffers, framebuffers, materials)
//   --webgpu-window vulkan|d3d12   the engine's sky drawn into a window by WebGPU, until Escape or --exit-after
//   --frames-in-flight 1|2  Vulkan: 2 (default) records the next frame while the GPU draws the last; 1 waits for the GPU
//                           after each frame, as before 2026-11-14 (to compare, or if a frame shows another's data)
//   --quality <tier>        the player draws with this quality tier: MobileLow, Mobile, Low, Medium, High, Ultra, or Auto (the GPU's)
//   --render-scale <percent>  the scene drawn at this share of the view's width and height, 50 to 100, and scaled up, whatever
//                           the quality tier, the player or the editor's panel says (67: G2.1 of docs/rendering/RHI_Plan.html)
//   --fps-limit <n>         the player's frame rate limit for this run (0: none), whatever the player chose
//   --on-battery            the player acts as if the computer ran on its battery: its battery frame rate limit applies
//   --select <name>        select the entity of this name in the scene opened with --scene (EditorAppScene: a name of
//                           the Scene Hierarchy, e.g. Gladiator.fbx)
//   --pick x,y              the editor selects what a click at this place of the viewport would (from its middle: x -1 to 1
//                           to the right, y -1 to 1 up), and logs it, two seconds after the startup scene is open
//   --preview-animation <file.manim>[,<state>|*][,<parameter>=<value>...][,@<time>][,once]
//                           the editor's animation preview once the scene is open: a state (a layer's: <layer>:<state>)
//                           or the state machine (*), stopped at a time (0 to 1), or without Loop (once)
//   --play                  the editor starts the game (Play) once the scene is open; with --exit-after it is stopped
//                           at exit, which checks that the edited scene came back unchanged (the player always plays)
//   --simulate              the same with Simulate: physics only, seen through the editor's camera
//   --save-scene            the editor saves the open scene to its file when it closes: with --exit-after, a scene opened
//                           and saved unattended (what opening it changed: prefab links, a newer file format)
//   --bake-navmesh          the editor bakes the navmesh of the scene opened at startup (its Nav Mesh's Bake), and writes
//                           its .mnav: with --exit-after, a navmesh baked unattended (the exit waits for the bake)
//   --nav-path x,y,z,x,y,z  the editor shows the navmesh's two-click path (the Nav Mesh's Test Path) from the first point to
//                           the second, the Nav Mesh selected, once the startup scene is open; the log has its corners
//                           and length (no spaces between the numbers)
//   --as-phone              the game as on a phone: the mouse is a finger (no cursor, no mouse look), and the scripts'
//                           Application.IsMobile is true; to try a phone's menus and touch controls on the computer
//   --debug-overlay         start with the debug overlay shown (F3 shows and hides it)
//   --frame-stats [seconds] at exit, log the frames' times: the average frame rate, the 1% low (the frame rate of the
//                           slowest 1% of frames), the worst frame and how many frames were slower than 60 and 120 fps;
//                           the first seconds (default 5: loading, shaders, the first frames) are left out
// --project and --scene by name, a convenience while developing (run from the repository's root, as the editor and the
// player are): a value that is a file is used as it is; else it is looked for by the projects' conventions. Each
// resolved name is logged once (the options are parsed more than once at startup)
static void LogResolvedName(const char* option, const std::string& value, const std::string& path)
{
	static std::set<std::string> logged;
	if (logged.insert(std::string(option) + value).second)
	{
		Log::GetLogger()->info("Command line: {0} {1} is '{2}'", option, value, path);
	}
}

static void LogUnresolvedName(const char* option, const std::string& value, const std::vector<std::filesystem::path>& tried)
{
	static std::set<std::string> logged;
	if (!logged.insert(std::string(option) + value).second)
	{
		return;
	}
	std::string places;
	for (const std::filesystem::path& path : tried)
	{
		places += (places.empty() ? "" : ", ") + path.generic_u8string();
	}
	Log::GetLogger()->warn("Command line: {0} {1}: no such file (looked for {2})", option, value, places);
}

static bool IsFile(const std::filesystem::path& path)
{
	std::error_code error;
	return std::filesystem::is_regular_file(path, error);
}

// A project by name: Projects/<name>/<name>.mproject, or the only .mproject in Projects/<name>
static std::string ResolveProjectName(const std::string& value)
{
	namespace fs = std::filesystem;
	const fs::path given = fs::u8path(value);
	if (value.empty() || IsFile(given))
	{
		return value;
	}
	const fs::path folder = fs::path("Projects") / given;
	const fs::path named = folder / fs::u8path(given.filename().u8string() + ".mproject");
	if (IsFile(named))
	{
		LogResolvedName("--project", value, named.generic_u8string());
		return named.generic_u8string();
	}
	std::error_code error;
	if (fs::is_directory(folder, error))
	{
		std::vector<fs::path> projects;
		for (const fs::directory_entry& entry : fs::directory_iterator(folder, error))
		{
			if (entry.is_regular_file(error) && entry.path().extension() == ".mproject")
			{
				projects.push_back(entry.path());
			}
		}
		if (projects.size() == 1)
		{
			LogResolvedName("--project", value, projects[0].generic_u8string());
			return projects[0].generic_u8string();
		}
	}
	LogUnresolvedName("--project", value, { given, named });
	return value; // not found: opening it reports the error, as before
}

// A scene by name: with a project, in its folder and its Scenes folder; else in the repository's Scenes folder. The
// .mscene extension may be left out; a subfolder may be named (Levels/Level1)
static std::string ResolveSceneName(const std::string& value, const std::string& projectPath)
{
	namespace fs = std::filesystem;
	const fs::path given = fs::u8path(value);
	if (value.empty() || IsFile(given))
	{
		return value;
	}
	fs::path name = given;
	if (name.extension() != ".mscene")
	{
		name += ".mscene";
	}
	std::vector<fs::path> candidates = { name };
	if (!projectPath.empty())
	{
		const fs::path projectFolder = fs::u8path(projectPath).parent_path();
		candidates.push_back(projectFolder / name);
		candidates.push_back(projectFolder / "Scenes" / name);
	}
	else
	{
		candidates.push_back(fs::path("Scenes") / name);
	}
	for (const fs::path& candidate : candidates)
	{
		if (IsFile(candidate))
		{
			LogResolvedName("--scene", value, candidate.generic_u8string());
			return candidate.generic_u8string();
		}
	}
	LogUnresolvedName("--scene", value, candidates);
	return value;
}

ApplicationCommandLine ApplicationCommandLine::Parse(int argc, char** argv)
{
	ApplicationCommandLine commandLine;
	for (int i = 1; i < argc; i++)
	{
		const std::string option = argv[i];
		const bool hasValue = i + 1 < argc;
		if (option == "--project" && hasValue)
		{
			commandLine.ProjectPath = argv[++i];
		}
		else if (option == "--no-texture-compression")
		{
			commandLine.Without += (commandLine.Without.empty() ? "" : ",") + std::string("texture-compression");
		}
		else if (option == "--pack" && hasValue)
		{
			commandLine.PackPath = argv[++i];
		}
		else if (option == "--gpu" && hasValue)
		{
			commandLine.Gpu = argv[++i];
		}
		else if (option == "--list-gpus")
		{
			commandLine.ListGpus = true;
		}
		else if (option == "--measure-gpus")
		{
			commandLine.MeasureGpus = true;
		}
		else if (option == "--measure-this-gpu")
		{
			commandLine.MeasureThisGpu = true;
		}
		else if (option == "--no-vulkan")
		{
			commandLine.NoVulkan = true;
		}
		else if (option == "--lose-window" && hasValue)
		{
			commandLine.LoseWindow = std::max(std::strtof(argv[++i], nullptr), 0.0f);
		}
		else if (option == "--pause-app" && hasValue)
		{
			commandLine.PauseApp = std::max(std::strtof(argv[++i], nullptr), 0.0f);
		}
		else if (option == "--script-library" && hasValue)
		{
			commandLine.ScriptLibrary = argv[++i];
		}
		else if (option == "--vulkan" && hasValue)
		{
			commandLine.VulkanVersion = argv[++i];
		}
		else if (option == "--no-d3d12")
		{
			commandLine.NoD3D12 = true;
		}
		else if (option == "--rhi" && hasValue)
		{
			commandLine.GraphicsAPI = argv[++i];
		}
		else if (option == "--webgpu-api" && hasValue)
		{
			commandLine.WebGPUNativeAPI = argv[++i];
		}
		else if (option == "--webgpu-test" && hasValue)
		{
			commandLine.WebGPUTest = argv[++i];
		}
		else if (option == "--webgpu-shaders" && hasValue)
		{
			commandLine.WebGPUShaders = argv[++i];
		}
		else if (option == "--webgpu-resources" && hasValue)
		{
			commandLine.WebGPUResources = argv[++i];
		}
		else if (option == "--d3d12-shaders")
		{
			commandLine.D3D12Shaders = true;
		}
		else if (option == "--d3d12-test")
		{
			commandLine.D3D12Test = true;
		}
		else if (option == "--d3d12-resources")
		{
			commandLine.D3D12Resources = true;
		}
		else if (option == "--webgpu-window" && hasValue)
		{
			commandLine.WebGPUWindow = argv[++i];
		}
		else if (option == "--build-pack" && hasValue)
		{
			commandLine.BuildPackProject = argv[++i];
		}
		else if (option == "--pack-output" && hasValue)
		{
			commandLine.PackOutputFolder = argv[++i];
		}
		else if (option == "--pack-platform" && hasValue)
		{
			commandLine.PackPlatform = argv[++i];
		}
		else if (option == "--validation")
		{
			commandLine.Validation = true;
		}
		else if (option == "--validation-sync")
		{
			commandLine.Validation = true;
			commandLine.ValidationSync = true;
		}
		else if (option == "--no-vsync")
		{
			commandLine.NoVSync = true;
		}
		else if (option == "--no-validation")
		{
			commandLine.NoValidation = true;
		}
		else if (option == "--verbose")
		{
			commandLine.Verbose = true;
		}
		else if (option == "--texture-detail" && hasValue)
		{
			const std::string value = argv[++i];
			if (value == "full" || value == "reduced" || value == "swap")
			{
				commandLine.TextureDetail = value;
			}
			else
			{
				Log::GetLogger()->warn("Command line: --texture-detail takes full, reduced or swap, got '{0}' (ignored)", value);
			}
		}
		else if (option == "--gpu-memory")
		{
			commandLine.GpuMemory = true;
		}
		else if (option == "--quality" && hasValue)
		{
			commandLine.Quality = argv[++i];
		}
		else if (option == "--render-scale" && hasValue)
		{
			const std::string value = argv[++i];
			char* end = nullptr;
			const float percent = std::strtof(value.c_str(), &end);
			if (end != value.c_str() && *end == '\0' && percent >= 50.0f && percent <= 100.0f)
			{
				commandLine.RenderScale = percent / 100.0f;
			}
			else
			{
				Log::GetLogger()->warn("Command line: --render-scale takes a percentage from 50 to 100, got '{0}' (ignored)", value);
			}
		}
		else if (option == "--slow-gpu" && hasValue)
		{
			const std::string value = argv[++i];
			char* end = nullptr;
			const float factor = std::strtof(value.c_str(), &end);
			const float seconds = *end == ':' ? std::strtof(end + 1, &end) : 0.0f;
			if (end != value.c_str() && *end == '\0' && factor > 1.0f && factor <= 100.0f && seconds >= 0.0f)
			{
				commandLine.SlowGpu = factor;
				commandLine.SlowGpuSeconds = seconds;
			}
			else
			{
				Log::GetLogger()->warn("Command line: --slow-gpu takes a factor over 1, and seconds after a colon (9 or 9:15), got '{0}' (ignored)", value);
			}
		}
		else if (option == "--after-lost-gpu" && hasValue)
		{
			commandLine.AfterLostGpu = argv[++i];
		}
		else if (option == "--crash-test" && hasValue)
		{
			commandLine.CrashTest = argv[++i];
		}
		else if (option == "--build-game" && hasValue)
		{
			commandLine.BuildGameProject = argv[++i];
		}
		else if (option == "--build-output" && hasValue)
		{
			commandLine.BuildGameOutput = argv[++i];
		}
		else if (option == "--build-platform" && hasValue)
		{
			commandLine.BuildGamePlatform = argv[++i];
		}
		else if (option == "--scene" && hasValue)
		{
			commandLine.ScenePath = argv[++i];
		}
		else if (option == "--exit-after" && hasValue)
		{
			const char* value = argv[++i];
			char* end = nullptr;
			float seconds = std::strtof(value, &end);
			if (end == value || *end != '\0' || seconds <= 0.0f)
			{
				Log::GetLogger()->warn("Command line: --exit-after needs a number of seconds above 0, got '{0}' (ignored)", value);
			}
			else
			{
				commandLine.ExitAfterSeconds = seconds;
			}
		}
		else if (option == "--debug-view" && hasValue)
		{
			const char* value = argv[++i];
			char* end = nullptr;
			long view = std::strtol(value, &end, 10);
			if (end == value || *end != '\0' || view < 0)
			{
				Log::GetLogger()->warn("Command line: --debug-view needs a number from 0 on, got '{0}' (ignored)", value);
			}
			else
			{
				commandLine.DebugView = (int)view;
			}
		}
		else if (option == "--model-lod" && hasValue)
		{
			const char* value = argv[++i];
			char* end = nullptr;
			long level = std::strtol(value, &end, 10);
			if (end == value || *end != '\0' || level < 0 || level > 3)
			{
				Log::GetLogger()->warn("Command line: --model-lod needs a level from 0 to 3, got '{0}' (ignored)", value);
			}
			else
			{
				commandLine.ModelLod = (int)level;
			}
		}
		else if (option == "--show-model-lod")
		{
			commandLine.ShowModelLod = true;
		}
		else if (option == "--as-phone")
		{
			commandLine.OnPhone = true;
		}
		else if (option == "--debug-overlay")
		{
			commandLine.DebugOverlay = true;
		}
		else if (option == "--frame-stats")
		{
			commandLine.FrameStatsWarmup = 5.0f;
			// An optional number of seconds to leave out
			if (hasValue)
			{
				char* end = nullptr;
				const float seconds = std::strtof(argv[i + 1], &end);
				if (end != argv[i + 1] && *end == '\0' && seconds >= 0.0f)
				{
					commandLine.FrameStatsWarmup = seconds;
					i++;
				}
			}
		}
		else if (option == "--background")
		{
			commandLine.Background = true;
			FailureLog::Use();
		}
		else if (option == "--wireframe")
		{
			commandLine.Wireframe = true;
		}
		else if (option == "--no-occlusion-culling")
		{
			commandLine.NoOcclusionCulling = true;
		}
		else if (option == "--no-ray-tracing")
		{
			commandLine.Without += (commandLine.Without.empty() ? "" : ",") + std::string("ray-tracing");
		}
		else if (option == "--basic")
		{
			commandLine.Basic = true;
		}
		else if (option == "--no-basic")
		{
			commandLine.NoBasic = true;
		}
		else if (option == "--without" && hasValue)
		{
			commandLine.Without += (commandLine.Without.empty() ? "" : ",") + std::string(argv[++i]);
		}
		else if (option == "--frames-in-flight" && hasValue)
		{
			const std::string value = argv[++i];
			if (value == "1" || value == "2")
			{
				commandLine.FramesInFlight = value == "1" ? 1 : 2;
			}
			else
			{
				Log::GetLogger()->warn("Command line: --frames-in-flight takes 1 or 2, got '{0}' (ignored)", value);
			}
		}
		else if (option == "--fps-limit" && hasValue)
		{
			const std::string value = argv[++i];
			char* end = nullptr;
			const long limit = std::strtol(value.c_str(), &end, 10);
			if (end != value.c_str() && *end == '\0' && limit >= 0 && limit <= 1000)
			{
				commandLine.FrameRateLimit = (int)limit;
			}
			else
			{
				Log::GetLogger()->warn("Command line: --fps-limit takes a number of frames a second (0: none), got '{0}' (ignored)", value);
			}
		}
		else if (option == "--on-battery")
		{
			commandLine.OnBattery = true;
		}
		else if (option == "--select" && hasValue)
		{
			commandLine.SelectName = argv[++i];
		}
		else if (option == "--pick" && hasValue)
		{
			const std::string value = argv[++i];
			if (std::sscanf(value.c_str(), "%f,%f", &commandLine.PickPoint[0], &commandLine.PickPoint[1]) == 2)
			{
				commandLine.Pick = true;
			}
			else
			{
				Log::GetLogger()->warn("Command line: --pick takes x,y, got '{0}' (ignored)", value);
			}
		}
		else if (option == "--play")
		{
			commandLine.Play = true;
		}
		else if (option == "--simulate")
		{
			commandLine.Simulate = true;
		}
		else if (option == "--save-scene")
		{
			commandLine.SaveScene = true;
		}
		else if (option == "--bake-navmesh")
		{
			commandLine.BakeNavMesh = true;
		}
		else if (option == "--nav-path" && hasValue)
		{
			const std::string value = argv[++i];
			float* p = commandLine.NavPathPoints;
			if (std::sscanf(value.c_str(), "%f,%f,%f,%f,%f,%f", &p[0], &p[1], &p[2], &p[3], &p[4], &p[5]) == 6)
			{
				commandLine.NavPath = true;
			}
			else
			{
				Log::GetLogger()->warn("Command line: --nav-path takes two points as x,y,z,x,y,z, got '{0}' (ignored)", value);
			}
		}
		else if (option == "--preview-animation" && hasValue)
		{
			commandLine.PreviewAnimation = argv[++i];
		}
		else if (option == "--clean-view")
		{
			commandLine.CleanView = true;
		}
		else if (option == "--camera" && hasValue)
		{
			const std::string value = argv[++i];
			float* c = commandLine.CameraView;
			if (std::sscanf(value.c_str(), "%f,%f,%f,%f,%f", &c[0], &c[1], &c[2], &c[3], &c[4]) == 5)
			{
				commandLine.Camera = true;
			}
			else
			{
				Log::GetLogger()->warn("Command line: --camera takes x,y,z,pitch,yaw, got '{0}' (ignored)", value);
			}
		}
		else if (option == "--project" || option == "--scene" || option == "--exit-after" || option == "--debug-view" || option == "--model-lod" || option == "--select" || option == "--pick" || option == "--preview-animation" ||
			option == "--frames-in-flight" || option == "--fps-limit" || option == "--nav-path" || option == "--camera" || option == "--webgpu-test" ||
			option == "--webgpu-shaders" || option == "--webgpu-resources" || option == "--webgpu-window" || option == "--rhi" || option == "--webgpu-api" ||
			option == "--gpu" || option == "--texture-detail" || option == "--after-lost-gpu" || option == "--slow-gpu" || option == "--vulkan" || option == "--lose-window" || option == "--pause-app" ||
			option == "--script-library")
		{
			Log::GetLogger()->warn("Command line: {0} needs a value (ignored)", option);
		}
		else
		{
			Log::GetLogger()->warn("Command line: unknown option '{0}' (ignored)", option);
		}
	}
	// Names for paths (see ResolveProjectName, ResolveSceneName): the project first, the scene is looked for in it
	commandLine.ProjectPath = ResolveProjectName(commandLine.ProjectPath);
	commandLine.ScenePath = ResolveSceneName(commandLine.ScenePath, commandLine.ProjectPath);
	return commandLine;
}

// Started anywhere else, the first shader comes back empty and the engine fails much later with an unrelated error, so
// this says it at the start
bool Application::IsWorkingDirectoryValid()
{
	std::error_code error;
	if (std::filesystem::is_directory(RESOURCE_SHADERS_DIR, error))
	{
		return true;
	}
	const std::string folder = std::filesystem::current_path(error).u8string();
	Log::GetLogger()->error("Resources/Shaders not found in the working directory '{0}'.", folder);
	Log::GetLogger()->error("Start MoravaEngine from the root folder of the repository.");
	return false;
}

void Application::OnInit()
{
	MORAVA_CORE_ASSERT(m_Client, "Application::SetClient before Run");

	// Jolt, once for the process: before a scene creates a physics world
	PhysicsWorld::Initialize();

	// .NET, once for the process (C# scripting): the runtime starts here, a game's scripts are loaded later (or come with it, in a
	// native library)
	ScriptHost::Initialize(m_CommandLine.ScriptLibrary.empty() ? std::filesystem::path() :
		std::filesystem::absolute(std::filesystem::u8path(m_CommandLine.ScriptLibrary)));

	// The audio device, once for the process (a game's sounds are made in it when it starts)
	AudioEngine::Initialize();

	m_SceneProperties = m_Client->CreateScene();
	InitializeScene(m_SceneProperties);

	if (m_Scene)
	{
		// Projection matrix
		glm::mat4 projectionMatrix = glm::perspective(glm::radians(60.0f),
			(float)Application::Get()->GetWindow()->GetWidth() / (float)Application::Get()->GetWindow()->GetHeight(),
			AppScene::GetSettings().nearPlane, AppScene::GetSettings().farPlane);

		RendererBasic::SetProjectionMatrix(projectionMatrix);

		m_Scene->SetCamera();
		m_Scene->SetLightManager();
		m_Scene->SetWaterManager(
			(int)Application::Get()->GetWindow()->GetWidth(),
			(int)Application::Get()->GetWindow()->GetHeight());
	}

	if (m_Renderer)
	{
		m_Renderer->Init(m_Scene);
	}

	RendererBasic::InitDebug();

	m_ImGuiLayer = m_Client->CreateImGuiLayer();
	if (m_ImGuiLayer)
	{
		PushOverlay(m_ImGuiLayer);
	}

	if (RendererAPI::Current() == RendererAPIType::OpenGL)
	{
#if defined(OPENGL_4_5_PLUS)
		RenderServices::Init();
#endif
	}
	else
	{
		RenderServices::Init();
	}

	m_Client->PushLayers(*this);

	float targetFPS = 60.0f;
	float targetUpdateRate = 24.0f;
	Timer timer(targetFPS, targetUpdateRate);
}

Application::~Application()
{
	delete m_Window;
}

void Application::PushLayer(Layer* layer)
{
	m_LayerStack.PushLayer(layer);
	layer->OnAttach();
}

void Application::PushOverlay(Layer* layer)
{
	m_LayerStack.PushOverlay(layer);
	layer->OnAttach();
}

// The main loop, the same for the editor and the player: one round is one frame. Everything runs on this thread, in this
// order; the GPU draws on its own, while the CPU already prepares the next frame (Renderer::Draw waits for it)
void Application::Run()
{
	OnInit();

	m_LoopStart = m_FrameStart = std::chrono::steady_clock::now(); // after the startup (the shaders may have been compiled)
	while (!m_Window->GetShouldClose())
	{
		CpuStats::Timer stages; // the CPU's time in each step (the Stats panel, F3, --frame-stats)

		const bool wasGone = m_WindowGone;
		m_Window->ProcessEvents(); // the keys, the mouse, the window: what happened since the last frame
		if (wasGone)
		{
			m_FrameStart = std::chrono::steady_clock::now(); // (a phone's app waited there, off the screen: no frame's time)
		}
		UpdatePaused();
		stages.Next(CpuStats::StageEvents);

		if (!m_Minimized && !m_WindowGone)
		{
			Update();
			stages.Next(CpuStats::ParentUpdate);

			BuildUserInterface();
			stages.Next(CpuStats::StageUserInterface);

			m_Window->GetRenderContext()->BeginFrame(); // the window's next image, to draw into
			stages.Next(CpuStats::StageBeginFrame);

			Draw();
			stages.Next(CpuStats::ParentDraw);

			m_Window->SwapBuffers(); // the image is shown once the GPU has finished it
			stages.Next(CpuStats::StagePresent);

			FrameLimiter::Wait(); // a frame rate limit (the player's, or on battery): both processors rest
			stages.Next(CpuStats::StageFrameLimit);
		}
		else
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10)); // nothing to show: only the events are looked at
		}
		EndFrame();
#if defined(GRAPHICS_API_VULKAN)
		if (RHI::IsDeviceLost())
		{
			// Nothing is drawn any more: without this the window would show its last picture for ever, with the game running behind it
			if (m_LostGpuHandler)
			{
				m_LostGpuHandler();
			}
			Close(LostGpuExitCode);
			break;
		}
#endif
	}

	if (m_CommandLine.FrameStatsWarmup >= 0.0f)
	{
		LogFrameStats(m_FrameTimes, m_CommandLine.FrameStatsWarmup);
		CpuStats::LogTotals();
	}

	OnShutdown();
}

void Application::SetWindowGone(bool gone)
{
#if defined(GRAPHICS_API_VULKAN)
	RHI::Swapchain* swapchain = RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr;
	if (gone == m_WindowGone || !swapchain)
	{
		return;
	}
	if (gone)
	{
		swapchain->ReleaseWindow();
		m_WindowGone = true;
	}
	else
	{
		m_WindowGone = !swapchain->SetWindow(m_Window->GetHandle());
	}
#endif
}

void Application::OnLifecycle(AppLifecycle event)
{
	switch (event)
	{
		case AppLifecycle::Pause:
		case AppLifecycle::Resume:
			m_SystemPaused = event == AppLifecycle::Pause;
			UpdatePaused(); // now: there may be no next frame
			break;
		case AppLifecycle::SurfaceLost:
		case AppLifecycle::SurfaceCreated:
			SetWindowGone(event == AppLifecycle::SurfaceLost);
			UpdatePaused();
			TellLayers(event);
			break;
		case AppLifecycle::LowMemory:
			Log::GetLogger()->warn("Application: the system is short of memory");
			TellLayers(event);
			break;
	}
}

void Application::TellLayers(AppLifecycle event)
{
	for (Layer* layer : m_LayerStack)
	{
		layer->OnLifecycle(event);
	}
}

void Application::UpdatePaused()
{
	const bool focus = m_Window->IsInFocus();
	m_HadFocus |= focus;
	const bool withoutFocus = m_HadFocus && !focus && m_Client->PausesWithoutFocus();
	const bool paused = m_SystemPaused || m_WindowGone || m_Minimized || withoutFocus;
	if (paused == m_Paused)
	{
		return;
	}
	m_Paused = paused;
	Log::GetLogger()->info("Application: {0}", !paused ? "goes on" : m_SystemPaused ? "paused by the system" : m_WindowGone ? "paused, its window is gone" :
		m_Minimized ? "paused, its window is minimized" : "paused, another window has the focus");
	AudioEngine::SetSuspended(paused);
	TellLayers(paused ? AppLifecycle::Pause : AppLifecycle::Resume);
}

// What a phone does, in its order: paused, then the surface goes; it comes back, then the application goes on
void Application::UpdateLifecycleTest()
{
	const float interval = m_CommandLine.LoseWindow > 0.0f ? m_CommandLine.LoseWindow : m_CommandLine.PauseApp;
	const float running = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_LoopStart).count();
	const bool away = std::fmod(running, interval + 1.0f) >= interval;
	if (away == m_SystemPaused)
	{
		return;
	}
	if (away)
	{
		OnLifecycle(AppLifecycle::Pause);
	}
	if (m_CommandLine.LoseWindow > 0.0f)
	{
		OnLifecycle(away ? AppLifecycle::SurfaceLost : AppLifecycle::SurfaceCreated);
	}
	if (!away)
	{
		OnLifecycle(AppLifecycle::Resume);
	}
}

// Everything moves on by the last frame's time: the layers (the editor or the player, with the game in it)
void Application::Update()
{
	for (Layer* layer : m_LayerStack)
	{
		layer->OnUpdate(m_TimeStep);
	}
	if (m_Scene)
	{
		m_Scene->Update(Timer::Get()->GetCurrentTimestamp(), m_Window); // the older scene class
	}
}

// ImGui's panels: described here, not drawn yet. Draw records them into the window's image, over the scene
void Application::BuildUserInterface()
{
	if (!m_ImGuiLayer)
	{
		return; // the player: the game's own UI is a part of the scene's picture
	}
	m_ImGuiLayer->Begin();
	for (Layer* layer : m_LayerStack)
	{
		layer->OnImGuiRender();
	}
}

// The frame's picture: recorded on the CPU and handed to the GPU
void Application::Draw()
{
	// The older scene classes (OpenGL, DirectX 11) draw themselves, and then build their ImGui windows
	if (m_Renderer)
	{
		m_Renderer->WaitAndRender(Timer::Get()->GetDeltaTime(), m_Window, m_Scene, RendererBasic::GetProjectionMatrix());
	}
	if (m_Scene && m_ImGuiLayer)
	{
		m_Scene->UpdateImGui(Timer::Get()->GetCurrentTimestamp(), m_Window);
	}

	m_Client->Draw(); // the renderer: the scene's passes, then the window's with ImGui in it

	if (m_ImGuiLayer)
	{
		m_ImGuiLayer->End();
	}
}

// The frame's time: the next Update moves everything on by it
void Application::EndFrame()
{
	using Seconds = std::chrono::duration<float>;
	const auto now = std::chrono::steady_clock::now();
	m_TimeStep = Seconds(now - m_FrameStart).count();
	m_FrameStart = now;
	if (m_CommandLine.LoseWindow > 0.0f || m_CommandLine.PauseApp > 0.0f)
	{
		UpdateLifecycleTest();
	}

	const float running = Seconds(now - m_LoopStart).count();
	const bool collecting = m_CommandLine.FrameStatsWarmup >= 0.0f && !m_Paused && running >= m_CommandLine.FrameStatsWarmup;
	if (collecting)
	{
		m_FrameTimes.push_back(m_TimeStep);
	}
	CpuStats::EndFrame(collecting);

	// --exit-after: once the time is up, one more frame runs. Without a graphics card (the CI) the first frame alone can take
	// a minute, and --play starts the game in the second
	if (m_LastFrame)
	{
		m_Window->SetShouldClose(true); // as if the window was closed
	}
	else if (m_CommandLine.ExitAfterSeconds > 0.0f && running >= m_CommandLine.ExitAfterSeconds)
	{
		Log::GetLogger()->info("Closing after {0} s (--exit-after)", m_CommandLine.ExitAfterSeconds);
		m_LastFrame = true;
	}
}

// --frame-stats: what the frames' times say about smoothness. The 1% low is the frame rate of the slowest 1% of frames
// (their average time), so a few long frames show even when the average is high
void Application::LogFrameStats(std::vector<float> frameTimes, float warmup)
{
	if (frameTimes.empty())
	{
		Log::GetLogger()->info("Frame stats: no frames after the first {0} s", warmup);
		return;
	}
	double total = 0.0;
	size_t slowerThan60 = 0, slowerThan120 = 0;
	for (float t : frameTimes)
	{
		total += t;
		slowerThan60 += t > 1.0f / 60.0f ? 1 : 0;
		slowerThan120 += t > 1.0f / 120.0f ? 1 : 0;
	}
	std::sort(frameTimes.begin(), frameTimes.end(), std::greater<float>());
	const size_t slowest = std::max<size_t>(1, frameTimes.size() / 100);
	double slowestTotal = 0.0;
	for (size_t i = 0; i < slowest; i++)
	{
		slowestTotal += frameTimes[i];
	}
	const double average = total / frameTimes.size();
	const double low = slowestTotal / slowest;
	const float median = frameTimes[frameTimes.size() / 2];
	Log::GetLogger()->info("Frame stats ({0} frames in {1:.1f} s, the first {2} s left out): average {3:.1f} fps ({4:.2f} ms), "
		"median {5:.2f} ms, 1% low {6:.1f} fps ({7:.2f} ms), worst {8:.2f} ms; slower than 120 fps: {9:.1f}%, than 60 fps: {10:.1f}%",
		frameTimes.size(), total, warmup, 1.0 / average, average * 1000.0, median * 1000.0f, 1.0 / low, low * 1000.0,
		frameTimes.front() * 1000.0f, 100.0 * slowerThan120 / frameTimes.size(), 100.0 * slowerThan60 / frameTimes.size());
#if defined(GRAPHICS_API_VULKAN)
	// Frames in flight: the waits for the GPU outside the frame's submission (each loses part of the overlap of the CPU's next frame with
	// the GPU's last) and the kept bytes written at the frames' submissions; over the whole run
	if (RHI::GetDevice() && RHI::GetDevice()->GetGraphicsAPI() == RHI::GraphicsAPI::VULKAN)
	{
		const VulkanFrameSync::Stats sync = VulkanFrameSync::GetStats();
		const double frames = (double)std::max<uint64_t>(sync.Frames, 1);
		Log::GetLogger()->info("Frames in flight: {0}; waits for the GPU outside the frame's submission: {1} ({2:.3f} a frame, {3:.1f} ms in all); written at the submission: {4:.1f} KB a frame",
			VulkanFrameSync::GetFramesInFlight(), sync.BlockingWaits, sync.BlockingWaits / frames, sync.BlockedMs, sync.DeferredBytes / frames / 1024.0);
	}
#endif
}

void Application::OnEvent(Event& e)
{
	EventDispatcher dispatcher(e);
	dispatcher.Dispatch<WindowCloseEvent>(APP_BIND_EVENT_FN(OnWindowClose));
	dispatcher.Dispatch<WindowResizeEvent>(APP_BIND_EVENT_FN(OnWindowResize));

	for (auto it = m_LayerStack.end(); it != m_LayerStack.begin(); )
	{
		(*--it)->OnEvent(e);
		if (e.Handled)
			break;
	}
}

bool Application::OnWindowResize(WindowResizeEvent& e)
{
	int width = e.GetWidth(), height = e.GetHeight();

	if (width == 0 || height == 0)
	{
		m_Minimized = true;
		return false;
	}

	m_Minimized = false;
	if (RendererAPI::Current() == RendererAPIType::OpenGL)
	{
		RenderServices::Submit([=]() { glViewport(0, 0, width, height); });
	}

	if (m_Scene)
	{
		m_Scene->OnWindowResize(e);
	}
	m_Window->GetRenderContext()->OnResize(width, height);

	switch (RendererAPI::Current())
	{
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan:
		{
			auto& fbs = FramebufferPool::GetGlobal()->GetAll();
			for (auto& fb : fbs)
			{
				const auto& spec = fb->GetSpecification();
				if (spec.Width == 0 || spec.Height == 0)
				{
					fb->Resize((uint32_t)(width * spec.Scale), (uint32_t)(height * spec.Scale));
				}
			}
		}
		break;
#endif
		default: break;
	}

	m_Client->OnWindowResize((uint32_t)width, (uint32_t)height);

	return false;
}

void Application::Close(int exitCode)
{
	m_ExitCode = exitCode;
	m_Window->SetShouldClose(true);
}

bool Application::OnWindowClose(WindowCloseEvent& e)
{
	if (m_Client && !m_Client->OnCloseRequested())
	{
		m_Window->SetShouldClose(false); // the client closes it later (Close)
		return true;
	}
	return true; // (the window has noted it: Run's loop ends after this frame)
}

void Application::OnShutdown()
{
#if defined(GRAPHICS_API_VULKAN)
	if (RendererAPI::Current() == RendererAPIType::Vulkan)
	{
		RHI::StopGpuHealth();
		RHI::GetDevice()->WaitForIdle(); // the last frames may still use what is released below
		if (m_CommandLine.GpuMemory)
		{
			RHI::LogGpuMemory(40); // (the scene is still there)
		}
	}
#endif

	// Layers detach in reverse order. The ImGui layer is left out: deleting it (below) shuts ImGui down, as its OnDetach would
	for (auto it = m_LayerStack.rbegin(); it != m_LayerStack.rend(); ++it)
	{
		if (*it != m_ImGuiLayer)
		{
			(*it)->OnDetach();
		}
	}

	delete m_ImGuiLayer;

	if (m_Scene != nullptr) delete m_Scene;
	delete m_Renderer;
	MaterialLibraryLegacy::Cleanup();
	TextureCook::Shutdown(); // stops cooking: a file not finished isn't written
	ResourceManager::Shutdown();

	// The renderer's resources are released here, while main still runs: kept until the static variables are
	// destroyed (after main returns), they would call into a graphics API that may already be torn down.
	// Same condition as RenderServices::Init in Application::Init.
	if (RendererAPI::Current() == RendererAPIType::OpenGL)
	{
#if defined(OPENGL_4_5_PLUS)
		RenderServices::Shutdown();
#endif
	}
	else
	{
		RenderServices::Shutdown();
	}

	PhysicsWorld::Shutdown(); // after the scene and the layers, whose physics worlds are gone with them
	ScriptHost::Shutdown();  // the same: their script instances are gone
	AudioEngine::Shutdown(); // and their sounds
}

void Application::InitWindow(WindowSpecification windowSpecification)
{
	RendererBasic::AppendRendererInfo(windowSpecification);

	m_Window = Window::Create(windowSpecification);
	RendererBasic::AppendContextVersion(m_Window);
	m_Window->SetEventCallback(APP_BIND_EVENT_FN(Application::OnEvent));
}

void Application::InitializeScene(SceneProperties sceneProperties)
{
	m_Scene = sceneProperties.Scene;
	m_Renderer = sceneProperties.Renderer;
}

// Event handling code extracted and removed from Application::Run(). Currently not in use.
void Application::ClassifyEvents()
{
	WindowResizeEvent e(1280, 720);
	Log::GetLogger()->debug("WindowResizeEvent: {}x{}", e.GetWidth(), e.GetHeight());

	if (e.IsInCategory(EventCategoryApplication))
	{
		Log::GetLogger()->debug("Event 'WindowResizeEvent' belongs to category 'EventCategoryApplication'");
	}

	if (e.IsInCategory(EventCategoryInput))
	{
		Log::GetLogger()->debug("Event 'WindowResizeEvent' belongs to category 'EventCategoryInput'");
	}
}

#if !defined(__ANDROID__) // (the older scenes aren't there)
// The dialogs of the older scenes, with a Windows filter string and wide characters: see FileDialogs for new code
std::wstring Application::OpenFile(const wchar_t* filter, const wchar_t* initialDirectory) const
{
	const std::string path = FileDialogs::OpenFile(FileDialogs::FiltersFromWindowsString(filter),
		initialDirectory ? Util::to_str(initialDirectory) : std::string());
	return Util::to_wstr(path);
}

std::wstring Application::SaveFile(const wchar_t* filter, const wchar_t* defaultExtension, const wchar_t* initialDirectory) const
{
	std::vector<FileDialogFilter> filters = FileDialogs::FiltersFromWindowsString(filter);
	if (filters.empty() && defaultExtension && *defaultExtension)
	{
		filters.push_back({ Util::to_str(defaultExtension), Util::to_str(defaultExtension) });
	}
	const std::string path = FileDialogs::SaveFile(filters, initialDirectory ? Util::to_str(initialDirectory) : std::string());
	return Util::to_wstr(path);
}
#endif

const char* Application::GetConfigurationName()
{
#if defined(HZ_DEBUG)
	return "Debug";
#elif defined(HZ_RELEASE)
	return "Release";
#elif defined(HZ_DIST)
	return "Dist";
#else
	// #error Undefined configuration?
	return "N/A";
#endif
}

const char* Application::GetPlatformName()
{
#if defined(HZ_PLATFORM_WINDOWS)
	return "Windows x64";
#elif defined(__APPLE__)
	return "macOS";
#elif defined(HZ_PLATFORM_ANDROID)
	return "Android";
#elif defined(HZ_PLATFORM_LINUX)
	return "Linux";
#else
	// #error Undefined platform?
	return "N/A";
#endif
}

const char* Application::GetOSName()
{
#if defined(_WIN32)
	return "Windows";
#elif defined(__APPLE__)
	return "macOS";
#elif defined(__ANDROID__)
	return "Android";
#elif defined(__linux__)
	return "Linux";
#else
	return "Unknown OS";
#endif
}

const char* Application::GetArchitectureName()
{
#if defined(_M_ARM64) || defined(__aarch64__)
	return "arm64";
#elif defined(_M_X64) || defined(__x86_64__)
	return "x64";
#elif defined(_M_IX86) || defined(__i386__)
	return "x86";
#else
	return "Unknown architecture";
#endif
}

const char* Application::GetBuildConfig()
{
	// Empty for a single-configuration build (Makefiles, Ninja) configured without CMAKE_BUILD_TYPE
#if defined(MORAVA_BUILD_CONFIG)
	return MORAVA_BUILD_CONFIG[0] != '\0' ? MORAVA_BUILD_CONFIG : "No build type";
#else
	return "Unknown";
#endif
}

void Application::CaptureScreenshot(const std::string& filePath)
{
	if (RendererAPI::Current() != RendererAPIType::OpenGL) return;

	const auto [width, height] = m_Window->GetFramebufferSize();
	uint8_t* ptr = (uint8_t*)malloc(width * height * 4);
	glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, ptr);
	stbi_flip_vertically_on_write(1);
	// stbi_write_png(filePath.c_str(), width, height, 4, ptr, 0);
	stbi_write_jpg(filePath.c_str(), width, height, 4, ptr, 60);
	free(ptr);
}
