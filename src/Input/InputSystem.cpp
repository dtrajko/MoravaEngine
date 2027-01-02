#include "InputSystem.h"

#include "Core/Application.h"
#include "Core/Log.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>
#include <vector>


static void* s_MouseCapturedWindow = nullptr; // the window the game's mouse is captured in

void InputSystem::SetMap(const InputMap& map)
{
	m_Map = map;
	m_States.assign(m_Map.Actions.size(), InputActionState());
	const bool holding = m_Rebind.Holding;
	m_Rebind = Rebind(); // a rebind's action may not be there any more
	m_Rebind.Holding = holding;
}

// A stick's value with its dead zone: 0 inside it, then 0 to 1 from its edge, so the smallest push past it isn't a jump
static glm::vec2 ApplyDeadZone(glm::vec2 value, float deadZone)
{
	const float length = glm::length(value);
	if (length <= deadZone || length <= 0.0f)
	{
		return glm::vec2(0.0f);
	}
	const float scaled = std::min((length - deadZone) / std::max(1.0f - deadZone, 0.001f), 1.0f);
	return value / length * scaled;
}

static float ApplyDeadZone(float value, float deadZone)
{
	return ApplyDeadZone(glm::vec2(value, 0.0f), deadZone).x;
}

// A button held, a stick or a trigger pushed by more than it drifts at rest
static bool IsPushed(const InputGamepad& gamepad)
{
	constexpr float Push = 0.35f;
	const auto moved = [&](GamepadAxis axis) { return std::abs(gamepad.Get(axis)) > Push; };
	const auto pulled = [&](GamepadAxis axis) { return (gamepad.Get(axis) + 1.0f) * 0.5f > Push; };
	return std::any_of(std::begin(gamepad.Buttons), std::end(gamepad.Buttons), [](bool down) { return down; }) || moved(GamepadAxis::LeftX) ||
		moved(GamepadAxis::LeftY) || moved(GamepadAxis::RightX) || moved(GamepadAxis::RightY) || pulled(GamepadAxis::LeftTrigger) || pulled(GamepadAxis::RightTrigger);
}

glm::vec2 InputSystem::ReadBinding(void* window, const InputBinding& binding, InputActionType type) const
{
	const InputBackend& backend = InputBackend::Get();
	const auto down = [&](int key) { return backend.IsKeyDown(window, key) ? 1.0f : 0.0f; };
	glm::vec2 value(0.0f);
	switch (binding.Source)
	{
		case InputBindingSource::Key:
			value.x = down(binding.Code);
			break;
		case InputBindingSource::Composite:
			value.x = down(binding.Right) - down(binding.Left);
			value.y = down(binding.Up) - down(binding.Down);
			if (glm::length(value) > 1.0f)
			{
				value = glm::normalize(value); // diagonally no faster than straight
			}
			break;
		case InputBindingSource::MouseButton:
			// A press that began over the game's UI is the UI's (a click on a button doesn't also fire the gun)
			value.x = m_MouseUsed && backend.IsMouseButtonDown(window, binding.Code) && !IsMouseButtonBlocked(binding.Code) ? 1.0f : 0.0f;
			break;
		case InputBindingSource::MouseDelta:
			value = m_MouseRate;
			break;
		case InputBindingSource::MouseWheel:
			value.x = m_MouseWheel;
			break;
		case InputBindingSource::GamepadButton:
		case InputBindingSource::GamepadAxis:
		case InputBindingSource::GamepadStick:
		case InputBindingSource::GamepadDPad:
			// Every gamepad: the one moved most
			for (const InputGamepad& gamepad : m_Gamepads)
			{
				glm::vec2 pad(0.0f);
				if (binding.Source == InputBindingSource::GamepadButton)
				{
					pad.x = gamepad.Buttons[binding.Code] ? 1.0f : 0.0f;
				}
				else if (binding.Source == InputBindingSource::GamepadAxis)
				{
					const GamepadAxis code = (GamepadAxis)binding.Code;
					const bool trigger = code == GamepadAxis::LeftTrigger || code == GamepadAxis::RightTrigger;
					const bool vertical = code == GamepadAxis::LeftY || code == GamepadAxis::RightY;
					const float axis = gamepad.Get(code);
					// Triggers: -1 released to 1 pulled, as 0 to 1; stick axes: the backend's y is down, ours up
					pad.x = ApplyDeadZone(trigger ? (axis + 1.0f) * 0.5f : vertical ? -axis : axis, binding.DeadZone);
				}
				else if (binding.Source == InputBindingSource::GamepadDPad)
				{
					const auto pushed = [&](GamepadButton button) { return gamepad.IsDown(button) ? 1.0f : 0.0f; };
					pad = glm::vec2(pushed(GamepadButton::DPadRight) - pushed(GamepadButton::DPadLeft),
						pushed(GamepadButton::DPadUp) - pushed(GamepadButton::DPadDown));
					if (glm::length(pad) > 1.0f)
					{
						pad = glm::normalize(pad);
					}
				}
				else
				{
					const bool left = binding.Code == 0;
					pad = ApplyDeadZone(glm::vec2(gamepad.Get(left ? GamepadAxis::LeftX : GamepadAxis::RightX),
						-gamepad.Get(left ? GamepadAxis::LeftY : GamepadAxis::RightY)), binding.DeadZone);
				}
				if (glm::length(pad) > glm::length(value))
				{
					value = pad;
				}
			}
			break;
		case InputBindingSource::Touch:
			for (const InputTouchControl& control : m_TouchControls)
			{
				if (control.Name == binding.Control)
				{
					const glm::vec2 touch = !control.Motion ? ApplyDeadZone(control.Value, binding.DeadZone) :
						m_FrameTime > 0.0f ? control.Value / m_FrameTime : glm::vec2(0.0f);
					value = glm::length(touch) > glm::length(value) ? touch : value;
				}
			}
			break;
	}
	value *= binding.Scale;

	// What the action keeps of it: one axis, or two
	if (type != InputActionType::Axis2D)
	{
		// A 2D source on a 1D action: its x (a stick's left-right, a composite's Left and Right)
		value.y = 0.0f;
	}
	return value;
}

void InputSystem::NoteTouchesSeen()
{
	m_OpenTouches.clear();
	for (const InputTouch& touch : m_Touches)
	{
		if (touch.Phase != InputTouchPhase::Ended && touch.Phase != InputTouchPhase::Canceled)
		{
			m_OpenTouches.push_back(touch);
		}
	}
}

void InputSystem::SetTouches(const std::vector<InputTouch>& touches)
{
	m_Touches = touches;
	if (std::any_of(touches.begin(), touches.end(), [](const InputTouch& touch) { return touch.Phase == InputTouchPhase::Began; }))
	{
		m_GamepadInUse = false;
	}
	for (InputTouch touch : m_OpenTouches)
	{
		if (std::none_of(touches.begin(), touches.end(), [&](const InputTouch& other) { return other.Id == touch.Id; }))
		{
			touch.Phase = InputTouchPhase::Canceled;
			touch.Delta = glm::vec2(0.0f);
			m_Touches.push_back(touch);
		}
	}
}

bool InputSystem::SelfTestTouches()
{
	// A finger on the screen when the app is paused: canceled for as long as no script has seen it, then gone
	InputSystem input;
	InputTouch finger;
	finger.Id = 7;
	const auto isCanceled = [&]() { return input.GetTouches().size() == 1 && input.GetTouches()[0].Id == 7 && input.GetTouches()[0].Phase == InputTouchPhase::Canceled; };
	input.SetTouches({ finger });
	input.NoteTouchesSeen();
	input.SetTouches({});
	bool ok = isCanceled();
	input.SetTouches({});
	ok = ok && isCanceled();
	input.NoteTouchesSeen();
	input.SetTouches({});
	if (!ok || !input.GetTouches().empty())
	{
		Log::GetLogger()->error("Touch self-test failed: a touch that vanished");
		return false;
	}
	return true;
}

void InputSystem::Update(void* window, bool enabled, float frameTime)
{
	// In a background test run (--background) the mouse and the keys are the user's, who works in another window
	m_Enabled = enabled && window && !Application::Get()->GetCommandLine().Background;
	InputBackend& backend = InputBackend::Get();

	// The mouse: captured while the game wants it and has input (and the user didn't take it back: until a click); its
	// motion, as a rate, and the wheel's notches
	auto clicked = [&](int button)
	{
		return backend.IsMouseButtonDown(window, button) && !IsMouseButtonBlocked(button); // a click on the UI is the UI's
	};
	if (m_MouseHeldBack && (!m_MouseCaptureWanted || (m_Enabled && (clicked((int)MouseCode::ButtonLeft) || clicked((int)MouseCode::ButtonRight)))))
	{
		m_MouseHeldBack = false;
	}
	if (window)
	{
		SetMouseCaptured(window, m_Enabled && m_MouseUsed && m_MouseCaptureWanted && !m_MouseHeldBack);
	}
	m_MouseRate = glm::vec2(0.0f);
	const float wheel = backend.TakeMouseWheel();
	m_MouseWheel = m_Enabled && m_MouseUsed ? wheel : 0.0f;
	if (m_Enabled && m_MouseUsed)
	{
		const glm::dvec2 position = backend.GetMousePosition(window);
		if (m_HasMousePosition && frameTime > 0.0f)
		{
			// Pixels per second, y up (the window's y is down)
			m_MouseRate = glm::vec2(float(position.x - m_MousePosition.x), float(m_MousePosition.y - position.y)) / frameTime;
		}
		m_MousePosition = position;
		m_HasMousePosition = true;
	}
	else
	{
		m_HasMousePosition = false; // the first frame with input again starts from where the mouse is then: no jump
	}

	// The gamepads, once for all bindings
	m_Gamepads.clear();
	InputGamepad gamepad;
	for (int slot = 0; m_Enabled && slot < InputBackend::MaxGamepads; slot++)
	{
		if (backend.ReadGamepad(slot, gamepad))
		{
			m_Gamepads.push_back(gamepad);
		}
	}
	if (!m_Enabled)
	{
		SetTouches({});
		m_TouchControls.clear();
	}
	m_FrameTime = frameTime;
	m_GamepadInUse = !m_Gamepads.empty() && (m_GamepadInUse || std::any_of(m_Gamepads.begin(), m_Gamepads.end(), IsPushed));

	// A rebind listening, or its press still held: the actions read released
	UpdateRebind(window);
	const bool actionsEnabled = m_Enabled && !IsRebinding();

	for (size_t a = 0; a < m_Map.Actions.size() && a < m_States.size(); a++)
	{
		const InputAction& action = m_Map.Actions[a];
		InputActionState& state = m_States[a];

		glm::vec2 value(0.0f);
		int binding = -1;
		if (actionsEnabled)
		{
			for (size_t b = 0; b < action.Bindings.size(); b++)
			{
				const glm::vec2 bindingValue = ReadBinding(window, action.Bindings[b], action.Type);
				if (glm::length(bindingValue) > glm::length(value))
				{
					value = bindingValue;
					binding = (int)b;
				}
			}
		}

		const bool wasHeld = state.Held;
		if (action.Type == InputActionType::Button)
		{
			state.Held = glm::length(value) >= InputMap::PressPoint;
			value = glm::vec2(state.Held ? 1.0f : 0.0f, 0.0f);
		}
		else
		{
			state.Held = value != glm::vec2(0.0f);
		}
		state.Value = value;
		if (binding >= 0 || !state.PressedSinceFixed)
		{
			state.Binding = binding; // (a short press the fixed step hasn't seen yet: still where it came from)
		}
		state.PressedThisFrame = state.Held && !wasHeld;
		state.ReleasedThisFrame = !state.Held && wasHeld;
		state.PressedSinceFixed |= state.PressedThisFrame;
		state.ReleasedSinceFixed |= state.ReleasedThisFrame;
	}
}

void InputSystem::EndFixedStep()
{
	for (InputActionState& state : m_States)
	{
		state.PressedSinceFixed = false;
		state.ReleasedSinceFixed = false;
	}
}

void InputSystem::Reset(void* window)
{
	if (window)
	{
		SetMouseCaptured(window, false);
	}
	m_States.assign(m_Map.Actions.size(), InputActionState());
	m_Rebind = Rebind();
	m_Enabled = false;
	m_MouseCaptureWanted = false;
	m_MouseHeldBack = false;
	m_BlockedMouseButtons = 0;
	m_HasMousePosition = false;
	m_MouseRate = glm::vec2(0.0f);
	m_MouseWheel = 0.0f;
	m_Gamepads.clear();
	m_Touches.clear();
	m_TouchControls.clear();
	m_GamepadInUse = false;
}

const InputActionState& InputSystem::Get(const std::string& action) const
{
	for (size_t a = 0; a < m_Map.Actions.size() && a < m_States.size(); a++)
	{
		if (m_Map.Actions[a].Name == action)
		{
			return m_States[a];
		}
	}
	static const InputActionState none;
	static std::set<std::string> warned;
	if (warned.insert(action).second)
	{
		Log::GetLogger()->warn("Input: the game asks for the action '{0}', which the input map doesn't have", action);
	}
	return none;
}

bool InputSystem::IsMouseCapturedIn(void* window)
{
	return window && window == s_MouseCapturedWindow;
}

void InputSystem::SetMouseCaptured(void* window, bool captured)
{
	// Again if something else gave the cursor back meanwhile (the editor camera's drag ending)
	if (captured == m_MouseCaptured && (!captured || InputBackend::Get().IsMouseCaptured(window)))
	{
		return;
	}
	s_MouseCapturedWindow = captured ? window : (s_MouseCapturedWindow == window ? nullptr : s_MouseCapturedWindow);
	InputBackend::Get().SetMouseCaptured(window, captured);
	m_MouseCaptured = captured;
	m_HasMousePosition = false; // the cursor's coordinates change with the mode
	Log::GetLogger()->info(captured ? "Input: the mouse is the game's (the cursor hidden)" : "Input: the mouse given back (the cursor shown)");
}

// ---- Rebinding (11.4)

// The keys a rebind takes: those the input files have names for, without Escape (it gives up) and the keys the player keeps
// for itself (F3: the debug overlay, F11: fullscreen)
static bool IsRebindableKey(int key)
{
	return key != (int)KeyCode::Escape && key != (int)KeyCode::F3 && key != (int)KeyCode::F11 && std::string(InputMap::GetKeyName(key)) != "?";
}

// The first gamepad button down on any gamepad (-1: none)
static int FindGamepadButtonDown()
{
	InputGamepad gamepad;
	for (int slot = 0; slot < InputBackend::MaxGamepads; slot++)
	{
		if (!InputBackend::Get().ReadGamepad(slot, gamepad))
		{
			continue;
		}
		for (int button = 0; button < (int)GamepadButton::Count; button++)
		{
			if (gamepad.Buttons[button])
			{
				return button;
			}
		}
	}
	return -1;
}

// Anything a rebind could take, or give up with, is held
static bool IsAnythingHeld(void* window)
{
	for (int key = (int)KeyCode::Space; key <= (int)KeyCode::Menu; key++)
	{
		if ((key == (int)KeyCode::Escape || IsRebindableKey(key)) && InputBackend::Get().IsKeyDown(window, key))
		{
			return true;
		}
	}
	return InputBackend::Get().ReadMouseButtons(window) != 0 || FindGamepadButtonDown() >= 0;
}

bool InputSystem::StartRebind(const std::string& actionName, int bindingIndex, InputBindingPart part)
{
	for (size_t a = 0; a < m_Map.Actions.size(); a++)
	{
		InputAction& action = m_Map.Actions[a];
		if (action.Name != actionName)
		{
			continue;
		}
		if (bindingIndex < 0 || bindingIndex >= (int)action.Bindings.size())
		{
			return false;
		}
		InputBinding& binding = action.Bindings[bindingIndex];
		const bool composite = binding.Source == InputBindingSource::Composite;
		if (composite != (part != InputBindingPart::Whole))
		{
			return false; // a composite's keys are rebound one by one, and only a composite has parts
		}
		const bool pressable = binding.Source == InputBindingSource::Key || composite || binding.Source == InputBindingSource::MouseButton ||
			binding.Source == InputBindingSource::GamepadButton;
		if (!pressable)
		{
			return false;
		}
		m_Rebind = Rebind();
		m_Rebind.State = InputRebindState::Listening;
		m_Rebind.Action = (int)a;
		m_Rebind.Binding = bindingIndex;
		m_Rebind.Part = part;
		m_Rebind.Gamepad = binding.Source == InputBindingSource::GamepadButton;
		m_Rebind.WaitRelease = true;
		Log::GetLogger()->info("Input: rebinding '{0}' ({1}): waiting for a {2}", action.Name, InputMap::DescribeBinding(binding, part),
			m_Rebind.Gamepad ? "gamepad button" : composite ? "key" : "key or mouse button");
		return true;
	}
	return false;
}

void InputSystem::CancelRebind()
{
	if (m_Rebind.State == InputRebindState::Listening)
	{
		m_Rebind.State = InputRebindState::Cancelled;
		m_Rebind.Holding = true; // what gave up (a click on Back) is released before the actions count again
		Log::GetLogger()->info("Input: rebinding given up");
	}
}

bool InputSystem::TakeRebound(std::string& action)
{
	if (!m_Rebind.Rebound || m_Rebind.Action < 0 || m_Rebind.Action >= (int)m_Map.Actions.size())
	{
		return false;
	}
	m_Rebind.Rebound = false;
	action = m_Map.Actions[m_Rebind.Action].Name;
	return true;
}

void InputSystem::UpdateRebind(void* window)
{
	if (!window)
	{
		return;
	}
	if (m_Rebind.Holding)
	{
		m_Rebind.Holding = IsAnythingHeld(window);
		return;
	}
	if (m_Rebind.State != InputRebindState::Listening || !m_Enabled)
	{
		return; // without the window's focus nothing is pressed for it
	}
	if (m_Rebind.WaitRelease)
	{
		m_Rebind.WaitRelease = IsAnythingHeld(window);
		return;
	}

	InputBinding& binding = m_Map.Actions[m_Rebind.Action].Bindings[m_Rebind.Binding];
	const int gamepadButton = FindGamepadButtonDown();
	if (InputBackend::Get().IsKeyDown(window, KeyCode::Escape) || gamepadButton == (int)GamepadButton::Back)
	{
		CancelRebind();
		return;
	}

	// What was pressed, as the binding it becomes
	InputBinding pressed = binding;
	bool found = false;
	if (m_Rebind.Gamepad)
	{
		if (gamepadButton >= 0)
		{
			pressed.Source = InputBindingSource::GamepadButton;
			pressed.Code = gamepadButton;
			found = true;
		}
	}
	else
	{
		for (int key = (int)KeyCode::Space; key <= (int)KeyCode::Menu && !found; key++)
		{
			if (IsRebindableKey(key) && InputBackend::Get().IsKeyDown(window, key))
			{
				if (int* part = InputMap::GetCompositeKey(pressed, m_Rebind.Part))
				{
					*part = key;
				}
				else
				{
					pressed.Source = InputBindingSource::Key;
					pressed.Code = key;
				}
				found = true;
			}
		}
		for (int button = (int)MouseCode::ButtonLeft; button <= (int)MouseCode::ButtonMiddle && !found && m_Rebind.Part == InputBindingPart::Whole; button++)
		{
			if (InputBackend::Get().IsMouseButtonDown(window, button))
			{
				pressed.Source = InputBindingSource::MouseButton;
				pressed.Code = button;
				found = true;
			}
		}
	}
	if (!found)
	{
		return;
	}

	// The text the Input panel shows ("Key: J"), as an input file would have it
	switch (pressed.Source)
	{
		case InputBindingSource::Key:           pressed.Text = std::string("Key: ") + InputMap::GetKeyName(pressed.Code); break;
		case InputBindingSource::MouseButton:   pressed.Text = InputMap::DescribeBinding(pressed); pressed.Text.replace(0, 6, "Mouse: "); break;
		case InputBindingSource::GamepadButton: pressed.Text = InputMap::DescribeBinding(pressed); pressed.Text.replace(0, 8, "Gamepad: "); break;
		default: break; // a composite keeps its name
	}
	Log::GetLogger()->info("Input: '{0}' {1}: {2} instead of {3}", m_Map.Actions[m_Rebind.Action].Name,
		m_Rebind.Part == InputBindingPart::Whole ? "binding " + std::to_string(m_Rebind.Binding + 1) : "key",
		InputMap::DescribeBinding(pressed, m_Rebind.Part), InputMap::DescribeBinding(binding, m_Rebind.Part));
	binding = pressed;
	m_Rebind.State = InputRebindState::Done;
	m_Rebind.Holding = true;
	m_Rebind.Rebound = true;
}
