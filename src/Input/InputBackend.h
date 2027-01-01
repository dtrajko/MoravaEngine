#pragma once

#include "Core/KeyCodes.h"
#include "Core/MouseCodes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>


// A gamepad's buttons and axes, in the layout of an Xbox controller. The numbers are GLFW's, as KeyCode's and MouseCode's are:
// input files name them, a platform without GLFW translates its own
enum class GamepadButton : int
{
	A, B, X, Y, LeftBumper, RightBumper, Back, Start, Guide, LeftThumb, RightThumb, DPadUp, DPadRight, DPadDown, DPadLeft, Count
};
enum class GamepadAxis : int
{
	LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger, Count // sticks: y down is positive; triggers: -1 released, 1 pulled
};

struct InputGamepad
{
	bool Buttons[(int)GamepadButton::Count] = {};
	float Axes[(int)GamepadAxis::Count] = {};

	bool IsDown(GamepadButton button) const { return Buttons[(int)button]; }
	float Get(GamepadAxis axis) const { return Axes[(int)axis]; }
};

// A connected controller: a gamepad (its layout is known), or a joystick without a known layout (no binding reads it)
struct InputGamepadInfo
{
	int Index = 0; // its slot (InputBackend::ReadGamepad)
	std::string Name;
	bool Mapped = false;
};

// Where a finger is in its touch: each touch is Began in one frame and Ended (or Canceled: the system took it, for a gesture of
// its own) in a later one, never both in the same
enum class InputTouchPhase : int { Began = 0, Moved = 1, Stationary = 2, Ended = 3, Canceled = 4 };

struct InputTouch
{
	int Id = 0; // the touch's own number, from Began to Ended
	InputTouchPhase Phase = InputTouchPhase::Began;
	glm::vec2 Position = glm::vec2(0.0f); // in the window's pixels, from its top-left corner
	glm::vec2 Delta = glm::vec2(0.0f);    // since the last frame
};

/**
 * The fingers on the screen, frame by frame, from the events a platform reports (any number of them between two frames).
 * finger: the platform's number for it, which the next finger may get again.
 */
class InputTouches
{
public:
	void Press(int finger, const glm::vec2& position);
	void Move(int finger, const glm::vec2& position);
	void Release(int finger, const glm::vec2& position);
	void Cancel(); // all of them

	// Once per frame, before the events are taken: the touches that ended are gone, the others go on
	void BeginFrame();
	const std::vector<InputTouch>& Get() const { return m_Touches; }

	static bool SelfTest();

private:
	struct Finger // of the touch at the same place in m_Touches
	{
		int Number = 0;
		bool Lifted = false;       // its touch has ended, or ends in the next frame (a tap within one frame)
		InputTouchPhase End = InputTouchPhase::Ended;
	};
	int Find(int finger) const; // the touch of a finger on the screen (-1: none)
	void Lift(size_t touch, InputTouchPhase end);

	std::vector<InputTouch> m_Touches;
	std::vector<Finger> m_Fingers;
	int m_NextId = 1;
};

/**
 * Where the input comes from: the window's keyboard and mouse, the gamepads, the fingers. One file per platform implements it
 * (Get too), so nothing above it knows the platform: on the desktop Platform/GLFW/GLFWInputBackend.cpp. InputSystem makes
 * the game's actions of it.
 *
 * window: the window's handle (Window::GetHandle; the editor has several).
 */
class InputBackend
{
public:
	static constexpr int MaxGamepads = 16;

	static InputBackend& Get(); // the platform's

	virtual ~InputBackend() = default;

	// Held down now, or pressed and released again since the last frame: at a low frame rate a quick click fits between two
	// frames, and asking only whether it is held would lose it. It counts as held for one frame
	bool IsKeyDown(void* window, KeyCode key) const { return IsKeyDown(window, (int)key); }
	bool IsKeyDown(void* window, int key) const;
	bool IsMouseButtonDown(void* window, int button) const;
	uint32_t ReadMouseButtons(void* window) const; // bit i: the button MouseCode i

	virtual glm::dvec2 GetMousePosition(void* window) const = 0; // in the window's units, from its top-left corner (outside it: no mouse)
	// Captured: the cursor hidden, its motion unlimited and without the system's acceleration
	virtual void SetMouseCaptured(void* window, bool captured) = 0;
	virtual bool IsMouseCaptured(void* window) const = 0;

	// False: no gamepad in the slot (0 to MaxGamepads - 1), or one without a known layout
	virtual bool ReadGamepad(int slot, InputGamepad& gamepad) const = 0;
	virtual std::vector<InputGamepadInfo> GetGamepads() const = 0;

	// The fingers on the application's window in this frame, in its units (none on a desktop)
	const std::vector<InputTouch>& GetTouches() const { return m_Touches.Get(); }

	// What the window reports: before it takes its events, and among them
	void BeginEvents();
	void NoteKeyPress(void* window, int key) { m_Pressed.push_back({ window, key, false }); }
	void NoteMousePress(void* window, int button) { m_Pressed.push_back({ window, button, true }); }
	void NoteMouseWheel(float notches) { m_MouseWheel += notches; }
	InputTouches& NoteTouches() { return m_Touches; }

	float TakeMouseWheel(); // the wheel's notches since it was last asked

protected:
	virtual bool IsKeyHeld(void* window, int key) const = 0;
	virtual bool IsMouseButtonHeld(void* window, int button) const = 0;

private:
	struct Press
	{
		void* Window;
		int Code;
		bool Mouse;
	};
	bool WasPressed(void* window, int code, bool mouse) const;

	std::vector<Press> m_Pressed; // among the last events: released again before the frame looked, IsKeyHeld knows nothing of them
	float m_MouseWheel = 0.0f;
	InputTouches m_Touches;
};
