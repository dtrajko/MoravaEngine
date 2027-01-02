#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "config.h"

#include "Core/AppLifecycle.h"
#include "Core/LayerStack.h"
#include "Core/Events/ApplicationEvent.h"
#include "Core/Events/Event.h"

#include "Core/Log.h"
#include "Core/Window.h"

#include <chrono>
#include <functional>
#include <memory>
#include <vector>


class ImGuiLayer;
class RendererAPI;

struct ApplicationSpecification
{
	std::string Name = "MoravaEngine";
	uint32_t WindowWidth = 1280, WindowHeight = 720;
	bool VSync = true;
	std::string WorkingDirectory;
	bool StartMaximized = true;
	bool Resizable = true;
	bool EnableImGui = true;
};

// Options from the command line (parsed in main.cpp)
struct ApplicationCommandLine
{
	std::string ProjectPath;       // --project <file>: a project to open at startup (a .mproject file)
	std::string PackPath;          // --pack <file>: the player runs the game in this pack (without options it looks for Game.mpak)
	std::string Gpu;               // --gpu <number or name>: the GPU that draws (empty: the player's choice, else the best one)
	bool ListGpus = false;         // --list-gpus: the computer's GPUs in the log, then the program ends
	bool MeasureGpus = false;      // --measure-gpus: every GPU's speed measured now, whatever was measured before (RHI/GpuSpeed.h)
	bool MeasureThisGpu = false;   // --measure-this-gpu: what the engine starts itself with to measure one GPU (--gpu): no picture, only its speed
	bool NoVulkan = false;         // --no-vulkan: as on a computer without Vulkan
	float LoseWindow = 0.0f;       // --lose-window <seconds>: after each such time the application is paused and its window's surface goes for a second, as when an app leaves a phone's screen, a test
	float PauseApp = 0.0f;         // --pause-app <seconds>: the same with the window staying, as when a call comes in over the app
	std::string ScriptLibrary;     // --script-library <file>: the player takes the game's C# from this native library (ScriptCore/Aot), as on a phone, instead of starting .NET
	std::string VulkanVersion;     // --vulkan 1.1|1.1-bare|1.2: the highest Vulkan version to use (RHI/Vulkan/VulkanTarget.h)
	bool NoD3D12 = false;          // --no-d3d12: as on a computer without a GPU for DirectX 12
	std::string GraphicsAPI;       // --rhi vulkan|webgpu|d3d12: the RHI's backend the window is drawn with (default: Vulkan; a finished game: its Build setting)
	std::string WebGPUNativeAPI;   // --webgpu-api vulkan|d3d12: what WebGPU runs on (default: Vulkan, else what there is; a finished game: Direct3D 12 first)
	std::string WebGPUTest;        // --webgpu-test vulkan|d3d12: the editor checks the RHI's WebGPU backend on this API and exits, without a window
	std::string WebGPUShaders;     // --webgpu-shaders vulkan|d3d12: every shader made into WGSL and given to WebGPU on this API; exits, without a window
	std::string WebGPUResources;   // --webgpu-resources vulkan|d3d12: the renderer's textures, buffers, framebuffers, shaders and materials on WebGPU; exits, without a window
	bool D3D12Test = false;        // --d3d12-test: the editor checks the RHI's DirectX 12 backend and exits, without a window
	bool D3D12Shaders = false;     // --d3d12-shaders: every shader made into DXIL and into a pipeline on DirectX 12; exits, without a window
	bool D3D12Resources = false;   // --d3d12-resources: the renderer's textures, buffers, framebuffers, shaders and materials on DirectX 12; exits, without a window
	std::string WebGPUWindow;      // --webgpu-window vulkan|d3d12: the engine's sky drawn into a window by WebGPU on this API (Escape or --exit-after closes it)
	std::string BuildPackProject;  // --build-pack <file>: the editor builds this project's pack and exits, without a window
	std::string PackOutputFolder;  // --pack-output <folder>: where --build-pack writes (default: the project's Build folder)
	std::string PackPlatform;      // --pack-platform android: --build-pack for a phone, its textures in ASTC (default: for the desktop)
	bool Validation = false;       // --validation: a shipped game with Vulkan's validation layer, when the machine has it (CI's check of a built game)
	bool ValidationSync = false;   // --validation-sync: --validation, and the layer's synchronization checks (missing barriers: slow)
	bool NoValidation = false;     // --no-validation: the editor or a player run on a project without Vulkan's validation layer (it checks each
	                               // draw: frame rates as a built game's); the editor's View > Vulkan Validation sets it too (--validation wins)
	bool Verbose = false;          // --verbose: a shipped game logs everything, not from the info level up
	std::string AfterLostGpu;      // --after-lost-gpu <scene>: what the player starts itself with after the GPU was lost: this scene, as if started by a click
	std::string CrashTest;         // --crash-test <kind>: the player crashes, the check of crash reports: start (before its window), abort, terminate, overflow, frame (in its first frame), gpu (after 120 frames its device is lost, the editor's too, with an unsaved change), gpu-restart (and the game starts again without asking)
	std::string Quality;           // --quality <tier>: the player draws with this tier (Low, Medium, High, Ultra, Auto), whatever was chosen (the player's choice is kept)
	std::string TextureDetail;     // --texture-detail full|reduced|swap: material maps whole, or as the Low quality level has them, whatever the level (empty: the level's; the editor: full). swap: the editor changes between the two every two seconds, a test
	bool GpuMemory = false;        // --gpu-memory: at the end, what is in the GPU's memory, the largest first, in the log
	float RenderScale = 0.0f;      // --render-scale <percent>: the scene drawn at this share of the view's width and height (0.5 to 1; 0: not given, the quality tier's or the player's)
	float SlowGpu = 0.0f;          // --slow-gpu <factor>[:<seconds>]: the automatic render scale takes the GPU for this many times slower than it is, a test; with
	float SlowGpuSeconds = 0.0f;   // seconds, slow and as it is in turn, that long each (0: always slow)
	std::string BuildGameProject;  // --build-game <file>: the editor builds this project's game and exits, without a window
	std::string BuildGameOutput;   // --build-output <folder>: where --build-game writes (default: <Project>/Build/<platform>)
	std::string BuildGamePlatform; // --build-platform <name>: win-x64, linux-x64, osx-arm64 (default: the editor's own)
	std::string ScenePath;         // --scene <file>: a scene to open at startup (EditorAppScene: an .mscene file)
	float ExitAfterSeconds = 0.0f; // --exit-after <seconds>: closes the window after this time in the main loop (0: never)
	bool Background = false;       // --background: the window behind all others, never focused; no sound, mouse capture or fullscreen (test runs)
	bool Wireframe = false;        // --wireframe: the editor starts with the Environment panel's Wireframe on All
	int DebugView = 0;             // --debug-view <number>: the debug view at startup (EditorAppScene: the entry of the
	                               // Environment panel's Debug View list, 0 = Off)
	int ModelLod = -1;             // --model-lod <n>: the editor draws the models with levels of detail at this level (-1: by distance)
	bool ShowModelLod = false;     // --show-model-lod: the editor starts with Show Model LOD
	bool NoOcclusionCulling = false; // --no-occlusion-culling: what is hidden behind walls is drawn too
	std::string Without;           // --without <feature>[,<feature>]: as on a GPU without these optional features (RHI/GpuFeatures.h; --no-ray-tracing and
	                               // --no-texture-compression are two of them)
	bool NoBasic = false;          // --no-basic: a phone draws at the renderer's normal level too
	bool Basic = false;            // --basic: the renderer's Basic level, as on a GPU with 16 textures in a shader (RHI/GpuFeatures.h)
	std::string SelectName;        // --select <name>: the entity of this name is selected once the startup scene is open
	std::string PreviewAnimation;  // --preview-animation <file.manim>[,<state>|*][,<parameter>=<value>...][,@<time>][,once]: the editor's
	                               // animation preview once the startup scene is open: one state (a layer's: <layer>:<state>), or the state machine (*);
	                               // stopped at a time (0 to 1); once: without Loop
	bool Pick = false;             // --pick x,y: the editor clicks at this place of the viewport once the scene is open (PickPoint)
	float PickPoint[2] = {};
	bool Play = false;             // --play: the editor starts the game (Play) once the startup scene is open
	bool Simulate = false;         // --simulate: the editor starts Simulate (physics only) once the startup scene is open
	bool SaveScene = false;        // --save-scene: the editor saves the open scene when it closes (after a Play's Stop)
	bool BakeNavMesh = false;      // --bake-navmesh: the editor bakes the startup scene's navmesh once it is open
	bool NavPath = false;          // --nav-path x,y,z,x,y,z: the Nav Mesh's two-click path between these points (NavPathPoints)
	float NavPathPoints[6] = {};
	bool Camera = false;           // --camera x,y,z,pitch,yaw: the editor's view of the startup scene (CameraView)
	float CameraView[5] = {};
	bool CleanView = false;        // --clean-view: the editor's viewport without its overlays
	bool DebugOverlay = false;     // --debug-overlay: the debug overlay (7.4) shown at startup
	float FrameStatsWarmup = -1.0f; // --frame-stats [seconds]: log frame-time statistics at exit, the first seconds left out (default 5; -1: off)
	int FramesInFlight = 2;        // --frames-in-flight 1|2: Vulkan records the next frame while the GPU draws the last (2), or waits for it (1)
	int FrameRateLimit = -1;       // --fps-limit <n>: the player's frame rate limit for this run, whatever was chosen (0: none; -1: not given)
	bool NoVSync = false;          // --no-vsync: the player without VSync for this run, whatever was chosen (to measure frame rates)
#if defined(__ANDROID__)
	bool OnPhone = true;
#else
	bool OnPhone = false;          // --as-phone: the game as on a phone: the mouse is a finger, Application.IsMobile is true (the editor: View > Play as on a Phone)
#endif
	bool OnBattery = false;        // --on-battery: the player acts as on a laptop's battery (its battery limit applies), to check it on a desktop

	static ApplicationCommandLine Parse(int argc, char** argv);
};

class Application;

// What an executable runs on the application, given before Run: the editor's (EditorApplication.cpp) and the player's
// (Player/PlayerMain.cpp). The main loop is the application's, the same for both.
class ApplicationClient
{
public:
	virtual ~ApplicationClient() = default;

	// The older scene class the main loop updates every frame, and its renderer (both nullptr: none)
	virtual SceneProperties CreateScene() = 0;
	// The graphics API's renderer, created by RenderServices::Init
	virtual RendererAPI* CreateRendererAPI() = 0;
	// The ImGui layer, over the other layers (nullptr: no ImGui)
	virtual ImGuiLayer* CreateImGuiLayer() { return nullptr; }
	// The layers, once the renderer is initialized
	virtual void PushLayers(Application& application) {}
	// Draws the frame with the graphics API's renderer, after the layers' updates
	virtual void Draw() = 0;
	// The window has a new size (not 0): after the window's swapchain and the framebuffers that follow its size
	virtual void OnWindowResize(uint32_t width, uint32_t height) {}
	// The window's close button (or Alt+F4): true closes now; false keeps the window open, the client closes it later
	// (Application::Close), e.g. after asking about unsaved changes
	virtual bool OnCloseRequested() { return true; }
	// Another window got the focus: true pauses the application until its window has it again
	virtual bool PausesWithoutFocus() { return false; }
};

class Application
{
public:
	Application();
	virtual ~Application();

	static Application* Create(const ApplicationSpecification& specification, std::string projectPath);

	static Application* Get();

	void SetClient(std::unique_ptr<ApplicationClient> client) { m_Client = std::move(client); }
	ApplicationClient* GetClient() const { return m_Client.get(); }

	// Shaders, models, textures and scenes are loaded relative to the working directory: false (and why, in the log) when
	// it isn't the root folder of the repository
	static bool IsWorkingDirectoryValid();

	void InitWindow(WindowSpecification windowSpecification);

	void OnInit();
	void Run();
	void OnShutdown();

	SceneProperties GetSceneProperties() { return m_SceneProperties; }
	void InitializeScene(SceneProperties sceneProperties); // TODO: Initialize Scene and Renderer here

	void OnEvent(Event& e);

	void PushLayer(Layer* layer);
	void PushOverlay(Layer* layer);

	void ClassifyEvents();

	// getters
	inline Window* GetWindow() { return m_Window; }
	inline AppScene* GetScene() { return m_Scene; }
	// What the system says about the application, between two frames; the layers get each change (Layer::OnLifecycle)
	void OnLifecycle(AppLifecycle event);
	// The application isn't in use: the system paused it, its window is minimized or gone, or lost the focus (when the client pauses
	// then). The sound stands still, and the client keeps the game still; a window that is still seen is drawn
	bool IsPaused() const { return m_Paused; }
	inline RendererBasic* GetRenderer() { return m_Renderer; }

	// setters
	inline void SetScene(AppScene* scene) { m_Scene = scene; }
	inline void SetRenderer(RendererBasic* renderer) { m_Renderer = renderer; }

	void SetCommandLine(const ApplicationCommandLine& commandLine) { m_CommandLine = commandLine; }
	const ApplicationCommandLine& GetCommandLine() const { return m_CommandLine; }

	// Closes the window after this frame, as if it was closed, and sets the exit code main returns (not 0: the run failed)
	void Close(int exitCode = 0);
	// The GPU was lost (RHI/DeviceLost.h): called once, after the frame it was seen in; then the loop ends. Exit code 3
	static constexpr int LostGpuExitCode = 3;
	void SetLostGpuHandler(std::function<void()> handler) { m_LostGpuHandler = std::move(handler); }
	int GetExitCode() const { return m_ExitCode; }

	// The file dialogs of the older scenes (new code: FileDialogs, which these call). filter: a Windows filter string.
	// initialDirectory (optional): the folder the dialog starts in
	std::wstring OpenFile(const wchar_t* filter = L"All\0*.*\0", const wchar_t* initialDirectory = nullptr) const;
	// defaultExtension (e.g. L"mscene", no dot): added to a typed file name without an extension
	std::wstring SaveFile(const wchar_t* filter = L"All\0*.*\0", const wchar_t* defaultExtension = nullptr, const wchar_t* initialDirectory = nullptr) const;

	static const char* GetConfigurationName();
	static const char* GetPlatformName();
	static const char* GetOSName(); // Windows, Linux or macOS
	static const char* GetArchitectureName(); // x64 or arm64, the one the executable was compiled for
	static const char* GetBuildConfig(); // Debug, RelWithDebInfo, Release or MinSizeRel, from CMake

	void CaptureScreenshot(const std::string& filePath);

private:
	// The steps of one frame, in Run's order (the events, the window's next image and its presentation are the window's)
	void Update();
	void BuildUserInterface();
	void Draw();
	void EndFrame();

	// The window has nothing to draw into any more, or it is back: no frame is made in between, as when it is minimized. The scene
	// and the GPU's resources stay
	void SetWindowGone(bool gone);
	void UpdatePaused();        // each frame, and at once when the system says so
	void UpdateLifecycleTest(); // --lose-window, --pause-app
	void TellLayers(AppLifecycle event);

	bool OnWindowClose(WindowCloseEvent& e);
	bool OnWindowResize(WindowResizeEvent& e);
	static void LogFrameStats(std::vector<float> frameTimes, float warmup); // --frame-stats, at exit

private:
	static Application* s_Instance;

	ApplicationSpecification m_Specification;
	ApplicationCommandLine m_CommandLine;
	int m_ExitCode = 0;
	std::function<void()> m_LostGpuHandler;
	std::unique_ptr<ApplicationClient> m_Client;
	std::string m_ProjectPath;

	AppScene* m_Scene = nullptr;
	RendererBasic* m_Renderer;

	// Hazel properties
	Window* m_Window;
	bool m_Minimized = false;
	bool m_WindowGone = false; // SetWindowGone
	bool m_Paused = false;     // IsPaused
	bool m_SystemPaused = false; // AppLifecycle::Pause
	bool m_HadFocus = false;   // since the start: a window that opens without the focus isn't paused for it
	LayerStack m_LayerStack;

	ImGuiLayer* m_ImGuiLayer = nullptr; // (none: a client without ImGui, see ApplicationClient::CreateImGuiLayer)

	std::chrono::steady_clock::time_point m_LoopStart, m_FrameStart; // when the main loop began, and this frame
	bool m_LastFrame = false; // --exit-after: the time is up, the next frame is the last
	float m_TimeStep = 0; // the last frame's time, in seconds, the layers' OnUpdate gets
	std::vector<float> m_FrameTimes; // --frame-stats: the frames' times in seconds, after the warmup

	SceneProperties m_SceneProperties;

};
