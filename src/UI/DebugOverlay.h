#pragma once

#include "Audio/SceneAudio.h"

#include "Physics/ScenePhysics.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

class Scene;
class GameLoop;
class GameSystems;
struct UIDrawList;


// The running game's numbers for the debug overlay, gathered by the game's owner (the player, the editor's Play) each frame
struct DebugOverlayGame
{
	std::string SceneName;
	uint32_t Entities = 0;
	float StepsPerSecond = 0.0f; // fixed steps, over the last second of real time
	float TimeScale = 1.0f;
	double GameTime = 0.0;
	ScenePhysics::Stats Physics;
	uint32_t ScriptInstances = 0;
	uint64_t ScriptExceptions = 0;
	bool Managed = false;      // C# runs: the managed heap's numbers are known
	int64_t ManagedBytes = 0;
	int32_t Collections = 0;   // garbage collections since startup
	SceneAudio::Stats Audio;

	static DebugOverlayGame Gather(const GameLoop& loop, GameSystems& systems, const Scene& scene, const std::string& sceneName);
};

// The renderer's numbers (Profiler: the last finished frame)
struct DebugOverlayFrame
{
	struct Pass
	{
		std::string Name;
		double GpuMs = 0.0;
	};
	// A camera's share of the GPU frame (7.5): the main camera (with the passes all views share: shadows, probes, the UI),
	// then each camera that draws into a render texture, averaged over every frame (one that draws every Nth frame costs
	// a share of that)
	struct Camera
	{
		std::string Name;
		double GpuMs = 0.0;
	};

	std::string API;                 // the graphics API the renderer uses, as in the window's title: "Vulkan 1.2", "WebGPU"
	std::string RunsOn;              // what WebGPU runs on: "Vulkan", "D3D12" (empty: not shown)
	std::string Device;              // the GPU
	std::string Driver;              // its driver's version: "NVIDIA 610.88"
	double Fps = 0.0;
	double CpuMs = 0.0;              // the time between frames, smoothed
	std::string Resolution;          // the view's pixels: "1920 x 1080", the window's after it when they differ (empty: not shown)
	std::string Quality;             // the quality tier the view is drawn with: "Ultra", "High (the scene as made)" (empty: not shown)
	std::string RenderScale;         // the share of the view's size the scene is drawn at: "100 %", "75 %, 1920 x 1080 scaled up by TAA" (empty: not shown)
	std::string Level;               // the renderer's: "Basic (the GPU has no more)" (empty: the normal one, not shown)
	std::string SwitchedOff;         // the GPU's features switched off with --without: "ray-tracing" (empty: none, not shown)
	std::string VSync;               // the window's present mode in words: "on", "off (mailbox)"... (empty: not shown)
	std::string FrameRateLimit;      // "off", "144", "60 (on battery)", "off (VSync holds it)" (empty: not shown)
	std::string Particles;           // "about 1200 alive, 4 emitters (2 emitting)" (empty: none in the scene)
	std::string Trails;              // "3200 points, 4 trails (2 emitting)" (empty: none in the scene)
	std::string Decals;              // "120 drawn (2 placed, 118 spawned)" (empty: none)
	std::string Foliage;             // "1200 as models, 5400 as impostors (80 fading)" (empty: none in the scene)
	uint32_t FramesInFlight = 0;     // 2: the CPU records the next frame while the GPU draws the last; 1: it waits (0: not shown)
	std::string Antialiasing;        // the main view's mode, cost and share of the frame: "SMAA, 0.24 ms  1.1 %", "Off" (empty: not shown)
	std::string GpuHealth;           // "1404 of 1911 MHz, 71 C, 58 W, slowed by heat" (empty: not known, not shown)
	bool GpuIsSlowed = false;        // by heat or the power supply: GpuHealth in red
	bool GpuValid = false;           // the GPU's timestamps are measured
	double GpuMs = 0.0;              // smoothed
	const float* History = nullptr;  // frame times (ms), HistorySize of them, the oldest at HistoryOffset
	uint32_t HistorySize = 0;
	uint32_t HistoryOffset = 0;
	uint32_t Draws = 0;
	uint64_t Triangles = 0;
	uint32_t Meshes = 0;             // of the main view
	uint32_t Culled = 0; // outside the view
	uint32_t Hidden = 0; // behind others
	std::vector<Pass> Passes;        // the frame's top-level passes, smoothed
	// The CPU's stages (CpuStats), smoothed: the main loop's, each followed by the stages inside it (Inner)
	struct CpuStage
	{
		std::string Name;
		double Ms = 0.0;
		bool Inner = false;
	};
	std::vector<CpuStage> CpuStages;
	std::vector<Camera> Cameras;     // empty without render texture cameras

	// The scene's lights (the Lights section): the direct light (the sun), and how many point and spot lights there are
	struct Lights
	{
		bool Valid = false;          // filled (a renderer that has lights)
		bool Sun = false;            // the scene has a direct light
		bool SunOn = false;
		float SunIntensity = 0.0f;
		bool SunShadows = false;
		uint32_t Point = 0, PointOn = 0, PointShadowed = 0; // the scene's: all, enabled, enabled and casting shadows
		uint32_t Flashes = 0;        // a running game's flash lights (Lights.Flash), drawn as point lights besides the scene's
		uint32_t Spot = 0, SpotOn = 0, SpotShadowed = 0;
		uint32_t MaxPoint = 0, MaxSpot = 0;       // the most the shaders draw (the rest are left out)
		// Of those casting shadows: whose light can be seen, and which have a shadow map this frame
		uint32_t PointShadowsSeen = 0, PointShadowsDrawn = 0, SpotShadowsSeen = 0, SpotShadowsDrawn = 0;
	};
	Lights LightCounts;
};

/**
 * The debug overlay (docs/engine/Game_Engine_Runtime_Guide.html, 7.4): what a running game is doing, as a few lines of
 * text and a bar graph of the frame times over the image, top-right. F3 shows and hides it in the player (also in an
 * exported game) and in the editor's viewport.
 *
 * Not UI entities: drawn by the engine after the game's UI, in the HUD's font, at a fixed size in pixels (times the
 * display's content scale, so it reads the same on a Retina display); no scene has it, so a game can't break, hide or save
 * it. It takes no input besides its key. No graphics API here: it adds quads to the frame's UIDrawList, which the renderer
 * draws (UIRenderer).
 * Rows that don't fit the view's height go on in another column to the left, whole sections at a time.
 * Or only one small line, the frame rate (FrameRate): a game's settings can offer it (C#: Screen.DebugOverlay), as a phone has no F3.
 */
enum class DebugOverlayMode : int32_t { Hidden, FrameRate, Full }; // (C#'s numbers too)

namespace DebugOverlay
{
	DebugOverlayMode GetMode();
	void SetMode(DebugOverlayMode mode);
	// F3: the whole overlay, then what was shown before it
	void Toggle();
	// The running game's choice; given back when it ends (the editor's Stop), unless F3 or SetMode came after it
	void SetGameMode(DebugOverlayMode mode);
	void EndGame();

	// game: nullptr when no game runs (the editor in Edit): only the frame's numbers; sceneName: the open scene's (a game's
	// own SceneName wins); projectName: the project the scene belongs to (empty: none, no Project row). The numbers are taken 4 times a second (the frame graph every frame), in tabular digits, and the
	// panel never gets narrower while shown, so they can be read. right: where FrameRate's line ends, left of a phone's
	// buttons in the corner (0: at the view's edge)
	void Build(UIDrawList& list, const glm::vec2& viewSize, float scale, const DebugOverlayFrame& frame, const DebugOverlayGame* game,
		const std::string& sceneName = "", const std::string& projectName = "", float right = 0.0f);

	// How much of the view it covers from the right edge, in pixels (0: hidden), as of the last Build: a HUD can move aside
	// (C#: Screen.DebugOverlayWidth)
	float GetWidth();
	void SetHidden();
}
