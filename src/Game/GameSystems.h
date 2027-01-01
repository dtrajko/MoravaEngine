#pragma once

#include "GameLoop.h"
#include "GameSettings.h"

#include "Animation/SceneAnimation.h"

#include "Audio/SceneAudio.h"

#include "Input/InputBackend.h"
#include "Input/InputMap.h"

#include "Navigation/SceneNavigation.h"

#include "Physics/ScenePhysics.h"
#include "Physics/SceneRagdolls.h"

#include "Scripting/ScriptBindings.h"
#include "Scripting/ScriptRuntime.h"

#include "UI/SceneUI.h"


class Scene;
class InputSystem;

/**
 * The game's systems, run by the game loop on the running game's scene: the same in the player and in the editor's Play.
 * Now the input test (InputTestComponent), physics (ScenePhysics), the walking agents (SceneNavigation: E1.4), the C# scripts (ScriptRuntime) and what their API works
 * on (ScriptContext: time, and the entities scripts destroy, at the end of each update), the game UI's buttons (SceneUI,
 * 7.3: each frame, before the scripts' OnUpdate, in real time), the animators (SceneAnimation, 6.4: each frame, after the
 * scripts set their parameters; also in Simulate) and the sounds (SceneAudio, 5.1: at the end of each frame, where the
 * frame left the entities).
 *
 * A fixed step: the scripts' OnFixedUpdate, what they destroyed, the agents' velocities to their characters, the physics step, its collisions and triggers to the
 * scripts, what those destroyed. A frame: the bodies' interpolated transforms, the UI's clicks to the scripts, the
 * scripts' OnUpdate, what it destroyed, the animators' poses, the sounds.
 *
 * Scene.Load (6.2) is the owner's to do at the end of the frame (the player, the editor's Play: they know where the scene
 * goes): TakeSceneLoad says what was asked for, the owner opens it into the same scene and calls Restart. Application.Quit
 * (Milestone 2) is the owner's too: TakeQuit says it was asked for (the player closes, the editor stops Play).
 *
 * The game's settings and save data (GameSettings: the player's settings, the C# Settings and SaveData classes): the owner
 * opens their files before Begin; they stay while scenes load, and are saved when the game is over (Begin(nullptr, nullptr)).
 */
class GameSystems : public GameLoopSystems
{
public:
	// The scene and the input the systems work with (the game starts: InputTestComponent's runtime state is fresh, the
	// physics bodies are made, then the scripts' instances). Begin(nullptr, nullptr): the game is over (the scripts and
	// the bodies are gone). Begin(scene, nullptr): Simulate (3.7): physics only, without the game's logic (the input test
	// and the scripts); a character stands where it is, since its game moves it.
	void Begin(Scene* scene, InputSystem* input);
	~GameSystems() override;
	// The scene's name and file (absolute; empty: never saved), for the scripts' Scene.Name and Scene.Path: before Begin
	// and Restart (OnCreate may ask for them)
	void SetSceneInfo(const std::string& name, const std::string& path);

	// Scene.Load asked for a scene in this frame: true once, with its file (absolute), or an empty path for the current
	// scene again (Scene.Reload)
	bool TakeSceneLoad(std::string& path);
	// The game again on its scene, whose content the owner replaced (Scene.Load): bodies, sounds and scripts made anew,
	// the clock going on
	void Restart();
	// Application.Quit asked for the game to end in this frame: true once
	bool TakeQuit();
	// The window as the scripts see it (Application.Fullscreen), each frame before the game loop; and what a script asked
	// for in the frame: true once, with the wanted state
	void SetFullscreenState(bool fullscreen) { m_ScriptContext.Fullscreen = fullscreen; }
	bool TakeFullscreenRequest(bool& fullscreen);

	// The files of the game's settings and save data (GameSettings::GetUserFile, GetEditorFile; empty: for this run only),
	// before Begin. The player's settings in them are put in place by Begin (the volumes, the bindings: the input's map
	// then is the project's with them) and by the owner (the window, the quality: TakePlayerRequests)
	void OpenSettings(const std::string& settingsFile, const std::string& saveDataFile);
	const GameSettings& GetSettings() const { return m_Settings; }
	GameSettings& EditSettings() { return m_Settings; }
	const GameSettings& GetSaveData() const { return m_SaveData; }
	void SaveFiles(); // both, when they changed: the game may not get another chance (AppLifecycle::Pause)

	// What a script asked of the owner in the frame (Application.Resolution, Application.VSync, Quality.Level, Quality.RenderScale), true once
	// each. The choices are in the player's settings already
	bool TakeResolutionRequest(PlayerResolution& resolution);
	bool TakeVSyncRequest(bool& vsync);
	// Application.FrameRateLimit or BatteryFrameRateLimit set: the limits to use now (the player's choice, else the project's)
	bool TakeFrameRateLimitRequest(int& limit, int& batteryLimit);
	// Application.MenuShown
	bool IsMenuShown() const { return m_ScriptContext.MenuShown; }
	bool TakeQualityRequest(QualityTier& tier);
	bool TakeRenderScaleRequest(float& scale); // 0: the quality tier's
	// The owner's view of what the scripts read (Application.Resolutions, Application.Resolution, Application.VSync,
	// Quality.Level, Quality.RenderScale), each frame before the game loop
	void SetDisplayState(const std::vector<PlayerResolution>& resolutions, PlayerResolution resolution, bool vsync, QualityTier tier, float renderScale,
		bool rayTracing);

	// The mouse and the fingers on the game's view (view: its size in pixels, which the positions are in too), each frame before the
	// input is sampled. The fingers go on to the input. Returns the mouse buttons the game's UI holds, for
	// InputSystem::SetBlockedMouseButtons (0 without a game, or in Simulate)
	uint32_t UpdateUIPointer(const UIPointer& mouse, const std::vector<InputTouch>& touches, const glm::vec2& viewSize);

	// The game runs on a phone, or as on one (--as-phone): Application.IsMobile, and a mouse there is, is a finger. Before Begin
	void SetOnPhone(bool onPhone) { m_OnPhone = onPhone; }
	bool IsOnPhone() const { return m_OnPhone; }

	virtual void FixedUpdate(float fixedStep) override;
	virtual void Update(float frameTime, float unscaledFrameTime, float alpha) override;
	virtual float GetTimeScale() const override { return m_ScriptContext.TimeScale; }

	ScenePhysics& GetPhysics() { return m_Physics; }
	SceneNavigation& GetNavigation() { return m_Navigation; }
	ScriptRuntime& GetScripts() { return m_Scripts; }
	SceneAudio& GetAudio() { return m_Audio; }
	SceneAnimation& GetAnimation() { return m_Animation; }
	SceneRagdolls& GetRagdolls() { return m_Ragdolls; }
	SceneUI& GetUI() { return m_UI; }
	const ScriptContext& GetScriptContext() const { return m_ScriptContext; }
	// Debug.Draw*'s drawings and whether they are shown (the editor's Script Drawings: Shooter Phase 5.2)
	ScriptDrawings& GetScriptDrawings() { return m_ScriptContext.Drawings; }

	// The game's actions: the open project's input file, else (no project, a project without one, or a file that can't be
	// read: logged) InputMap::Default
	static InputMap LoadInputMap();

	// The game's scripts: the open project's script assembly (Project Settings: Script Assembly), after the one loaded
	// before is unloaded. No project, or a project without one: no scripts. Not while a game runs (its instances hold the
	// assembly)
	static void LoadScripts();

private:
	void Start(bool keepClock);
	// The player's input to the vehicles it drives (VehicleComponent::ControlMode::Player), each fixed step
	void DrivePlayerVehicles();

	Scene* m_Scene = nullptr;
	InputSystem* m_Input = nullptr;
	ScenePhysics m_Physics;
	SceneNavigation m_Navigation;
	ScriptContext m_ScriptContext; // what the scripts' C# API works on (ScriptBindings)
	ScriptRuntime m_Scripts;
	SceneAudio m_Audio;
	SceneAnimation m_Animation;
	SceneRagdolls m_Ragdolls; // (its bodies in m_Physics' world: declared after it, gone before it)
	SceneUI m_UI;
	bool m_OnPhone = false;
	InputTouches m_MouseFinger; // the mouse as a finger (m_OnPhone)
	uint32_t m_MouseFingerDown = 0;
	InputMap m_ProjectInputMap; // the input's map as the owner gave it, without the player's bindings (Input.ResetBindings)
	GameSettings m_Settings{ GameSettings::SettingsSection };
	GameSettings m_SaveData{ GameSettings::SaveDataSection };
};
