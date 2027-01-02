#pragma once

#include "InputBackend.h"
#include "InputMap.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>


// An action's value and edges (docs/engine/Game_Engine_Runtime_Guide.html, 2.2)
struct InputActionState
{
	glm::vec2 Value = glm::vec2(0.0f); // Button: x = 0 or 1; Axis1D: x
	bool Held = false;                 // a Button held (an axis: moved, its value isn't 0)
	bool PressedThisFrame = false, ReleasedThisFrame = false;   // for the frame's update
	bool PressedSinceFixed = false, ReleasedSinceFixed = false; // for the fixed step: since the last one ran
	int Binding = -1; // the binding that gave the value (the largest), -1: none
};

// A control on the screen with a finger on it (UI/SceneUI), for the bindings that name it
struct InputTouchControl
{
	std::string Name;
	glm::vec2 Value = glm::vec2(0.0f); // a stick: x right, y up, up to 1 long; a button: x = 1; a look area: Motion
	bool Motion = false;               // how far the finger moved in this frame, in 1080ths of the screen's shorter side, x right, y up
};

// Where a rebind is (InputSystem::StartRebind)
enum class InputRebindState : int
{
	None = 0,      // none started
	Listening = 1, // waiting for a press
	Done = 2,      // the binding changed
	Cancelled = 3, // given up (Escape, the gamepad's Back, CancelRebind)
};

/**
 * The game's input: the actions of an input map, sampled once per frame from the window's keyboard and mouse and from every
 * connected gamepad (the platform's InputBackend). Game code asks for actions by name: Get("Jump").PressedSinceFixed in a fixed step, Get("Move").Value in
 * the frame's update.
 *
 * Edges: a key pressed and released between two fixed steps (a short tap, in a frame without a fixed step) must still reach
 * the fixed step, so the fixed step reads its own flags (...SinceFixed), which collect frames until a fixed step has run
 * (EndFixedStep). The frame's update reads ...ThisFrame.
 *
 * The mouse is captured (the cursor hidden, its motion unlimited) only while the game asks for it and its input is enabled.
 * The game asks for it through an InputTestComponent's CaptureMouse or a script's Input.CursorLocked; ReleaseMouseUntilClick
 * gives it back for a while (the player's Escape), until a click in the window.
 */
class InputSystem
{
public:
	void SetMap(const InputMap& map);
	const InputMap& GetMap() const { return m_Map; }

	// Once per frame, before the game's frame. enabled false: the game gets no input (every action is released), e.g. the
	// editor's viewport isn't focused, or the player's window isn't. frameTime: the frame's real time, for the mouse's rate
	void Update(void* window, bool enabled, float frameTime);

	// After each fixed step (the game loop): its flags start collecting again
	void EndFixedStep();

	// Back to nothing held, and the mouse given back (the game stops)
	void Reset(void* window);

	// An action's state (an action the map doesn't have: nothing held, with a warning once)
	const InputActionState& Get(const std::string& action) const;
	const std::vector<InputActionState>& GetStates() const { return m_States; } // in the map's order

	// The game asks for the mouse: the cursor is hidden and its motion unlimited, while input is enabled
	void SetMouseCaptureWanted(bool wanted) { m_MouseCaptureWanted = wanted; }
	bool IsMouseCaptureWanted() const { return m_MouseCaptureWanted; }
	bool IsMouseCaptured() const { return m_MouseCaptured; }

	// The cursor back to the user while the game still wants the mouse (the player's Escape): captured again at a click in
	// the window
	void ReleaseMouseUntilClick() { m_MouseHeldBack = true; }
	bool IsMouseHeldBack() const { return m_MouseHeldBack; }

	// The fingers on the game's view in this frame (positions in its pixels), set before Update each frame; none while input isn't enabled
	// A touch that is missing without having ended (the app left the screen, the game lost the input) is there once more, as canceled:
	// each one that began also ends, for whoever follows it
	void SetTouches(const std::vector<InputTouch>& touches);
	// After the scripts' frame: what they saw. Until then a canceled touch waits (a paused app samples the input without running the game)
	void NoteTouchesSeen();
	static bool SelfTestTouches();
	const std::vector<InputTouch>& GetTouches() const { return m_Touches; }

	// The controls on the screen held now, set before Update, each frame
	void SetTouchControls(const std::vector<InputTouchControl>& controls) { m_TouchControls = controls; }
	// The player plays with a gamepad: from its first button or push until a finger comes down on the screen (a phone's controls
	// are hidden meanwhile)
	bool IsGamepadInUse() const { return m_GamepadInUse; }

	// The game has no mouse (a phone): its bindings read released and it is never captured
	void SetMouseUsed(bool used) { m_MouseUsed = used; }

	// Mouse buttons (bit i: MouseCode i) whose bindings read released: their press began over the game's UI,
	// which takes it (UI/SceneUI). Set before Update, each frame
	void SetBlockedMouseButtons(uint32_t buttons) { m_BlockedMouseButtons = buttons; }
	bool IsMouseButtonBlocked(int button) const { return button >= 0 && button < 32 && (m_BlockedMouseButtons >> button) & 1u; }

	// The game has captured the mouse in this window (the window keeps it captured, not resetting its cursor each frame)
	static bool IsMouseCapturedIn(void* window);

	bool IsEnabled() const { return m_Enabled; }

	// Rebinding (11.4, a game's Controls screen): the next key, mouse button or gamepad button pressed replaces a binding of
	// an action, or one key of a composite (part: InputBindingPart). A keyboard binding takes a key or a mouse button (a
	// composite's key: a key), a gamepad binding a gamepad button; Escape or the gamepad's Back gives up. Until then, and
	// until what was pressed is released, every action reads released (the press isn't also a jump, the UI doesn't move).
	// False: no such action, binding or part, or a binding nothing can be pressed for (a stick, the mouse's motion)
	bool StartRebind(const std::string& action, int binding, InputBindingPart part);
	void CancelRebind();
	InputRebindState GetRebindState() const { return m_Rebind.State; }
	bool IsRebinding() const { return m_Rebind.State == InputRebindState::Listening || m_Rebind.Holding; }
	// A rebind is done: true once, with the action whose bindings changed (the owner remembers them)
	bool TakeRebound(std::string& action);

private:
	glm::vec2 ReadBinding(void* window, const InputBinding& binding, InputActionType type) const;
	void SetMouseCaptured(void* window, bool captured);
	void UpdateRebind(void* window);

	struct Rebind
	{
		InputRebindState State = InputRebindState::None;
		int Action = -1, Binding = -1;
		InputBindingPart Part = InputBindingPart::Whole;
		bool Gamepad = false;      // what it listens to: the gamepad's buttons, else the keyboard (and the mouse's buttons)
		bool WaitRelease = false;  // what was held when it started is released first
		bool Holding = false;      // done: the press that did it is still held
		bool Rebound = false;      // for TakeRebound
	};
	Rebind m_Rebind;

	InputMap m_Map;
	std::vector<InputActionState> m_States;
	bool m_Enabled = false;
	std::vector<InputTouch> m_OpenTouches; // those that go on in the last frame the scripts saw
	bool m_MouseUsed = true;
	bool m_MouseCaptureWanted = false;
	bool m_MouseCaptured = false;
	bool m_MouseHeldBack = false;
	uint32_t m_BlockedMouseButtons = 0;
	std::vector<InputGamepad> m_Gamepads; // this frame's
	std::vector<InputTouch> m_Touches;
	std::vector<InputTouchControl> m_TouchControls;
	bool m_GamepadInUse = false;
	float m_FrameTime = 0.0f;
	bool m_HasMousePosition = false;
	glm::dvec2 m_MousePosition = glm::dvec2(0.0);
	glm::vec2 m_MouseRate = glm::vec2(0.0f); // this frame's motion, in pixels per second
	float m_MouseWheel = 0.0f;               // this frame's notches
};
