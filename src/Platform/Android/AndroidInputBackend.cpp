// Android's input (Input/InputBackend.h): the gamepads, the fingers, and the Back button as the Escape key

#include "AndroidInput.h"

#include "AndroidApp.h"

#include "Core/Log.h"
#include "Input/InputBackend.h"

#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <algorithm>
#include <array>
#include <cstddef>


// Android tells the changes, the engine asks for the state: kept here, per slot
class AndroidInputBackend final : public InputBackend
{
public:
	glm::dvec2 GetMousePosition(void*) const override { return glm::dvec2(-1.0); } // (none)
	void SetMouseCaptured(void*, bool captured) override { m_MouseCaptured = captured; } // (a game may ask for it; there is none)
	bool IsMouseCaptured(void*) const override { return m_MouseCaptured; }

	bool ReadGamepad(int slot, InputGamepad& gamepad) const override;
	std::vector<InputGamepadInfo> GetGamepads() const override;

	void BeginFrame();
	void UpdateGamepads(); // those that came and went
	void OnKey(const GameActivityKeyEvent& event);
	void OnMotion(const GameActivityMotionEvent& event);
	void OnTouch(const GameActivityMotionEvent& event);
	void ReleaseAll();

protected:
	bool IsKeyHeld(void*, int key) const override { return m_Back && key == (int)KeyCode::Escape; }
	bool IsMouseButtonHeld(void*, int) const override { return false; }

private:
	using Buttons = std::array<bool, (size_t)GamepadButton::Count>;
	static constexpr int NoDevice = -2; // (-1: Android's for its own shell, "input gamepad keyevent")

	struct Pad
	{
		int Device = NoDevice;
		std::string Name;
		Buttons Keys = {};    // held
		Buttons Hat = {};     // held: the D-pad, which most controllers report as two axes
		Buttons Pressed = {}; // since the last frame, and perhaps released again
		bool TriggerKeys[2] = {}; // left and right, of a controller whose triggers are buttons
		float Axes[(size_t)GamepadAxis::Count] = {}; // the triggers: 0 released, 1 pulled

		bool IsConnected() const { return Device != NoDevice; }
		void Release();
	};
	Pad* Find(int device);

	std::array<Pad, MaxGamepads> m_Pads;
	bool m_MouseCaptured = false;
	bool m_Back = false; // for one frame
};

static AndroidInputBackend& GetBackend()
{
	static AndroidInputBackend backend;
	return backend;
}

InputBackend& InputBackend::Get()
{
	return GetBackend();
}

// ---- Android's numbers

// The button of a key (Count: none of a gamepad's)
static GamepadButton ToButton(int32_t key)
{
	switch (key)
	{
		case AKEYCODE_BUTTON_A:      return GamepadButton::A;
		case AKEYCODE_BUTTON_B:      return GamepadButton::B;
		case AKEYCODE_BUTTON_X:      return GamepadButton::X;
		case AKEYCODE_BUTTON_Y:      return GamepadButton::Y;
		case AKEYCODE_BUTTON_L1:     return GamepadButton::LeftBumper;
		case AKEYCODE_BUTTON_R1:     return GamepadButton::RightBumper;
		case AKEYCODE_BUTTON_SELECT: return GamepadButton::Back;
		case AKEYCODE_BACK:          return GamepadButton::Back; // (some controllers' middle buttons)
		case AKEYCODE_MENU:
		case AKEYCODE_BUTTON_START:  return GamepadButton::Start;
		case AKEYCODE_BUTTON_MODE:   return GamepadButton::Guide;
		case AKEYCODE_BUTTON_THUMBL: return GamepadButton::LeftThumb;
		case AKEYCODE_BUTTON_THUMBR: return GamepadButton::RightThumb;
		case AKEYCODE_DPAD_UP:       return GamepadButton::DPadUp;
		case AKEYCODE_DPAD_RIGHT:    return GamepadButton::DPadRight;
		case AKEYCODE_DPAD_DOWN:     return GamepadButton::DPadDown;
		case AKEYCODE_DPAD_LEFT:     return GamepadButton::DPadLeft;
		default:                     return GamepadButton::Count;
	}
}

// -1: not a trigger, 0: the left one, 1: the right one
static int ToTrigger(int32_t key)
{
	return key == AKEYCODE_BUTTON_L2 ? 0 : key == AKEYCODE_BUTTON_R2 ? 1 : -1;
}

static bool IsFrom(int32_t source, int32_t kind)
{
	return (source & kind) == kind;
}

static bool IsGamepadKey(const GameActivityKeyEvent& event)
{
	return (IsFrom(event.source, AINPUT_SOURCE_GAMEPAD) || IsFrom(event.source, AINPUT_SOURCE_JOYSTICK)) &&
		(ToButton(event.keyCode) != GamepadButton::Count || ToTrigger(event.keyCode) >= 0);
}

// ---- The gamepads

void AndroidInputBackend::Pad::Release()
{
	Keys.fill(false);
	Hat.fill(false);
	Pressed.fill(false);
	std::fill(std::begin(TriggerKeys), std::end(TriggerKeys), false);
	std::fill(std::begin(Axes), std::end(Axes), 0.0f);
}

AndroidInputBackend::Pad* AndroidInputBackend::Find(int device)
{
	const auto found = std::find_if(m_Pads.begin(), m_Pads.end(), [&](const Pad& pad) { return pad.Device == device; });
	return found != m_Pads.end() ? &*found : nullptr;
}

// Who stays keeps the slot
void AndroidInputBackend::UpdateGamepads()
{
	if (!AndroidApp::TakeGamepadsChanged())
	{
		return;
	}
	const std::vector<AndroidApp::Gamepad> gamepads = AndroidApp::GetGamepads();
	for (Pad& pad : m_Pads)
	{
		const bool there = std::any_of(gamepads.begin(), gamepads.end(), [&](const AndroidApp::Gamepad& gamepad) { return gamepad.Device == pad.Device; });
		if (pad.IsConnected() && !there)
		{
			Log::GetLogger()->info("Input: gamepad {0} is gone: {1}", &pad - m_Pads.data() + 1, pad.Name);
			pad = Pad();
		}
	}
	for (const AndroidApp::Gamepad& gamepad : gamepads)
	{
		Pad* pad = Find(gamepad.Device) ? nullptr : Find(NoDevice);
		if (pad)
		{
			pad->Device = gamepad.Device;
			pad->Name = gamepad.Name;
			Log::GetLogger()->info("Input: gamepad {0} connected: {1}", pad - m_Pads.data() + 1, pad->Name);
		}
	}
}

void AndroidInputBackend::BeginFrame()
{
	for (Pad& pad : m_Pads)
	{
		pad.Pressed.fill(false);
	}
	m_Back = !m_Back && AndroidApp::TakeBack(); // (pressed twice: released for a frame in between)
}

void AndroidInputBackend::ReleaseAll()
{
	NoteTouches().Cancel();
	for (Pad& pad : m_Pads)
	{
		pad.Release();
	}
}

void AndroidInputBackend::OnKey(const GameActivityKeyEvent& event)
{
	Pad* pad = Find(event.deviceId);
	if (!pad || (event.action != AKEY_EVENT_ACTION_DOWN && event.action != AKEY_EVENT_ACTION_UP))
	{
		return;
	}
	const bool down = event.action == AKEY_EVENT_ACTION_DOWN;
	if (const int trigger = ToTrigger(event.keyCode); trigger >= 0)
	{
		pad->TriggerKeys[trigger] = down;
	}
	else if (const size_t button = (size_t)ToButton(event.keyCode); button < pad->Keys.size())
	{
		pad->Pressed[button] |= down && !pad->Keys[button]; // (a held key is told again and again)
		pad->Keys[button] = down;
	}
}

void AndroidInputBackend::OnMotion(const GameActivityMotionEvent& event)
{
	Pad* pad = Find(event.deviceId);
	if (!pad || event.pointerCount == 0)
	{
		return;
	}
	const auto read = [&](int32_t axis) { return GameActivityPointerAxes_getAxisValue(&event.pointers[0], axis); };
	pad->Axes[(size_t)GamepadAxis::LeftX] = read(AMOTION_EVENT_AXIS_X);
	pad->Axes[(size_t)GamepadAxis::LeftY] = read(AMOTION_EVENT_AXIS_Y);
	pad->Axes[(size_t)GamepadAxis::RightX] = read(AMOTION_EVENT_AXIS_Z);
	pad->Axes[(size_t)GamepadAxis::RightY] = read(AMOTION_EVENT_AXIS_RZ);
	// (a controller has one of the two)
	pad->Axes[(size_t)GamepadAxis::LeftTrigger] = std::max(read(AMOTION_EVENT_AXIS_LTRIGGER), read(AMOTION_EVENT_AXIS_BRAKE));
	pad->Axes[(size_t)GamepadAxis::RightTrigger] = std::max(read(AMOTION_EVENT_AXIS_RTRIGGER), read(AMOTION_EVENT_AXIS_GAS));

	const float hatX = read(AMOTION_EVENT_AXIS_HAT_X), hatY = read(AMOTION_EVENT_AXIS_HAT_Y); // (y down)
	const auto push = [&](GamepadButton button, bool down)
	{
		pad->Pressed[(size_t)button] |= down && !pad->Hat[(size_t)button];
		pad->Hat[(size_t)button] = down;
	};
	push(GamepadButton::DPadLeft, hatX < -0.5f);
	push(GamepadButton::DPadRight, hatX > 0.5f);
	push(GamepadButton::DPadUp, hatY < -0.5f);
	push(GamepadButton::DPadDown, hatY > 0.5f);
}

void AndroidInputBackend::OnTouch(const GameActivityMotionEvent& event)
{
	// An event is about one finger that came or went, or about all that moved
	const uint32_t index = (uint32_t)(event.action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
	if (index >= event.pointerCount)
	{
		return;
	}
	const auto position = [&](uint32_t pointer)
	{
		return glm::vec2(GameActivityPointerAxes_getX(&event.pointers[pointer]), GameActivityPointerAxes_getY(&event.pointers[pointer]));
	};
	switch (event.action & AMOTION_EVENT_ACTION_MASK)
	{
		case AMOTION_EVENT_ACTION_DOWN:
		case AMOTION_EVENT_ACTION_POINTER_DOWN:
			NoteTouches().Press(event.pointers[index].id, position(index));
			break;
		case AMOTION_EVENT_ACTION_MOVE:
			for (uint32_t pointer = 0; pointer < event.pointerCount; pointer++)
			{
				NoteTouches().Move(event.pointers[pointer].id, position(pointer));
			}
			break;
		case AMOTION_EVENT_ACTION_UP:
		case AMOTION_EVENT_ACTION_POINTER_UP:
			NoteTouches().Release(event.pointers[index].id, position(index));
			break;
		case AMOTION_EVENT_ACTION_CANCEL:
			NoteTouches().Cancel();
			break;
		default:
			break;
	}
}

bool AndroidInputBackend::ReadGamepad(int slot, InputGamepad& gamepad) const
{
	if (slot < 0 || slot >= (int)m_Pads.size() || !m_Pads[slot].IsConnected())
	{
		return false;
	}
	const Pad& pad = m_Pads[slot];
	for (size_t button = 0; button < pad.Keys.size(); button++)
	{
		gamepad.Buttons[button] = pad.Keys[button] || pad.Hat[button] || pad.Pressed[button];
	}
	std::copy(std::begin(pad.Axes), std::end(pad.Axes), std::begin(gamepad.Axes));
	for (int side = 0; side < 2; side++) // (the engine's triggers go from -1 to 1)
	{
		float& axis = gamepad.Axes[(size_t)GamepadAxis::LeftTrigger + side];
		axis = (pad.TriggerKeys[side] ? 1.0f : std::clamp(axis, 0.0f, 1.0f)) * 2.0f - 1.0f;
	}
	return true;
}

std::vector<InputGamepadInfo> AndroidInputBackend::GetGamepads() const
{
	std::vector<InputGamepadInfo> gamepads;
	for (size_t slot = 0; slot < m_Pads.size(); slot++)
	{
		if (m_Pads[slot].IsConnected())
		{
			gamepads.push_back({ (int)slot, m_Pads[slot].Name, true }); // (Android knows the controllers' layouts)
		}
	}
	return gamepads;
}

// ---- The window's calls

namespace AndroidInput
{
	void Start(android_app* app)
	{
		for (int32_t axis : { AMOTION_EVENT_AXIS_Z, AMOTION_EVENT_AXIS_RZ, AMOTION_EVENT_AXIS_LTRIGGER, AMOTION_EVENT_AXIS_RTRIGGER,
			AMOTION_EVENT_AXIS_BRAKE, AMOTION_EVENT_AXIS_GAS, AMOTION_EVENT_AXIS_HAT_X, AMOTION_EVENT_AXIS_HAT_Y })
		{
			GameActivityPointerAxes_enableAxis(axis); // (x and y are on)
		}
		// (on the system's thread)
		android_app_set_key_event_filter(app, [](const GameActivityKeyEvent* event) { return IsGamepadKey(*event); });
		android_app_set_motion_event_filter(app, [](const GameActivityMotionEvent* event)
		{
			return IsFrom(event->source, AINPUT_SOURCE_JOYSTICK) || (event->source & AINPUT_SOURCE_CLASS_POINTER) != 0;
		});
	}

	void BeginFrame()
	{
		GetBackend().BeginFrame();
	}

	void TakeEvents(android_app* app)
	{
		AndroidInputBackend& backend = GetBackend();
		backend.UpdateGamepads();
		android_input_buffer* events = android_app_swap_input_buffers(app);
		if (!events)
		{
			return;
		}
		for (uint64_t i = 0; i < events->keyEventsCount; i++)
		{
			backend.OnKey(events->keyEvents[i]);
		}
		for (uint64_t i = 0; i < events->motionEventsCount; i++)
		{
			const GameActivityMotionEvent& event = events->motionEvents[i];
			if ((event.source & AINPUT_SOURCE_CLASS_POINTER) != 0) // (a finger, a pen, a mouse's button)
			{
				backend.OnTouch(event);
			}
			else
			{
				backend.OnMotion(event);
			}
		}
		android_app_clear_key_events(events);
		android_app_clear_motion_events(events);
	}

	void ReleaseAll()
	{
		GetBackend().ReleaseAll();
	}
}
