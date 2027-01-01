#pragma once

#include "Scene/Components.h"

#include "Game/PlayerSettings.h"

#include <cstdint>
#include <set>
#include <optional>
#include <string>
#include <vector>


class Scene;
class GameSettings;
class InputSystem;
class SceneAnimation;
class SceneAudio;
class SceneRagdolls;
class ScenePhysics;
class SceneNavigation;
class ScriptRuntime;
class SceneUI;

/**
 * What the scripts drew in the world with Debug.DrawLine, DrawDot and DrawTriangle (Shooter Phase 5.2: the guards' debug
 * views): the editor hands them to the viewport's debug drawings (DebugDraw) while its Script Drawings view is
 * on. Colors are 0xAABBGGRR (alpha at least 1). Cleared when the game's next frame starts (its first fixed step or its
 * update), so what a frame's fixed steps and its update drew shows together, and a paused game keeps its last frame's.
 */
struct ScriptDrawings
{
	struct Line { glm::vec3 A, B; uint32_t Color; float Width; };
	struct Dot { glm::vec3 Center; uint32_t Color; float Radius; };
	struct Triangle { glm::vec3 A, B, C; uint32_t Color; };

	std::vector<Line> Lines;
	std::vector<Dot> Dots;
	std::vector<Triangle> Triangles;
	bool Shown = false;       // the editor's Script Drawings (Debug.Enabled reads it; a script may set it)
	bool ClearNext = false;   // the frame ended: the next one starts over

	void Clear() { Lines.clear(); Dots.clear(); Triangles.clear(); }
	// The next frame starts: what the last one drew goes
	void StartFrame()
	{
		if (ClearNext)
		{
			Clear();
			ClearNext = false;
		}
	}
	// Most of each kind a game draws in a frame (a script drawing in a loop by mistake doesn't eat the memory)
	static constexpr size_t MaxPerKind = 200000;
};

/**
 * What the scripts' C# API works on while a game runs (docs/engine/Game_Engine_Runtime_Guide.html, 4.4): the running
 * game's scene, its physics, its sounds, its animators, its scripts, its input and its UI, and where the game loop is. GameSystems
 * owns it and keeps it current.
 */
struct ScriptContext
{
	::Scene* Scene = nullptr;
	ScenePhysics* Physics = nullptr;
	SceneNavigation* Navigation = nullptr; // the walking agents (E1.4: NavAgent)
	SceneAudio* Audio = nullptr;
	SceneAnimation* Animation = nullptr;
	SceneRagdolls* Ragdolls = nullptr; // a body gone limp (Shooter Phase 12: C# Ragdoll)
	ScriptRuntime* Scripts = nullptr;
	InputSystem* Input = nullptr;   // nullptr: no input (Simulate, where scripts don't run)
	SceneUI* UI = nullptr;          // the game UI's buttons and selection (7.3)
	GameSettings* Settings = nullptr; // what the game remembers between runs (Milestone 2: the C# Settings class; 11.4: the player's settings)
	GameSettings* SaveData = nullptr; // the game's progress (11.4: the C# SaveData class)
	const InputMap* ProjectInputMap = nullptr; // the bindings without the player's (Input.ResetBindings)

	// The scene's name and file (relative to the project; empty: never saved), and the one Scene.Load asked for (6.2): done
	// by the game's owner at the end of the frame (GameSystems::TakeSceneLoad). An empty path: the current scene again
	std::string SceneName, ScenePath;
	bool SceneLoadRequested = false;
	std::string SceneLoadPath;
	bool QuitRequested = false;     // Application.Quit: the owner ends the game after this frame (GameSystems::TakeQuit)
	bool Fullscreen = false;        // the window fills its monitor now (the owner says so each frame)
	int FullscreenRequest = -1;     // Application.Fullscreen set: 0 or 1, taken by the owner after the frame (-1: none)
	// The display and the quality as the owner says each frame (11.4), and what a script set: taken by the owner after the
	// frame (GameSystems::TakeResolutionRequest...)
	std::vector<PlayerResolution> Resolutions; // the monitor's, largest first
	PlayerResolution Resolution;               // fullscreen's
	bool VSync = false;
	bool OnPhone = false; // Application.IsMobile
	QualityTier Quality = QualityTier::High;
	float RenderScale = 1.0f; // in use
	bool RayTracingSupported = false;
	bool ResolutionRequested = false, VSyncRequested = false, QualityRequested = false;
	PlayerResolution ResolutionRequest;
	bool VSyncRequest = false;
	std::optional<int> FrameRateLimitRequest, BatteryFrameRateLimitRequest; // Application.FrameRateLimit, BatteryFrameRateLimit set: the owner applies them
	QualityTier QualityRequest = QualityTier::Auto;
	bool MenuShown = false; // Application.MenuShown, until the scene ends: the owner limits the frame rate
	std::optional<float> RenderScaleRequest; // 0: the quality tier's

	bool InFixedStep = false;       // in OnFixedUpdate: Input's edges and Time.DeltaTime are the fixed step's
	float DeltaTime = 0.0f;         // the current update's
	float FixedDeltaTime = 0.0f;
	double Time = 0.0;              // the fixed steps' game time
	uint64_t FrameCount = 0, FixedStepCount = 0;
	float TimeScale = 1.0f;         // Time.TimeScale: game time per real time (kept when a scene is loaded or reloaded)
	float UnscaledDeltaTime = 0.0f; // the frame's real time (a fixed step's: the step)
	double UnscaledTime = 0.0;      // real time since the game started (the frames')
	bool CursorLocked = false;      // Input.CursorLocked: the game wants the mouse (kept when a scene is loaded or reloaded)

	std::vector<EntityID> DestroyQueue; // Entity.Destroy: at the end of the update it was called in
	std::set<std::string> InstantiatedPrefabs;     // Scene.Instantiate: the files placed (the first of each is logged)
	ScriptDrawings Drawings;                        // Debug.Draw*: for the editor's viewport (Shooter Phase 5.2)
};

/**
 * The C++ side of the scripts' API: the functions of ScriptNativeApi that work on a running game (ScriptApi.h). Bind puts
 * them into ScriptHost's table; SetContext tells them which game (nullptr: none, and the calls do nothing or return "no
 * entity").
 */
namespace ScriptBindings
{
	void Bind();
	void SetContext(ScriptContext* context);

	// Destroys the entities Entity.Destroy asked for (with their children); their physics bodies go at the next step
	void DestroyQueued(ScriptContext& context);
}
