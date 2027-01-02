// Play mode (docs/engine/Game_Engine_Runtime_Guide.html, 1.5): Play, Simulate, Pause, Step and Stop, and their toolbar
//
// The game runs on s_Scene, the scene every panel and the renderer show, so they all show the running game; the edited
// scene waits in a copy (s_EditedScene) and comes back at Stop. It is the same as running the game on a copy: nothing the
// game does reaches the edited scene. While the game runs, the view is the scene's camera entity, the game loop runs once
// per frame, and the viewport belongs to the game (no camera flying, picking or gizmo). Paused, the game loop stops and
// the viewport is the editor's again: fly around, select, inspect, Step one frame at a time.
//
// Input (2.3): the game gets the keyboard, the mouse and the gamepads only while the Viewport panel has the focus (a click
// on it gives it). The mouse is captured only when the game asks for it; Escape while it is captured, and Shift+F1 always,
// give the focus, and so the mouse, back to the editor (a game that binds Escape gets the press too; with the cursor free,
// its Escape is the game's alone).
//
// Simulate (3.7): the same copy of the scene and the same game loop, with physics but without the game's logic (the input
// test and the scripts) and without input. The view stays the editor's camera and the viewport keeps its tools
// (select, gizmo, the Inspector shows the bodies moving), as while paused. At Stop the view stays where it is.
//
// Scripts (4.5): a script that throws pauses Play, with a notification (the exception is in the log with its file and
// line), so the scene is there to look at as it was. Play on, or Step, carries on.
//
// Scene.Load (6.2): another scene's file opened into s_Scene at the end of the frame, and the game goes on in it; the
// edited scene still waits in its copy. Scene.Reload of the scene Play started with takes it from that copy, as it was at
// Play (unsaved changes too), without loading its models again.


#include "Audio/AudioEngine.h"

#include "Renderer/DebugDraw.h"
#include "Renderer/Quality.h"
#include "Renderer/Renderer.h"
#include "Scene/SceneData.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneSerializer.h"

#include "Core/Application.h"
#include "Core/FrameLimiter.h"
#include "Core/Log.h"
#include "Core/ResourceManager.h"

#include "Project/Project.h"

#include "RHI/RHIDevice.h"

#include "Scripting/ScriptHost.h"

#include "UI/DebugOverlay.h"

#include "Renderer/Resources/Model.h"

#include "imgui.h"
#include "imgui_internal.h" // the menu bar's rectangle

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>


#include "EditorState.h"


using namespace SceneData;

// What the toolbar asked for, done at the start of the next frame (the renderer may be drawing the scene now)
enum class PlayRequest { None, Play, Simulate, Step, Stop };
static PlayRequest s_PlayRequest = PlayRequest::None;

// Edit: no game; Play: the game; Simulate: physics only, in the editor's view. Play and Simulate can be paused.
enum class PlayState { Edit, Play, Simulate };
static PlayState s_PlayState = PlayState::Edit;
static bool s_Paused = false;
static GameLoop s_GameLoop;
static GameSystems s_GameSystems;
static InputSystem s_GameInput;
static bool s_GameViewportFocused = false; // the Viewport panel had the focus in the last frame: the game gets input
static GLFWwindow* s_GameWindow = nullptr;  // the OS window the Viewport panel is in (the main one, or its own when dragged out)
bool s_PlayOnPhone = false;
static UIPointer s_GamePointer;             // the mouse over the Viewport panel's image, for the game's UI (SetGamePointer)
static glm::vec2 s_GameViewSize = glm::vec2(1280.0f, 720.0f);
static bool s_FocusViewport = false;       // Play: the Viewport panel gets the focus, so the game has input at once
static uint64_t s_ScriptExceptionsSeen = 0; // Play pauses when a script throws: the ones it paused for already
// Edit: the scene's animators in their entry states, as the game starts them (else a model would show its file's own
// clip, a walk where the game begins idle). The game's own animators take over at Play
static SceneAnimation s_EditAnimation;

// The edited scene while the game runs: the scene, its render settings, and the matrices of its models' meshes. The
// models are shared with the game (CopyFrom doesn't load them again), and a part's transform is written into its mesh
// (the renderer's ApplyPartTransforms, the gizmo), so the meshes' matrices are kept too.
static Scene s_EditedScene;
static RenderSettings s_EditedRenderSettings;
static std::vector<std::pair<Ref<Model>, std::vector<glm::mat4>>> s_EditedMeshTransforms;
static std::string s_EditedSceneText; // the edited scene as text: at Stop, the scene that came back must be the same
static std::string s_PlayedScenePath; // a scene the game loaded (Scene.Load), empty: the edited one
static std::string s_PlayedSceneName; // the scene the game plays: the edited one's name, or the one Scene.Load opened

// The game's view: the editor's view options without the grid and the selection's overlays
static ViewOptions s_GameViewOptions;

const std::string& GetEditedSceneText()
{
	return s_EditedSceneText;
}

bool IsPlaying()
{
	return s_PlayState != PlayState::Edit;
}

const std::string& GetPlayedSceneName()
{
	return IsPlaying() && !s_PlayedSceneName.empty() ? s_PlayedSceneName : s_SceneName;
}

std::string GetPlayedScenePath()
{
	return IsPlaying() && !s_PlayedScenePath.empty() ? s_PlayedScenePath : s_SceneFilePath;
}

bool IsSimulating()
{
	return s_PlayState == PlayState::Simulate;
}

bool IsGameRunning()
{
	return s_PlayState == PlayState::Play && !s_Paused;
}

void RequestPlay()
{
	s_PlayRequest = PlayRequest::Play;
}

void RequestSimulate()
{
	s_PlayRequest = PlayRequest::Simulate;
}

void RequestStop()
{
	s_PlayRequest = PlayRequest::Stop;
}

bool RefusedWhilePlaying(const char* what)
{
	if (!IsPlaying())
	{
		return false;
	}
	ShowNotification(std::string(what) + " isn't possible while the game runs: Stop first", true);
	return true;
}

// The editor's view when Play started: back at Stop (6.3)
static SceneSerializer::EditorView s_ViewBeforePlay;

// The view models (Shooter E2) are drawn as such while Play shows the primary game camera, with its View Model Field of
// View; in Edit and Simulate (the editor's view) as any model
static void UpdateViewModelView()
{
	const EntityID cameraEntity = s_PlayState == PlayState::Play ? FindPrimaryCamera(s_Scene) : NoEntity;
	const CameraComponent* lens = cameraEntity != NoEntity ? s_Scene.TryGet<CameraComponent>(cameraEntity) : nullptr;
	Renderer::SetViewModelView(lens != nullptr, lens ? lens->ViewModelFieldOfView : CameraComponent().ViewModelFieldOfView);
	// The levels of detail as the game camera's zoom sees them (E10); the editor's view: as they are
	Renderer::SetDetailZoom(lens ? lens->DetailZoom() : 1.0f);
}

// The view of the primary game camera, with its lens: the game's view (none: the editor's view stays)
static void PlaceGameCamera(Camera* camera)
{
	const EntityID cameraEntity = FindPrimaryCamera(s_Scene);
	if (cameraEntity != NoEntity)
	{
		SceneData::PlaceGameCamera(*camera, s_Scene, cameraEntity);
	}
}

static std::string SerializeScene()
{
	return SceneSerializer::Serialize(s_Scene, s_SceneName, s_RenderSettings);
}

// The quality tier the Viewport is drawn with while the game runs (Quality.Level, the player's choice; Auto: the GPU's)
static void SetPlayQuality(QualityTier tier)
{
	const QualityTier drawn = tier == QualityTier::Auto ? Quality::ChooseTier(Renderer::GetQualityGPU()) : tier;
	Renderer::SetQualityTier(drawn);
	Log::GetLogger()->info("Play: quality {0}{1}: {2}", GetQualityTierName(drawn), tier == QualityTier::Auto ? " (chosen for this GPU)" : "",
		Quality::Describe(drawn));
}

// The display's settings in the editor's Play (Outpost's Settings menu; the user, 2026-12-26): Play starts with the editor's
// own, not the ones saved for the player's window, and what the game sets from then on is in force until Stop, which puts
// the editor's back. Fullscreen is the Viewport's (F11). The resolution stays the Viewport's size: only a window or a
// monitor of the game's own has one to choose
struct DisplayBeforePlay
{
	RHI::PresentMode PresentMode = RHI::PresentMode::Mailbox;
	int FrameRateLimit = 0, BatteryFrameRateLimit = 0;
	bool Fullscreen = false;
	bool PresentModeChanged = false, LimitsChanged = false, FullscreenChanged = false; // by the game
};
static DisplayBeforePlay s_DisplayBeforePlay;

static RHI::Swapchain* GetSwapchain()
{
	return RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr;
}

static bool WaitsForDisplay(RHI::PresentMode mode)
{
	return mode == RHI::PresentMode::VSync || mode == RHI::PresentMode::VSyncRelaxed;
}

static void KeepDisplay()
{
	s_DisplayBeforePlay = DisplayBeforePlay();
	if (const RHI::Swapchain* swapchain = GetSwapchain())
	{
		s_DisplayBeforePlay.PresentMode = swapchain->GetPresentMode();
	}
	s_DisplayBeforePlay.FrameRateLimit = FrameLimiter::GetLimit();
	s_DisplayBeforePlay.BatteryFrameRateLimit = FrameLimiter::GetBatteryLimit();
	s_DisplayBeforePlay.Fullscreen = s_ViewportFullscreen;
}

static void RestoreDisplay()
{
	RHI::Swapchain* swapchain = GetSwapchain();
	if (s_DisplayBeforePlay.PresentModeChanged && swapchain)
	{
		swapchain->SetPresentMode(s_DisplayBeforePlay.PresentMode);
	}
	if (s_DisplayBeforePlay.LimitsChanged)
	{
		FrameLimiter::SetLimit(s_DisplayBeforePlay.FrameRateLimit);
		FrameLimiter::SetBatteryLimit(s_DisplayBeforePlay.BatteryFrameRateLimit);
	}
	FrameLimiter::SetVSyncRate(0);
	if (s_DisplayBeforePlay.FullscreenChanged)
	{
		SetViewportFullscreen(s_DisplayBeforePlay.Fullscreen);
	}
	if (s_DisplayBeforePlay.PresentModeChanged || s_DisplayBeforePlay.LimitsChanged || s_DisplayBeforePlay.FullscreenChanged)
	{
		// (the mode asked for: WebGPU's swapchain has it from the next frame on)
		const bool vsync = swapchain && WaitsForDisplay(s_DisplayBeforePlay.PresentModeChanged ? s_DisplayBeforePlay.PresentMode : swapchain->GetPresentMode());
		Log::GetLogger()->info("Stop: the editor's display settings are back: VSync {0}, frame rate limit {1}", vsync ? "on" : "off", FrameLimiter::GetLimit());
	}
	s_DisplayBeforePlay = DisplayBeforePlay();
}

// Application.VSync, the frame rate limits and Application.Fullscreen, as the game asked for them this frame
static void ApplyDisplayRequests()
{
	bool vsync = false;
	RHI::Swapchain* swapchain = GetSwapchain();
	if (s_GameSystems.TakeVSyncRequest(vsync) && swapchain && vsync != WaitsForDisplay(swapchain->GetPresentMode()))
	{
		s_DisplayBeforePlay.PresentModeChanged = true;
		if (!vsync && !WaitsForDisplay(s_DisplayBeforePlay.PresentMode))
		{
			swapchain->SetPresentMode(s_DisplayBeforePlay.PresentMode);
		}
		else
		{
			swapchain->SetVSync(vsync);
		}
		Log::GetLogger()->info("Play: VSync {0} until Stop", vsync ? "on" : "off");
	}
	int limit = 0, batteryLimit = 0;
	if (s_GameSystems.TakeFrameRateLimitRequest(limit, batteryLimit))
	{
		s_DisplayBeforePlay.LimitsChanged = true;
		FrameLimiter::SetLimit(limit);
		FrameLimiter::SetBatteryLimit(batteryLimit);
		Log::GetLogger()->info("Play: frame rate limit {0}, on battery {1}, until Stop", limit > 0 ? std::to_string(limit) : std::string("off"),
			batteryLimit > 0 ? std::to_string(batteryLimit) : std::string("as plugged in"));
	}
	bool fullscreen = false;
	if (s_GameSystems.TakeFullscreenRequest(fullscreen) && fullscreen != s_ViewportFullscreen)
	{
		s_DisplayBeforePlay.FullscreenChanged = true;
		SetViewportFullscreen(fullscreen);
		Log::GetLogger()->info("Play: the Viewport {0} (F11 too)", fullscreen ? "fills the monitor until Stop" : "is in its panel");
	}
	PlayerResolution resolution;
	if (s_GameSystems.TakeResolutionRequest(resolution))
	{
		Log::GetLogger()->info("Application.Resolution = {0} x {1}: kept for the player (the editor's Play has the Viewport's size)",
			resolution.Width, resolution.Height);
	}
}

// The scripts' view of the display in the editor's Play: no resolutions to choose (the game is in the Viewport)
static void UpdatePlayDisplayState()
{
	const RHI::Swapchain* swapchain = GetSwapchain();
	const bool vsync = swapchain && WaitsForDisplay(swapchain->GetPresentMode());
	FrameLimiter::SetVSyncRate(vsync ? Renderer::GetDisplayRefreshRate() : 0); // (a limit at or above it is left to VSync)
	s_GameSystems.SetFullscreenState(s_ViewportFullscreen);
	s_GameSystems.SetDisplayState({}, PlayerResolution(), vsync, Renderer::GetQualityTier(), Renderer::GetRenderScale(),
		Renderer::IsRayTracingSupported());
}

static void StartPlay(Camera* camera, PlayState state)
{
	ClearConsoleIfAskedOnPlay();
	CloseAnimationPreview(); // the Viewport is the game's

	// The editor's view, for Stop: Play shows the primary game camera's
	s_ViewBeforePlay = GetEditorView();
	if (state == PlayState::Play && FindPrimaryCamera(s_Scene) == NoEntity)
	{
		ShowNotification("The scene has no camera: the game is seen from the editor's view (Scene Hierarchy: Add > Camera)", true);
	}

	s_EditAnimation.Stop(); // the game poses the models now
	s_EditedScene.CopyFrom(s_Scene);
	s_EditedRenderSettings = s_RenderSettings;
	s_EditedSceneText = SerializeScene();
	s_EditedMeshTransforms.clear();
	s_PlayedScenePath.clear();
	for (EntityID model : GetModels(s_Scene))
	{
		Ref<Model> modelRef = GetModel(s_Scene, model);
		std::vector<glm::mat4> transforms;
		for (const Ref<MeshPart>& mesh : modelRef->GetMeshes())
		{
			transforms.push_back(mesh->Transform);
		}
		s_EditedMeshTransforms.emplace_back(modelRef, std::move(transforms));
	}

	s_PlayState = state;
	s_Paused = false;
	s_GameLoop.Reset();
	s_ScriptExceptionsSeen = 0;
	s_GameSystems.SetSceneInfo(s_SceneName, s_SceneFilePath);
	s_PlayedSceneName = s_SceneName;
	if (state == PlayState::Play)
	{
		// The project's input file is read at each Play: an edit of it counts at the next Play
		s_GameInput.SetMap(GameSystems::LoadInputMap());
		// The game's settings and save data in the project's Library folder: an installed game keeps its own. The quality
		// tier the player chose (or the project's default) draws the Viewport while the game runs: a settings menu's choice
		// can be seen, and the scene as made comes back at Stop
		const Project* project = Project::GetOpen();
		s_GameSystems.OpenSettings(project ? GameSettings::GetEditorFile(*project, GameSettings::SettingsFile) : std::string(),
			project ? GameSettings::GetEditorFile(*project, GameSettings::SaveDataFile) : std::string());
		SetPlayQuality(s_GameSystems.GetSettings().GetPlayer().Quality.value_or(project ? project->Build.DefaultQuality : QualityTier::Auto));
		Renderer::SetRenderScale(s_GameSystems.GetSettings().GetPlayer().RenderScale.value_or(0.0f));
		KeepDisplay();
		UpdatePlayDisplayState();
		s_GameSystems.SetOnPhone(s_PlayOnPhone);
		s_GameSystems.Begin(&s_Scene, &s_GameInput);
		s_FocusViewport = true;
		PlaceGameCamera(camera);
	}
	else
	{
		s_GameSystems.Begin(&s_Scene, nullptr); // no input: physics only
	}
	Log::GetLogger()->info("{0}: scene '{1}', {2} entities", state == PlayState::Play ? "Play" : "Simulate", s_SceneName, s_Scene.GetEntityCount());
}

// The edited scene into s_Scene, as it was at Play: its entities, its render settings and its models' meshes' matrices
// (the models are shared: the game moved their parts). The GPU is idle (the game's models go)
static void CopyEditedScene()
{
	s_Scene.CopyFrom(s_EditedScene);
	s_RenderSettings = s_EditedRenderSettings;
	for (auto& [model, transforms] : s_EditedMeshTransforms)
	{
		std::vector<Ref<MeshPart>>& meshes = model->GetMeshes();
		for (size_t i = 0; i < meshes.size() && i < transforms.size(); i++)
		{
			meshes[i]->Transform = transforms[i];
		}
	}
}

// Scene.Load (6.2), at the end of the frame: path (absolute), or empty for the scene being played again. The edited scene
// again comes from its copy; a file that can't be opened leaves the game as it is
static void LoadSceneInPlay(const std::string& requested)
{
	const auto start = std::chrono::steady_clock::now();
	const std::string path = requested.empty() ? s_PlayedScenePath : ProjectPaths::Normalize(requested);
	RememberUIListeners(GetPlayedScenePath()); // the scene's scripts and their buttons' listeners go now
	Renderer::WaitIdle(); // the game's models may still be drawn by frames in flight
	std::string name;
	if (path.empty())
	{
		CopyEditedScene();
		name = s_SceneName;
	}
	else
	{
		std::string error;
		RenderSettings settings;
		if (!SceneLoader::Open(path, s_Scene, name, settings, error))
		{
			Log::GetLogger()->error("Scene.Load: '{0}' could not be opened: {1} (the game goes on in this scene)", ProjectPaths::ToStored(path), error);
			ShowNotification("Scene.Load: " + ProjectPaths::ToStored(path) + " could not be opened (the log says why)", true);
			return;
		}
		s_RenderSettings = settings;
	}
	s_PlayedScenePath = path;
	s_PlayedSceneName = name;

	// As when a scene opens: nothing selected, the probes start again, and the sun stays as the scene has it when the
	// scene brings another map (a map loaded for it doesn't turn the sun to the map's)
	ForgetSceneEntities();
	const EnvironmentComponent* environment = s_Scene.TryGet<EnvironmentComponent>(s_Scene.FindFirst<EnvironmentComponent>());
	s_PendingSunAlign = false;
	s_KeepSunOnNextEnvironmentLoad = environment && !environment->FilePath.empty() &&
		environment->FilePath != Renderer::GetEnvironmentMapFile();
	ExtractEnvironment();
	ExtractLights();
	ExtractWater();

	s_GameSystems.SetSceneInfo(name, path.empty() ? s_SceneFilePath : path);
	s_GameSystems.Restart();
	Log::GetLogger()->info("Scene.Load: scene '{0}'{1}: {2} entities, {3:.0f} ms", name,
		path.empty() ? " (the edited one, as at Play)" : " from '" + ProjectPaths::ToStored(path) + "'", s_Scene.GetEntityCount(),
		std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

// After a frame of the game: the scene a script asked for; Application.Quit stops Play (at the start of the next frame,
// as the Stop button does)
static void ProcessSceneLoad()
{
	ApplyDisplayRequests();
	QualityTier tier = QualityTier::Auto;
	if (s_GameSystems.TakeQualityRequest(tier))
	{
		SetPlayQuality(tier);
	}
	float renderScale = 0.0f;
	if (s_GameSystems.TakeRenderScaleRequest(renderScale))
	{
		Renderer::SetRenderScale(renderScale);
		Log::GetLogger()->info("Play: render scale {0:.0f} %{1}", Renderer::GetRenderScale() * 100.0f, renderScale > 0.0f ? "" : " (the quality level's)");
	}
	if (s_GameSystems.TakeQuit())
	{
		s_PlayRequest = PlayRequest::Stop;
		ShowNotification("Application.Quit: Play stopped (in the player, the game closes)", false);
	}
	// The scene last: the game systems start anew with it, and what a script asked for in the same frame would be lost
	std::string path;
	if (s_GameSystems.TakeSceneLoad(path))
	{
		UpdatePlayDisplayState();
		LoadSceneInPlay(path);
	}
}

// camera: placed where the edited scene's camera entity is (nullptr: at exit, no view to restore)
static void StopPlay()
{
	// Models the game loaded may still be drawn by frames in flight
	Renderer::WaitIdle();
	RememberUIListeners(GetPlayedScenePath()); // before the scripts go: who listened to the UI, for the Inspector

	// The mouse back to the editor
	s_GameInput.Reset(s_GameWindow ? s_GameWindow : Application::Get()->GetWindow()->GetHandle());
	s_GameSystems.Begin(nullptr, nullptr);
	DebugOverlay::EndGame();
	ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
	Renderer::SetQualityTier(QualityTier::High); // the scene as it was made
	Renderer::SetRenderScale(0.0f);
	if (s_PlayState == PlayState::Play)
	{
		RestoreDisplay();
	}

	// A map the game (or a panel) changed: the edited scene's comes back with its sun as it is, not turned to the map's sun
	const EnvironmentComponent* playedEnvironment = s_Scene.TryGet<EnvironmentComponent>(s_Scene.FindFirst<EnvironmentComponent>());
	const std::string playedMap = playedEnvironment ? playedEnvironment->FilePath : std::string();
	const bool playedSunExtracted = playedEnvironment && playedEnvironment->ExtractSun;
	const float playedIntensity = playedEnvironment ? playedEnvironment->Intensity : 1.0f;

	CopyEditedScene();
	s_EditedScene.Clear();
	s_EditedMeshTransforms.clear();
	s_PlayedScenePath.clear();
	s_PlayedSceneName.clear();

	const EnvironmentComponent* environment = s_Scene.TryGet<EnvironmentComponent>(s_Scene.FindFirst<EnvironmentComponent>());
	if (environment && (environment->FilePath != playedMap || environment->ExtractSun != playedSunExtracted ||
		environment->Intensity != playedIntensity))
	{
		s_KeepSunOnNextEnvironmentLoad = true;
	}

	// What the editor and the renderer keep about the scene: the environment's rotation the sun follows from (the game may
	// have turned it; else the sun would be turned back with it), and the light the probes gathered from the game's scene
	s_SunRotationSynced = false;
	Renderer::OnSceneReplaced();

	// What referred to entities only the game had
	s_EditorSelection.Sync();
	s_PendingRemoveEntities.clear();
	if (!s_Scene.Exists(s_RenamingEntity))
	{
		s_RenamingEntity = NoEntity;
	}

	// Play: the editor's view as before Play. Simulate: the view stays where it is (it was the editor's all along)
	if (s_PlayState == PlayState::Play)
	{
		SetEditorView(s_ViewBeforePlay);
	}

	// Play ran the scripts: their assembly is loaded again, so the next Play starts with fresh static fields (a score kept
	// from level to level starts at 0 again), as each run of the player does. At Stop, not at Play: Play stays quick
	if (s_PlayState == PlayState::Play && ScriptHost::IsGameAssemblyLoaded())
	{
		const auto reloadStart = std::chrono::steady_clock::now();
		GameSystems::LoadScripts();
		Log::GetLogger()->info("Stop: scripts loaded again for the next Play (fresh static fields), {0:.0f} ms",
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - reloadStart).count());
	}

	s_PlayState = PlayState::Edit;
	s_Paused = false;
	const std::string cameBack = SerializeScene();
	const bool unchanged = cameBack == s_EditedSceneText;
	if (unchanged)
	{
		Log::GetLogger()->info("Stop: {0} frames, {1} fixed steps, {2:.2f} s of game time; the edited scene is back, unchanged",
			s_GameLoop.GetFrameCount(), s_GameLoop.GetFixedStepCount(), s_GameLoop.GetGameTime());
	}
	else
	{
		// Where: the first line that differs, and the lines before it up to its entity's (the entity and the component)
		size_t line = 1, at = 0;
		const size_t length = std::min(cameBack.size(), s_EditedSceneText.size());
		size_t lineStart = 0;
		while (at < length && cameBack[at] == s_EditedSceneText[at])
		{
			if (cameBack[at] == '\n')
			{
				line++;
				lineStart = at + 1;
			}
			at++;
		}
		auto lineAt = [](const std::string& text, size_t start)
		{
			const size_t end = text.find('\n', start);
			return text.substr(start, end == std::string::npos ? std::string::npos : end - start);
		};
		const size_t entity = s_EditedSceneText.rfind("\n  - ID: ", lineStart);
		Log::GetLogger()->error("Stop: the scene that came back differs from the scene at Play (something the game changed wasn't restored): "
			"line {0}{1}: at Play '{2}', back '{3}'", line,
			entity == std::string::npos ? std::string() : " (" + lineAt(s_EditedSceneText, entity + 1) + ", " + lineAt(s_EditedSceneText, s_EditedSceneText.find('\n', entity + 1) + 1) + ")",
			lineAt(s_EditedSceneText, lineStart), lineAt(cameBack, lineStart));
	}
	s_EditedSceneText.clear();

	const uint32_t released = ResourceManager::PurgeUnusedTextures2D(); // the textures of models the game loaded
	if (released > 0)
	{
		Log::GetLogger()->info("{0} unused texture(s) released", released);
	}
}

// A script threw (C# logged it with the file and line): the game pauses, so the error and the scene are there to look at.
// Play on, or Step, carries on with the scripts as they are
static void PauseOnScriptException()
{
	const ScriptRuntime& scripts = s_GameSystems.GetScripts();
	if (scripts.GetExceptionCount() == s_ScriptExceptionsSeen)
	{
		return;
	}
	s_ScriptExceptionsSeen = scripts.GetExceptionCount();
	if (!s_Paused)
	{
		s_Paused = true;
		Log::GetLogger()->warn("Play paused: {0} threw an exception", scripts.GetLastException());
	}
	ShowNotification(scripts.GetLastException() + " threw an exception: Play is paused (the log has the file and line)", true);
}

void UpdatePlayMode(Camera* camera, float frameTime)
{
	const PlayRequest request = s_PlayRequest;
	s_PlayRequest = PlayRequest::None;
	if ((request == PlayRequest::Play || request == PlayRequest::Simulate) && !IsPlaying())
	{
		StartPlay(camera, request == PlayRequest::Play ? PlayState::Play : PlayState::Simulate);
	}
	else if (request == PlayRequest::Stop && IsPlaying())
	{
		StopPlay();
		Renderer::SetGameTime(false, 1.0f);
		Renderer::SetAutoRenderScale(0);
		UpdateViewModelView();
		return;
	}
	// The particles' clock: the game's while it runs (Play or Simulate; still while paused), else the editor's preview
	Renderer::SetGameTime(IsPlaying(), s_Paused ? 0.0f : s_GameLoop.GetTimeScale());
	// In Play the render scale follows the GPU's speed while it is automatic, as in the player (not in a run that measures frames)
	Renderer::SetAutoRenderScale(s_PlayState == PlayState::Play && Application::Get()->GetCommandLine().FrameStatsWarmup < 0.0f ? FrameLimiter::GetWantedFrameRate() : 0);
	UpdateViewModelView();
	if (!IsPlaying())
	{
		if (IsAnimationPreviewOpen())
		{
			return; // the scene isn't seen
		}
		if (!s_EditAnimation.IsRunning())
		{
			s_EditAnimation.Start(s_Scene);
		}
		s_EditAnimation.Sync();
		s_EditAnimation.Update(frameTime);
		return;
	}
	// Paused, the sounds stop where they are (a Step doesn't play them: its frame is too short to hear)
	AudioEngine::SetPaused(s_Paused);

	// Simulate: the game loop alone (no input, the editor's view)
	if (s_PlayState == PlayState::Simulate)
	{
		if (!s_Paused)
		{
			s_GameLoop.Frame(frameTime, &s_GameSystems);
		}
		else if (request == PlayRequest::Step)
		{
			s_GameLoop.Frame(GameLoop::FixedStep, &s_GameSystems);
		}
		return;
	}

	// Input while the game runs and the viewport has the focus (paused, the viewport is the editor's: a Step gets none),
	// from the OS window the viewport is in
	GLFWwindow* window = s_GameWindow ? s_GameWindow : Application::Get()->GetWindow()->GetHandle();
	const bool gameInput = !s_Paused && s_GameViewportFocused;
	if (!s_Paused)
	{
		// The game UI gets the mouse first: the buttons it holds are released for the game's actions
		UIPointer pointer = s_GamePointer;
		pointer.Inside = pointer.Inside && gameInput && !s_GameInput.IsMouseCaptured();
		pointer.Buttons = gameInput ? InputBackend::Get().ReadMouseButtons(window) : 0u;
		s_GameInput.SetBlockedMouseButtons(s_GameSystems.UpdateUIPointer(pointer, {}, s_GameViewSize));
		s_GameInput.Update(window, gameInput, frameTime);
		UpdatePlayDisplayState();
		s_GameLoop.Frame(frameTime, &s_GameSystems);
		ProcessSceneLoad();
		PlaceGameCamera(camera); // where the game put the camera entity
		PauseOnScriptException();
	}
	else
	{
		const bool step = request == PlayRequest::Step;
		// One frame of exactly one fixed step, whatever this frame's time: Step after Step gives the same steps
		s_GameInput.Update(window, false, step ? GameLoop::FixedStep : frameTime);
		if (step)
		{
			s_GameLoop.Frame(GameLoop::FixedStep, &s_GameSystems);
			ProcessSceneLoad();
			PauseOnScriptException();
		}
	}

	// A captured mouse moves without a cursor: ImGui leaves it alone (a click would land where the hidden cursor drifted)
	ImGuiIO& io = ImGui::GetIO();
	if (s_GameInput.IsMouseCaptured())
	{
		io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
	}
	else
	{
		io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
	}

}

GLFWwindow* GetCurrentPlatformWindow()
{
	const ImGuiViewport* viewport = ImGui::GetWindowViewport();
	GLFWwindow* window = viewport ? static_cast<GLFWwindow*>(viewport->PlatformHandle) : nullptr;
	return window ? window : Application::Get()->GetWindow()->GetHandle();
}

const InputSystem* GetGameInput()
{
	return s_PlayState == PlayState::Play ? &s_GameInput : nullptr;
}

ScenePhysics* GetGamePhysics()
{
	return IsPlaying() ? &s_GameSystems.GetPhysics() : nullptr;
}

SceneNavigation* GetGameNavigation()
{
	return IsPlaying() && s_GameSystems.GetNavigation().IsRunning() ? &s_GameSystems.GetNavigation() : nullptr;
}

SceneAudio* GetGameAudio()
{
	return s_PlayState == PlayState::Play ? &s_GameSystems.GetAudio() : nullptr;
}

SceneAnimation* GetGameAnimation()
{
	return IsPlaying() ? &s_GameSystems.GetAnimation() : nullptr;
}

SceneAnimation* GetShownAnimation()
{
	if (SceneAnimation* game = GetGameAnimation())
	{
		return game;
	}
	return s_EditAnimation.IsRunning() ? &s_EditAnimation : nullptr;
}

ScriptRuntime* GetGameScripts()
{
	return s_PlayState == PlayState::Play ? &s_GameSystems.GetScripts() : nullptr;
}

const SceneUI* GetGameUI()
{
	return s_PlayState == PlayState::Play ? &s_GameSystems.GetUI() : nullptr;
}

void SetGamePointer(bool inside, const glm::vec2& position, const glm::vec2& viewSize)
{
	s_GamePointer.Inside = inside;
	s_GamePointer.Position = position;
	s_GameViewSize = viewSize;
}

// The game binds Escape: with the cursor free (its menus), Escape is the game's and Shift+F1 gives the mouse back
static bool GameBindsEscape()
{
	return s_GameInput.GetMap().BindsKey(KeyCode::Escape);
}

static const char* GetReleaseKeyName()
{
	return !GameBindsEscape() || s_GameInput.IsMouseCaptured() ? "Escape" : "Shift+F1";
}

void UpdateGameViewportFocus(bool viewportFocused)
{
	// Its OS window: changes when the panel is dragged out of the main window or back (the mouse goes back to the old one)
	GLFWwindow* window = GetCurrentPlatformWindow();
	if (window != s_GameWindow && s_GameWindow)
	{
		s_GameInput.Reset(s_GameWindow);
	}
	s_GameWindow = window;

	if (s_FocusViewport)
	{
		ImGui::SetWindowFocus(); // the current window: the viewport
		s_FocusViewport = false;
		viewportFocused = true;
	}
	else if (!viewportFocused && s_GameViewportFocused && s_GameInput.IsMouseCaptured() && IsGameRunning())
	{
		// A click while the game has the mouse (the shooter's fire button): ImGui leaves the mouse alone then (NoMouse), so
		// it sees the click over no window and takes the focus away ("clicking on void"), which would give the mouse back.
		// While the mouse is the game's the viewport keeps the focus: only Escape or Shift+F1 below give it back
		ImGui::SetWindowFocus();
		viewportFocused = true;
	}
	s_GameViewportFocused = viewportFocused && IsGameRunning();
	// While the game has the mouse, the keyboard is the game's: no keyboard navigation of the editor's panels (Alt would
	// move it to the menu bar, and the viewport would lose the focus: the shooter's Alt walks quietly)
	ImGuiIO& navIO = ImGui::GetIO();
	if (s_GameViewportFocused && s_GameInput.IsMouseCaptured())
	{
		navIO.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
	}
	else
	{
		navIO.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	}
	if (!s_GameViewportFocused)
	{
		return;
	}
	// Escape while the game has the mouse captured gives it back, also when the game binds Escape: the game read its input
	// earlier in this frame (UpdatePlayMode), so it gets the press too (a pause menu opens as the mouse comes back). With
	// the cursor free (the game's menus), a game that binds Escape gets it alone: its pause menu's Escape resumes, the
	// viewport keeping the focus. Shift+F1 always gives the mouse back.
	const ImGuiIO& io = ImGui::GetIO();
	const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false) && (!GameBindsEscape() || s_GameInput.IsMouseCaptured());
	const bool release = escape || (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_F1, false));
	if (release)
	{
		ImGui::SetWindowFocus(nullptr); // no panel has the focus: the game has no input, and the mouse is the editor's
		s_GameViewportFocused = false;
	}
}

bool IsGameViewportFocused()
{
	return s_GameViewportFocused;
}

void FocusViewportNextFrame()
{
	s_FocusViewport = true;
}

bool s_ShowScriptDrawings = false;

void SubmitScriptDrawings(bool navMeshShown)
{
	ScriptDrawings& drawings = s_GameSystems.GetScriptDrawings();
	if (!IsPlaying())
	{
		drawings.Shown = s_ShowScriptDrawings;
		return;
	}
	// The view's switch and a script's Debug.Enabled are the same: the menu's change goes to the game, the game's comes back
	static bool shownBefore = false;
	if (s_ShowScriptDrawings != shownBefore)
	{
		drawings.Shown = s_ShowScriptDrawings;
	}
	s_ShowScriptDrawings = shownBefore = drawings.Shown;
	if (!drawings.Shown)
	{
		drawings.Clear();
		return;
	}
	if (!navMeshShown)
	{
		// (else the navmesh's view chose them)
		DebugDraw::FrameSettings& settings = DebugDraw::Settings();
		settings.HiddenAlpha = 0.25f;
		settings.DrawDistance = 0.0f;
	}
	DebugDrawList& list = DebugDraw::Frame();
	for (const ScriptDrawings::Triangle& t : drawings.Triangles)
	{
		list.AddTriangle(t.A, t.B, t.C, t.Color);
	}
	for (const ScriptDrawings::Line& l : drawings.Lines)
	{
		list.AddLine(l.A, l.B, l.Color, l.Width);
	}
	for (const ScriptDrawings::Dot& d : drawings.Dots)
	{
		list.AddDot(d.Center, d.Color, d.Radius);
	}
}

void HandlePlayModeShortcutKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	// Ctrl+Shift+F1 or the Pause key: the editor's Pause without the game seeing a key of its own (Escape would open the
	// game's pause menu too). Paused, the mouse is the editor's (Shift+F1 above already gave it back); again, the game goes
	// on and the viewport gets the focus back (the mouse captured again if the game asks for it)
	const bool pauseKey = (io.KeyCtrl && io.KeyShift && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_F1, false)) ||
		(!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Pause, false));
	if (pauseKey && s_PlayState == PlayState::Play)
	{
		s_Paused = !s_Paused;
		if (s_Paused)
		{
			ImGui::SetWindowFocus(nullptr);
			s_GameViewportFocused = false;
		}
		else
		{
			s_FocusViewport = true;
		}
		return;
	}
	if (!io.KeyCtrl || io.KeyAlt || io.WantTextInput || s_RenamingEntity != NoEntity ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
	{
		return;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_P, false))
	{
		s_PlayRequest = IsPlaying() ? PlayRequest::Stop : (io.KeyShift ? PlayRequest::Simulate : PlayRequest::Play);
	}
}

void ShutdownPlayMode()
{
	if (IsPlaying())
	{
		StopPlay();
	}
	s_EditAnimation.Stop();
}

const ViewOptions* GetDrawnViewOptions()
{
	if (!IsGameRunning())
	{
		return &s_ViewOptions;
	}
	// The editor's choices that suit a game too stay (the debug view, the shadow views)
	s_GameViewOptions = s_ViewOptions;
	s_GameViewOptions.Grid = false;
	s_GameViewOptions.Overlays = ViewOptions().Overlays;
	s_GameViewOptions.Selection.clear();
	s_GameViewOptions.UI = true; // the game's UI, whatever the Edit view shows
	// UI Outlines: what the game's UI does with the mouse and the gamepad (the element under the mouse, the selected button)
	s_GameViewOptions.UIOutlines = false;
	s_GameViewOptions.UIOutlinesInGame = s_ViewOptions.UIOutlines && s_PlayState == PlayState::Play;
	s_GameViewOptions.UIHovered = s_GameSystems.GetUI().GetHovered();
	s_GameViewOptions.UISelected = s_GameSystems.GetUI().GetSelected();
	return &s_GameViewOptions;
}

void UpdateDebugOverlay()
{
	static bool commandLineRead = false;
	if (!commandLineRead)
	{
		if (Application::Get()->GetCommandLine().DebugOverlay)
		{
			DebugOverlay::SetMode(DebugOverlayMode::Full);
		}
		commandLineRead = true;
	}
	if (DebugOverlay::GetMode() == DebugOverlayMode::Hidden)
	{
		Renderer::SetDebugOverlay(false);
		return;
	}
	float scaleX = 1.0f, scaleY = 1.0f;
	glfwGetWindowContentScale(s_GameWindow ? s_GameWindow : Application::Get()->GetWindow()->GetHandle(), &scaleX, &scaleY);
	// The open project's name, when the scene belongs to it: a new scene (not saved yet) does, a scene file from outside its
	// folder doesn't (a scene on its own)
	const Project* project = Project::GetOpen();
	const std::string scenePath = GetPlayedScenePath();
	const std::string projectName = project && (scenePath.empty() || project->Contains(scenePath)) ? project->Name : std::string();
	if (!IsPlaying())
	{
		Renderer::SetDebugOverlay(true, nullptr, scaleY, s_SceneName, projectName);
		return;
	}
	const DebugOverlayGame game = DebugOverlayGame::Gather(s_GameLoop, s_GameSystems, s_Scene, GetPlayedSceneName());
	Renderer::SetDebugOverlay(true, &game, scaleY, "", projectName);
}

// The toolbar's icons, drawn in a button's square
enum class ToolbarIcon { Play, Simulate, Stop, Pause, Step };

static void DrawToolbarIcon(ToolbarIcon icon, const ImVec2& min, const ImVec2& max)
{
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text); // faded by BeginDisabled
	const float size = max.x - min.x;
	const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
	const float half = size * 0.22f;
	switch (icon)
	{
		case ToolbarIcon::Play:
			drawList->AddTriangleFilled(ImVec2(center.x - half * 0.8f, center.y - half), ImVec2(center.x - half * 0.8f, center.y + half),
				ImVec2(center.x + half, center.y), color);
			break;
		case ToolbarIcon::Simulate:
			// A ball falling onto the ground: physics
			drawList->AddCircleFilled(ImVec2(center.x, center.y - half * 0.3f), half * 0.55f, color);
			drawList->AddRectFilled(ImVec2(center.x - half, center.y + half * 0.6f), ImVec2(center.x + half, center.y + half * 0.9f), color);
			break;
		case ToolbarIcon::Stop:
			drawList->AddRectFilled(ImVec2(center.x - half * 0.85f, center.y - half * 0.85f), ImVec2(center.x + half * 0.85f, center.y + half * 0.85f), color);
			break;
		case ToolbarIcon::Pause:
			drawList->AddRectFilled(ImVec2(center.x - half * 0.8f, center.y - half), ImVec2(center.x - half * 0.25f, center.y + half), color);
			drawList->AddRectFilled(ImVec2(center.x + half * 0.25f, center.y - half), ImVec2(center.x + half * 0.8f, center.y + half), color);
			break;
		case ToolbarIcon::Step:
			drawList->AddTriangleFilled(ImVec2(center.x - half, center.y - half), ImVec2(center.x - half, center.y + half),
				ImVec2(center.x + half * 0.35f, center.y), color);
			drawList->AddRectFilled(ImVec2(center.x + half * 0.45f, center.y - half), ImVec2(center.x + half * 0.9f, center.y + half), color);
			break;
	}
}

// The toolbar's buttons, and their margin from the menu bar's top and bottom edges: the menu bar is made taller for them
// (GetMenuBarFramePadding)
static float GetToolbarButtonSize()
{
	return IM_ROUND(ImGui::GetFontSize() * 1.8f);
}

static float GetToolbarMargin()
{
	return IM_ROUND(ImGui::GetFontSize() * 0.35f);
}

ImVec2 GetMenuBarFramePadding()
{
	const float barHeight = GetToolbarButtonSize() + 2.0f * GetToolbarMargin();
	return ImVec2(ImGui::GetStyle().FramePadding.x, (barHeight - ImGui::GetFontSize()) * 0.5f);
}

// A square button with an icon; active: highlighted (the game runs, or is paused)
static bool ToolbarButton(const char* id, ToolbarIcon icon, bool active, bool enabled, const char* tooltip)
{
	const float size = GetToolbarButtonSize();
	ImGui::BeginDisabled(!enabled);
	if (active)
	{
		ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
	}
	const bool clicked = ImGui::Button(id, ImVec2(size, size));
	if (active)
	{
		ImGui::PopStyleColor();
	}
	DrawToolbarIcon(icon, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s", tooltip);
	}
	return clicked;
}

void OnImGuiRenderPlayToolbar()
{
	// Centered in the menu bar, the margin below its top edge
	const ImRect bar = ImGui::GetCurrentWindow()->MenuBarRect();
	const float size = GetToolbarButtonSize();
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const float width = 4.0f * size + 3.0f * spacing;
	// Each button at its own position: SameLine would put the next one on the menu bar's text line, not this button's
	float x = std::max(ImGui::GetCursorScreenPos().x, IM_ROUND(bar.GetCenter().x - width * 0.5f));
	const float y = bar.Min.y + GetToolbarMargin();
	auto nextButton = [&]()
	{
		ImGui::SetCursorScreenPos(ImVec2(x, y));
		x += size + spacing;
	};
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));

	// Play and Simulate: each becomes Stop while it runs, and can't start while the other runs
	const bool playing = s_PlayState == PlayState::Play;
	const bool simulating = s_PlayState == PlayState::Simulate;
	nextButton();
	if (ToolbarButton("##PlayStop", playing ? ToolbarIcon::Stop : ToolbarIcon::Play, playing, !simulating,
		playing ? "Stop (Ctrl+P): back to the edited scene, as it was at Play" : "Play (Ctrl+P): the game runs on a copy of the scene, seen through its camera"))
	{
		s_PlayRequest = playing ? PlayRequest::Stop : PlayRequest::Play;
	}
	nextButton();
	if (ToolbarButton("##SimulateStop", simulating ? ToolbarIcon::Stop : ToolbarIcon::Simulate, simulating, !playing,
		simulating ? "Stop (Ctrl+Shift+P): back to the edited scene, as it was at Simulate" :
			"Simulate (Ctrl+Shift+P): physics only, without the game's logic and input, on a copy of the scene; the view and the tools stay the editor's"))
	{
		s_PlayRequest = simulating ? PlayRequest::Stop : PlayRequest::Simulate;
	}
	nextButton();
	if (ToolbarButton("##Pause", ToolbarIcon::Pause, s_Paused, IsPlaying(),
		s_Paused ? "Go on (Ctrl+Shift+F1 or Pause: the game is paused: look around, select, inspect)" :
			"Pause (Ctrl+Shift+F1 or Pause, also while the game has the mouse: the game doesn't see the key): the game stops where it is"))
	{
		s_Paused = !s_Paused;
	}
	nextButton();
	if (ToolbarButton("##Step", ToolbarIcon::Step, false, IsPlaying() && s_Paused, "Step: one frame of the paused game (one fixed step of 1/60 s)"))
	{
		s_PlayRequest = PlayRequest::Step;
	}
	ImGui::PopStyleVar();

	// The game loop's counters (1.4): a Step adds exactly one frame
	if (IsPlaying())
	{
		ImGui::SetCursorScreenPos(ImVec2(x, bar.Min.y)); // the menu bar centers its text from its top
		ImGui::TextDisabled("%sFrame %llu  %.2f s%s", simulating ? "Simulate  " : "", (unsigned long long)s_GameLoop.GetFrameCount(),
			s_GameLoop.GetGameTime(), s_Paused ? "  (paused)" : "");
	}
}

void DrawPlayModeOutline(const ImVec2& imageMin, const ImVec2& imageSize)
{
	if (!IsPlaying() || imageSize.x <= 0.0f || imageSize.y <= 0.0f)
	{
		return;
	}
	// Play: blue, as the active Play button; Simulate: green; paused: amber
	const ImU32 color = s_Paused ? IM_COL32(230, 160, 40, 255) :
		(IsSimulating() ? IM_COL32(70, 190, 110, 255) : ImGui::GetColorU32(ImGuiCol_ButtonActive, 1.0f));
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	drawList->AddRect(imageMin, ImVec2(imageMin.x + imageSize.x, imageMin.y + imageSize.y), color, 0.0f, 0, 3.0f);

	// Who has the input, at the bottom of the view (Simulate: nobody, the view is the editor's)
	if (s_Paused || IsSimulating())
	{
		return;
	}
	char text[128];
	if (!s_GameViewportFocused)
	{
		snprintf(text, sizeof(text), "Click the view: the game gets the input");
	}
	else if (s_GameInput.IsMouseCaptured())
	{
		snprintf(text, sizeof(text), "%s: the mouse back to the editor", GetReleaseKeyName());
	}
	else
	{
		snprintf(text, sizeof(text), s_GameSystems.IsOnPhone() ? "As on a phone: Escape is Back (%s: back to the editor)" :
			"The game has the input (%s: back to the editor)", GetReleaseKeyName());
	}
	const ImVec2 textSize = ImGui::CalcTextSize(text);
	const ImVec2 position(IM_ROUND(imageMin.x + (imageSize.x - textSize.x) * 0.5f), IM_ROUND(imageMin.y + imageSize.y - textSize.y - 12.0f));
	drawList->AddRectFilled(ImVec2(position.x - 6.0f, position.y - 3.0f), ImVec2(position.x + textSize.x + 6.0f, position.y + textSize.y + 3.0f),
		IM_COL32(0, 0, 0, 140), 4.0f);
	drawList->AddText(position, s_GameViewportFocused ? IM_COL32(235, 235, 235, 255) : IM_COL32(255, 200, 90, 255), text);
}
