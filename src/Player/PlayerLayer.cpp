#include "PlayerLayer.h"

#include "PlayerProduct.h"

#include "Core/Application.h"
#include "Core/FrameLimiter.h"
#include "Core/Log.h"

#include "Renderer/Profiler.h"
#include "Renderer/Quality.h"
#include "Renderer/Renderer.h"
#include "Scene/SceneData.h"
#include "Scene/SceneLoader.h"

#include "RHI/GpuHealth.h"
#include "RHI/RHIDevice.h"

#include "Project/Project.h"

#include "Scripting/ScriptHost.h"

#include "UI/DebugOverlay.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>


PlayerLayer::PlayerLayer()
	: Layer("PlayerLayer")
{
}

void PlayerLayer::OnAttach()
{
	// The .NET runtime, started by now, has set its own filter for crashes
	if (Project::GetOpen() && Project::GetOpen()->Shipped)
	{
		PlayerProduct::InstallCrashHandler(*Project::GetOpen());
	}

	// --scene, else the project's start scene
	std::string scenePath = Application::Get()->GetCommandLine().ScenePath;
	if (const std::string& lost = Application::Get()->GetCommandLine().AfterLostGpu; !lost.empty())
	{
		scenePath = ProjectPaths::Resolve(lost); // the game goes on where the GPU was lost
	}
	if (scenePath.empty() && Project::GetOpen())
	{
		scenePath = ProjectPaths::Resolve(Project::GetOpen()->StartScene);
		if (scenePath.empty())
		{
			PlayerProduct::ShowFatalMessage("No scene to play: the project '" + Project::GetOpen()->Name + "' has no start scene.");
			Application::Get()->Close(1);
			return;
		}
	}
	if (scenePath.empty())
	{
		Log::GetLogger()->error("No scene to play: start the player with --project <file.mproject> or --scene <file.mscene>");
		Application::Get()->Close(1);
		return;
	}

	// What the game remembered from its last run, in the user's folder: the player's settings and the game's (the C# Settings
	// class), and its progress (SaveData). Without a project: for this run only. Before the scene: the quality level says how
	// large its textures are
	const Project* project = Project::GetOpen();
	m_Systems.OpenSettings(project ? GameSettings::GetUserFile(*project, GameSettings::SettingsFile) : std::string(),
		project ? GameSettings::GetUserFile(*project, GameSettings::SaveDataFile) : std::string());
	StartQuality();
	ApplyTextureDetail();

	std::string name, error;
	if (!SceneLoader::Open(scenePath, m_Scene, name, m_RenderSettings, error))
	{
		PlayerProduct::ShowFatalMessage("The scene '" + scenePath + "' could not be opened (" + error + "). Installing the game again may help.");
		Application::Get()->Close(1);
		return;
	}
	if (SceneData::FindPrimaryCamera(m_Scene) == NoEntity)
	{
		Log::GetLogger()->warn("Scene '{0}' has no camera: seen from the origin, looking along -Z", name);
	}
	Log::GetLogger()->info("Playing scene '{0}' from '{1}': {2} entities", name, scenePath, m_Scene.GetEntityCount());

	// The renderer draws it with the scene's render settings and a game's view (no grid, no selection, no debug view)
	Renderer::SetScene(&m_Scene, &m_RenderSettings, nullptr);

	// The project's scripts, then the game: the scripts' instances are made when it starts
	m_ScenePath = ProjectPaths::Normalize(scenePath);
	m_SceneName = name;
	Application::Get()->SetLostGpuHandler([this]() { PlayerProduct::SetLostGpuScene(ProjectPaths::ToStored(m_ScenePath)); });
	if (Application::Get()->GetCommandLine().DebugOverlay)
	{
		DebugOverlay::SetMode(DebugOverlayMode::Full);
		Log::GetLogger()->info("Debug overlay: shown (F3 hides it)");
	}
	GameSystems::LoadScripts();
	if (Project::GetOpen() && Project::GetOpen()->Shipped && !Project::GetOpen()->ScriptAssembly.empty() && !ScriptHost::IsGameAssemblyLoaded())
	{
		PlayerProduct::ShowFatalMessage("The game's scripts could not be started. Please install the game again.");
		m_Playing = false;
		Application::Get()->Close(1);
		return;
	}
	m_Input.SetMap(GameSystems::LoadInputMap());
	m_Systems.SetOnPhone(Application::Get()->GetCommandLine().OnPhone);
	m_Systems.SetSceneInfo(name, m_ScenePath);
	const PlayerSettings& player = m_Systems.GetSettings().GetPlayer();
	m_Resolution = player.Resolution.value_or(PlayerResolution());
	if (m_Resolution.Width > 0 && !Application::Get()->GetWindow()->IsFullscreen())
	{
		PlaceWindow(); // the player's window size, fitted to the monitor
	}
	UpdateDisplayState(); // the scripts' OnCreate may ask
	m_Systems.Begin(&m_Scene, &m_Input);
	m_Playing = true;
	BeginFirstFrames();
}

void PlayerLayer::BeginFirstFrames()
{
	m_FirstFramesOn = true;
	m_FirstFramesStart = std::chrono::steady_clock::now();
	m_FirstFramesUpdates = 0;
	m_FirstFramesSecond = 0;
	PlayerProduct::SetDurableLog(true);
}

void PlayerLayer::UpdateFirstFrames()
{
	constexpr uint32_t EachFrame = 5;  // frames logged one by one
	constexpr int Seconds = 10;        // then a line each second, until

	if (!m_FirstFramesOn)
	{
		return;
	}
	const uint32_t presented = m_FirstFramesUpdates++; // this update comes after that many frames
	const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_FirstFramesStart).count();
	const bool frameLine = presented >= 1 && presented <= EachFrame;
	const bool secondLine = presented > EachFrame && (int)elapsed > m_FirstFramesSecond;
	if (!frameLine && !secondLine && elapsed < Seconds)
	{
		return;
	}

	// The GPU's time of the last frame it measured, with its largest passes
	const Profiler::FrameResults& results = Profiler::GetResults();
	std::string gpu = "not measured yet";
	if (results.Valid)
	{
		std::vector<const Profiler::ScopeResult*> passes;
		for (const Profiler::ScopeResult& scope : results.Scopes)
		{
			if (scope.Depth == 0)
			{
				passes.push_back(&scope);
			}
		}
		std::sort(passes.begin(), passes.end(), [](const auto* a, const auto* b) { return a->GpuMs > b->GpuMs; });
		gpu = fmt::format("{0:.2f} ms", results.GpuMs);
		for (size_t i = 0; i < passes.size() && i < 3; i++)
		{
			gpu += fmt::format("{0}{1} {2:.2f}", i == 0 ? " (" : ", ", passes[i]->Name, passes[i]->GpuMs);
		}
		gpu += passes.empty() ? "" : ")";
	}
	const int limit = FrameLimiter::GetActiveLimit();
	const std::string reason = FrameLimiter::GetActiveReason();
	const std::string limitText = (limit > 0 ? std::to_string(limit) : std::string("off")) + (reason.empty() ? "" : " (" + reason + ")");
	if (frameLine)
	{
		Log::GetLogger()->info("First frames: frame {0} presented at {1:.2f} s; GPU {2}", presented, elapsed, gpu);
	}
	else
	{
		m_FirstFramesSecond = (int)elapsed;
		Log::GetLogger()->info("First frames: {0} in {1:.1f} s ({2:.0f} fps now); GPU {3}; frame rate limit {4}", presented, elapsed,
			Profiler::GetFps(), gpu, limitText);
	}
	if (elapsed >= Seconds)
	{
		m_FirstFramesOn = false;
		PlayerProduct::SetDurableLog(false);
	}
}

// A line each minute: a GPU that slows down as it gets hot, or loses its power, shows in the log of a player who has a problem
void PlayerLayer::LogEachMinute(float frameTime)
{
	if (m_FramesAfterLoad < 3)
	{
		m_FramesAfterLoad++;
		return;
	}
	const float scale = Renderer::GetRenderScale();
	m_Minute.LowestScale = std::min(m_Minute.LowestScale, scale);
	m_Minute.HighestScale = std::max(m_Minute.HighestScale, scale);
	m_Minute.Seconds += frameTime;
	m_Minute.Frames++;
	m_Minute.Longest = std::max(m_Minute.Longest, frameTime);
	const Profiler::FrameResults& results = Profiler::GetResults();
	if (results.Valid)
	{
		m_Minute.GpuMs += results.GpuMs;
		m_Minute.GpuFrames++;
	}
	if (m_Minute.Seconds < 60.0f)
	{
		RHI::GetGpuHealth(); // (the first call starts its readings)
		return;
	}
	LogMinute();
}

void PlayerLayer::LogMinute()
{
	const std::string health = RHI::TakeGpuHealthSummary();
	if (m_Minute.Seconds < 5.0f)
	{
		m_Minute = MinuteStats(); // (too short to say much)
		return;
	}
	const std::string time = m_Minute.Seconds < 60.0f ? std::to_string((int)m_Minute.Seconds) + " s" : "minute";
	const std::string scale = m_Minute.LowestScale < m_Minute.HighestScale ? fmt::format("{0:.0f} to {1:.0f}", m_Minute.LowestScale * 100.0f, m_Minute.HighestScale * 100.0f) :
		fmt::format("{0:.0f}", m_Minute.HighestScale * 100.0f);
	const int limit = FrameLimiter::GetActiveLimit();
	const std::string reason = FrameLimiter::GetActiveReason();
	Log::GetLogger()->info("The last {8}: {0:.0f} fps, the longest frame {1:.0f} ms, GPU {2:.1f} ms a frame; {3}, render scale {4} %, frame rate limit {5}{6}{7}",
		(double)m_Minute.Frames / m_Minute.Seconds, m_Minute.Longest * 1000.0f, m_Minute.GpuFrames ? m_Minute.GpuMs / m_Minute.GpuFrames : 0.0,
		GetQualityTierName(Renderer::GetQualityTier()), scale, limit > 0 ? std::to_string(limit) : std::string("off"),
		reason.empty() ? "" : " (" + reason + ")", FrameLimiter::IsOnBattery() ? ", on battery" : "", time);
	if (!health.empty())
	{
		Log::GetLogger()->info("The last {0}: {1}", time, health);
	}
	m_Minute = MinuteStats();
}

void PlayerLayer::SetQuality(QualityTier tier, const char* why)
{
	if (tier == QualityTier::Auto)
	{
		const QualityGPU gpu = Renderer::GetQualityGPU();
		tier = Quality::ChooseTier(gpu);
		Log::GetLogger()->info("Quality: {0}, {1} (chosen for this GPU: {2}): {3}", GetQualityTierName(tier), why, Quality::DescribeChoice(gpu),
			Quality::Describe(tier));
	}
	else
	{
		Log::GetLogger()->info("Quality: {0}, {1}: {2}", GetQualityTierName(tier), why, Quality::Describe(tier));
	}
	Renderer::SetQualityTier(tier);
}

void PlayerLayer::SetRenderScale(float scale)
{
	// --render-scale holds for the run
	const float option = Application::Get()->GetCommandLine().RenderScale;
	Renderer::SetRenderScale(option > 0.0f ? option : scale);
	Log::GetLogger()->info("Render scale: {0:.0f} %, {1}", Renderer::GetRenderScale() * 100.0f,
		option > 0.0f ? "as --render-scale asks" : scale > 0.0f ? "the player's choice" : "the quality level's");
}

void PlayerLayer::ApplyTextureDetail()
{
	const std::string& option = Application::Get()->GetCommandLine().TextureDetail; // holds for the run
	Renderer::SetReducedTextures(option.empty() ? Quality::HasReducedTextures(Renderer::GetQualityTier()) : option == "reduced");
}

void PlayerLayer::StartQuality()
{
	StartQualityTier();
	SetRenderScale(m_Systems.GetSettings().GetPlayer().RenderScale.value_or(0.0f)); // (after the tier: the log's number is its)
}

void PlayerLayer::StartQualityTier()
{
	const std::string& option = Application::Get()->GetCommandLine().Quality;
	QualityTier tier = QualityTier::Auto;
	if (!option.empty())
	{
		if (FindQualityTier(option, tier))
		{
			SetQuality(tier, "as --quality asks");
			return;
		}
		Log::GetLogger()->warn("--quality {0}: none of MobileLow, Mobile, Low, Medium, High, Ultra, Auto", option);
	}
	if (const std::optional<QualityTier>& chosen = m_Systems.GetSettings().GetPlayer().Quality)
	{
		SetQuality(*chosen, "the player's choice");
		return;
	}
	const Project* project = Project::GetOpen();
	SetQuality(project ? project->Build.DefaultQuality : QualityTier::Auto, "the project's default");
}

// The sizes for fullscreen of the display the window is on, largest first, each once: those of its own shape (a 16:9 monitor's
// 16:9 sizes; the others would be stretched or shown with black bars), at least 1024 wide
static std::vector<PlayerResolution> GetDisplayResolutions(Window* window)
{
	std::vector<PlayerResolution> resolutions;
	const DisplayMode own = window->GetDisplayMode();
	const float aspect = own.Height > 0 ? (float)own.Width / (float)own.Height : 0.0f;
	for (const DisplayMode& mode : window->GetDisplayModes())
	{
		const PlayerResolution resolution{ mode.Width, mode.Height };
		const bool shape = aspect <= 0.0f || std::abs((float)mode.Width / (float)std::max(mode.Height, 1u) - aspect) < 0.02f;
		if (shape && mode.Width >= 1024 && std::find(resolutions.begin(), resolutions.end(), resolution) == resolutions.end())
		{
			resolutions.push_back(resolution);
		}
	}
	if (resolutions.empty() && own.Width > 0)
	{
		resolutions.push_back(PlayerResolution{ own.Width, own.Height });
	}
	std::sort(resolutions.begin(), resolutions.end(), [](const PlayerResolution& a, const PlayerResolution& b)
	{
		return a.Width != b.Width ? a.Width > b.Width : a.Height > b.Height;
	});
	return resolutions;
}

// The largest of the sizes (largest first) no larger than the one wanted; none: the smallest
static PlayerResolution FitResolution(const std::vector<PlayerResolution>& sizes, const PlayerResolution& wanted)
{
	for (const PlayerResolution& size : sizes)
	{
		if (size.Width <= wanted.Width && size.Height <= wanted.Height)
		{
			return size;
		}
	}
	return sizes.empty() ? wanted : sizes.back();
}

std::vector<PlayerResolution> PlayerLayer::GetWindowResolutions() const
{
	Window* window = Application::Get()->GetWindow();
	std::vector<PlayerResolution> fitting;
	const WindowRect area = window->GetDisplayWorkArea();
	for (const PlayerResolution& size : GetDisplayResolutions(window))
	{
		if ((int)size.Width + m_WindowFrame.x + m_WindowFrame.z <= area.Width && (int)size.Height + m_WindowFrame.y + m_WindowFrame.w <= area.Height)
		{
			fitting.push_back(size);
		}
	}
	return fitting;
}

void PlayerLayer::PlaceWindow()
{
	Window* window = Application::Get()->GetWindow();
	const Project* project = Project::GetOpen();
	PlayerResolution size{ project ? project->Window.Width : 1280u, project ? project->Window.Height : 720u };
	if (m_Resolution.Width > 0)
	{
		size = FitResolution(GetWindowResolutions(), m_Resolution);
	}
	// Centered in the work area (the screen without the taskbar), its title bar inside it
	const WindowRect area = window->GetDisplayWorkArea();
	const int outerWidth = (int)size.Width + m_WindowFrame.x + m_WindowFrame.z;
	const int outerHeight = (int)size.Height + m_WindowFrame.y + m_WindowFrame.w;
	window->SetWindowed({ area.X + std::max(0, (area.Width - outerWidth) / 2) + m_WindowFrame.x,
		area.Y + std::max(0, (area.Height - outerHeight) / 2) + m_WindowFrame.y, (int)size.Width, (int)size.Height });
	Log::GetLogger()->info("Player: a window, {0}x{1}; Alt+Enter or F11: fullscreen", size.Width, size.Height);
}

void PlayerLayer::UpdateDisplayState()
{
	Window* window = Application::Get()->GetWindow();
	const void* display = window->GetDisplay();
	const bool fullscreen = window->IsFullscreen();
	bool frameChanged = false;
	if (!fullscreen)
	{
		const glm::ivec4 frame = window->GetFrameSize();
		frameChanged = frame.y > 0 && frame != m_WindowFrame;
		if (frameChanged)
		{
			m_WindowFrame = frame;
		}
	}
	if (display != m_ResolutionsDisplay || fullscreen != m_ResolutionsFullscreen || frameChanged || !m_HasResolutions)
	{
		m_HasResolutions = true;
		m_ResolutionsDisplay = display;
		m_ResolutionsFullscreen = fullscreen;
		m_Resolutions = fullscreen ? GetDisplayResolutions(window) : GetWindowResolutions();
	}
	// The size in use: fullscreen's video mode; a window's own size when it is one of the list, else the player's choice as
	// the window would have it
	PlayerResolution resolution = m_Resolution;
	const DisplayMode mode = window->GetDisplayMode();
	if (fullscreen && mode.Width > 0)
	{
		resolution = PlayerResolution{ mode.Width, mode.Height };
	}
	else if (!fullscreen)
	{
		const PlayerResolution own{ window->GetWidth(), window->GetHeight() };
		resolution = std::find(m_Resolutions.begin(), m_Resolutions.end(), own) != m_Resolutions.end() || resolution.Width == 0 ? own :
			FitResolution(m_Resolutions, resolution);
	}
	// VSync stops at the display's refresh rate: a frame rate limit at or above it is left to VSync
	// (the mode in use: a script may have chosen another one than the setting's, see DisplayTest)
	const RHI::Swapchain* swapchain = RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr;
	const bool waitsForDisplay = swapchain && (swapchain->GetPresentMode() == RHI::PresentMode::VSync || swapchain->GetPresentMode() == RHI::PresentMode::VSyncRelaxed);
	FrameLimiter::SetVSyncRate(waitsForDisplay ? mode.RefreshRate : 0);
	m_Systems.SetDisplayState(m_Resolutions, resolution, window->IsVSync(), Renderer::GetQualityTier(),
		Renderer::GetRenderScale(), Renderer::IsRayTracingSupported());
}

void PlayerLayer::ApplyPlayerRequests()
{
	PlayerResolution resolution;
	if (m_Systems.TakeResolutionRequest(resolution) && resolution != m_Resolution)
	{
		m_Resolution = resolution;
		if (Application::Get()->GetWindow()->IsFullscreen())
		{
			SetFullscreen(true); // at the new size now
		}
		else
		{
			PlaceWindow(); // the window at the new size
		}
	}
	bool vsync = false;
	if (m_Systems.TakeVSyncRequest(vsync) && vsync != Application::Get()->GetWindow()->IsVSync())
	{
		Application::Get()->GetWindow()->SetVSync(vsync);
		Log::GetLogger()->info("Player: VSync {0}", vsync ? "on" : "off");
	}
	int limit = 0, batteryLimit = 0;
	if (m_Systems.TakeFrameRateLimitRequest(limit, batteryLimit))
	{
		if (Application::Get()->GetCommandLine().FrameRateLimit < 0) // --fps-limit holds for the run
		{
			FrameLimiter::SetLimit(limit);
		}
		FrameLimiter::SetBatteryLimit(batteryLimit);
		Log::GetLogger()->info("Player: frame rate limit {0}, on battery {1}", limit > 0 ? std::to_string(limit) : std::string("off"),
			batteryLimit > 0 ? std::to_string(batteryLimit) : std::string("as plugged in"));
	}
	QualityTier tier = QualityTier::Auto;
	if (m_Systems.TakeQualityRequest(tier))
	{
		SetQuality(tier, tier == QualityTier::Auto ? "the player chose automatic" : "the player's choice");
	}
	float renderScale = 0.0f;
	if (m_Systems.TakeRenderScaleRequest(renderScale))
	{
		SetRenderScale(renderScale);
	}
}

void PlayerLayer::OnDetach()
{
	if (m_Playing)
	{
		Log::GetLogger()->info("Game loop: {0} frames, {1} fixed steps, {2:.2f} s of game time", m_GameLoop.GetFrameCount(),
			m_GameLoop.GetFixedStepCount(), m_GameLoop.GetGameTime());
	}

	m_Input.Reset(Application::Get()->GetWindow()->GetHandle()); // the mouse given back
	Renderer::SetDebugOverlay(false);
	m_Systems.Begin(nullptr, nullptr);

	// The application waited for the device: no frame in flight draws the scene's models any more
	Renderer::SetScene(nullptr, nullptr, nullptr);
	m_Scene.Clear();
}

void PlayerLayer::OnLifecycle(AppLifecycle event)
{
	if (event == AppLifecycle::Pause && m_Playing)
	{
		m_Systems.SaveFiles();
	}
}

void PlayerLayer::OnUpdate(Timestep ts)
{
	if (!m_Playing)
	{
		return; // the scene could not be opened: the player is closing
	}
	if (Application::Get()->GetCommandLine().CrashTest == "frame")
	{
		PlayerProduct::Crash("frame");
	}
	if (const std::string& test = Application::Get()->GetCommandLine().CrashTest; !m_GpuLostForTest && (test == "gpu" || test == "gpu-restart") &&
		m_GameLoop.GetFrameCount() > 120)
	{
		m_GpuLostForTest = true;
		Log::GetLogger()->info("The GPU is lost now (--crash-test {0})", test);
		RHI::GetDevice()->LoseForTest();
	}
	UpdateFirstFrames();

	// Input (the window is the game: it has input while it has the focus), the game, then the camera where the game put the
	// camera entity
	void* window = Application::Get()->GetWindow()->GetHandle();
	UpdateFullscreenKeys(window);
	const bool paused = Application::Get()->IsPaused(); // the game stands still, its picture stays
	const bool focused = !paused && Application::Get()->GetWindow()->IsInFocus();
	// The window's back buffers' size (the RHI swapchain's)
	RHI::Swapchain* swapchain = RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr;
	const uint32_t viewWidth = swapchain ? swapchain->GetDesc().BackBufferWidth : (uint32_t)Application::Get()->GetWindow()->GetWidth();
	const uint32_t viewHeight = swapchain ? swapchain->GetDesc().BackBufferHeight : (uint32_t)Application::Get()->GetWindow()->GetHeight();
	const glm::vec2 viewSize((float)viewWidth, (float)viewHeight);

	// The game UI gets the mouse and the fingers first: the buttons it holds are released for the game's actions
	UIPointer pointer;
	std::vector<InputTouch> touches;
	// The cursor and the fingers are in the window's units, the view in the framebuffer's pixels (more of them on a Retina display)
	const glm::vec2 windowSize((float)Application::Get()->GetWindow()->GetWidth(), (float)Application::Get()->GetWindow()->GetHeight());
	if (focused && windowSize.x > 0.0f && windowSize.y > 0.0f)
	{
		const glm::vec2 scale = viewSize / windowSize;
		touches = InputBackend::Get().GetTouches();
		for (InputTouch& touch : touches)
		{
			touch.Position *= scale;
			touch.Delta *= scale;
		}
		if (!m_Input.IsMouseCaptured())
		{
			pointer.Position = glm::vec2(InputBackend::Get().GetMousePosition(window)) * scale;
			pointer.Inside = pointer.Position.x >= 0.0f && pointer.Position.y >= 0.0f && pointer.Position.x < viewSize.x &&
				pointer.Position.y < viewSize.y;
		}
	}
	pointer.Buttons = InputBackend::Get().ReadMouseButtons(window);
	m_Input.SetBlockedMouseButtons(m_Systems.UpdateUIPointer(pointer, touches, viewSize));
	m_Input.Update(window, focused, ts.GetSeconds());
	m_Systems.SetFullscreenState(Application::Get()->GetWindow()->IsFullscreen());
	UpdateDisplayState();
	if (!paused)
	{
		m_GameLoop.Frame(ts.GetSeconds(), &m_Systems);
		LogEachMinute(ts.GetSeconds());
	}
	// Menus and a paused game need no more than 60 frames a second (not in a run that measures frames, or with --fps-limit)
	const ApplicationCommandLine& options = Application::Get()->GetCommandLine();
	FrameLimiter::SetMenuShown((paused || m_GameLoop.GetTimeScale() == 0.0f || m_Systems.IsMenuShown()) && options.FrameRateLimit < 0 && options.FrameStatsWarmup < 0.0f);
	// The render scale, while automatic, follows the GPU's speed (not in a run that measures frames, unless it measures this)
	Renderer::SetAutoRenderScale(options.FrameStatsWarmup < 0.0f || options.SlowGpu > 1.0f ? FrameLimiter::GetWantedFrameRate() : 0);
	Renderer::SetGameTime(true, paused ? 0.0f : m_GameLoop.GetTimeScale()); // the particles move on the game's time
	bool fullscreen = false;
	if (m_Systems.TakeFullscreenRequest(fullscreen) && fullscreen != Application::Get()->GetWindow()->IsFullscreen())
	{
		SetFullscreen(fullscreen); // Application.Fullscreen (a Settings menu)
	}
	ApplyPlayerRequests();
	if (m_Systems.TakeQuit())
	{
		Application::Get()->GetWindow()->SetShouldClose(true); // as if the window was closed: this frame is the last
	}
	// The scene last: the game systems start anew with it, and what a script asked for in the same frame would be lost. The
	// quality level chosen then counts for it
	std::string load;
	if (m_Systems.TakeSceneLoad(load))
	{
		UpdateDisplayState();
		LoadScene(load.empty() ? m_ScenePath : load);
	}

	// The view fills the window: the camera's aspect ratio follows it (the swapchain's size, in pixels)
	Renderer::SetViewportSize(viewWidth, viewHeight);

	// The view of the primary game camera (a script may have switched it), with its lens
	const EntityID cameraEntity = SceneData::FindPrimaryCamera(m_Scene);
	if (cameraEntity != NoEntity)
	{
		SceneData::PlaceGameCamera(m_Camera, m_Scene, cameraEntity);
	}
	// The view models (Shooter E2) with that camera's View Model Field of View
	const CameraComponent* lens = cameraEntity != NoEntity ? m_Scene.TryGet<CameraComponent>(cameraEntity) : nullptr;
	Renderer::SetViewModelView(lens != nullptr, lens ? lens->ViewModelFieldOfView : CameraComponent().ViewModelFieldOfView);
	Renderer::SetDetailZoom(lens ? lens->DetailZoom() : 1.0f); // the levels of detail as its zoom sees them (E10)
	UpdateDebugOverlay(window);
}

void PlayerLayer::UpdateDebugOverlay(void* window)
{
	const bool f3 = InputBackend::Get().IsKeyDown(window, KeyCode::F3);
	if (f3 && !m_F3Down)
	{
		DebugOverlay::Toggle();
		Log::GetLogger()->info(DebugOverlay::GetMode() == DebugOverlayMode::Full ? "Debug overlay: shown (F3 hides it)" : "Debug overlay: hidden");
	}
	m_F3Down = f3;
	if (DebugOverlay::GetMode() == DebugOverlayMode::Hidden)
	{
		Renderer::SetDebugOverlay(false);
		return;
	}
	// Pixels per point of the display the window is on (2 on a Retina display, 1.5 at 150% scaling on Windows)
	const float scale = Application::Get()->GetWindow()->GetContentScale();
	const DebugOverlayGame game = DebugOverlayGame::Gather(m_GameLoop, m_Systems, m_Scene, m_SceneName);
	const Project* project = Project::GetOpen(); // (a game's scenes are its project's)
	Renderer::SetDebugOverlay(true, &game, scale, "", project ? project->Name : std::string());
}

void PlayerLayer::LoadScene(const std::string& path)
{
	const auto start = std::chrono::steady_clock::now();
	Renderer::WaitIdle(); // the scene's models may still be drawn by frames in flight
	ApplyTextureDetail(); // (the player may have chosen another quality level since the last scene)
	std::string name, error;
	RenderSettings settings;
	if (!SceneLoader::Open(path, m_Scene, name, settings, error))
	{
		Log::GetLogger()->error("Scene.Load: '{0}' could not be opened: {1} (the game goes on in this scene)", ProjectPaths::ToStored(path), error);
		return;
	}
	m_RenderSettings = settings;
	m_ScenePath = ProjectPaths::Normalize(path);
	m_SceneName = name;
	LogMinute(); // (a minute of one scene)
	m_FramesAfterLoad = 0;
	Renderer::OnSceneReplaced(); // what the probes gathered belongs to the scene that went
	m_Systems.SetSceneInfo(name, m_ScenePath);
	m_Systems.Restart();
	Log::GetLogger()->info("Scene.Load: scene '{0}' from '{1}': {2} entities, {3:.0f} ms", name, ProjectPaths::ToStored(m_ScenePath),
		m_Scene.GetEntityCount(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	BeginFirstFrames();
}

// A key's press: down now, up in the last frame
static bool WasPressed(void* window, KeyCode key, bool& wasDown)
{
	const bool down = InputBackend::Get().IsKeyDown(window, key);
	const bool pressed = down && !wasDown;
	wasDown = down;
	return pressed;
}

void PlayerLayer::UpdateFullscreenKeys(void* window)
{
	const bool fullscreen = Application::Get()->GetWindow()->IsFullscreen();
	const bool alt = InputBackend::Get().IsKeyDown(window, KeyCode::LeftAlt) || InputBackend::Get().IsKeyDown(window, KeyCode::RightAlt);
	const bool enter = WasPressed(window, KeyCode::Enter, m_EnterDown);
	const bool f11 = WasPressed(window, KeyCode::F11, m_F11Down);
	const bool escape = WasPressed(window, KeyCode::Escape, m_EscapeDown);
	const bool shift = InputBackend::Get().IsKeyDown(window, KeyCode::LeftShift) || InputBackend::Get().IsKeyDown(window, KeyCode::RightShift);
	const bool shiftF1 = WasPressed(window, KeyCode::F1, m_F1Down) && shift;
	if ((alt && enter) || f11)
	{
		SetFullscreen(!fullscreen);
	}
	else if (shiftF1)
	{
		// Always the mouse back to the user, whatever the game binds (as in the editor): a game that binds Escape and has
		// no pause menu to free the cursor would otherwise keep it. A click in the window gives it to the game again
		if (m_Input.IsMouseCaptured())
		{
			m_Input.ReleaseMouseUntilClick();
		}
	}
	else if (escape && !m_Input.GetMap().BindsKey(KeyCode::Escape))
	{
		// First the mouse back to the user (a click in the window gives it to the game again), then out of fullscreen
		if (m_Input.IsMouseCaptured())
		{
			m_Input.ReleaseMouseUntilClick();
		}
		else if (m_Systems.IsOnPhone())
		{
			Application::Get()->GetWindow()->Minimize(); // (Back, in a game that doesn't ask for it)
		}
		else if (fullscreen)
		{
			SetFullscreen(false);
		}
	}
}

void PlayerLayer::SetFullscreen(bool fullscreen)
{
	if (fullscreen && Application::Get()->GetCommandLine().Background)
	{
		return; // --background: always a window
	}
	m_Systems.EditSettings().EditPlayer().Fullscreen = fullscreen; // the player's choice (the keys', a Settings menu's)
	if (fullscreen)
	{
		// On the monitor the window is on, at the player's resolution when the monitor has it (the highest refresh rate of
		// that size), else at the monitor's own
		Window* window = Application::Get()->GetWindow();
		DisplayMode mode = window->GetDisplayMode();
		if (m_Resolution.Width > 0)
		{
			bool found = false;
			for (const DisplayMode& other : window->GetDisplayModes())
			{
				if (other.Width == m_Resolution.Width && other.Height == m_Resolution.Height && (!found || other.RefreshRate > mode.RefreshRate))
				{
					mode = other;
					found = true;
				}
			}
		}
		window->SetFullscreenMode(mode);
		Log::GetLogger()->info("Player: fullscreen, {0}x{1} at {2} Hz", mode.Width, mode.Height, mode.RefreshRate);
	}
	else
	{
		// The player's window size (or the project's), centered on the monitor it was on
		PlaceWindow();
	}
}

void PlayerLayer::Draw()
{
	Renderer::Draw(&m_Camera);
}
