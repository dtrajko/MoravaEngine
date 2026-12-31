// The desktop's input (Input/InputBackend.h): GLFW's keyboard, mouse and gamepads. The window (GLFWWindow) notes the presses
// and the wheel among its events; there are no fingers

#include "Input/InputBackend.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>


// The engine's codes are GLFW's numbers
static_assert((int)KeyCode::Space == GLFW_KEY_SPACE && (int)KeyCode::Escape == GLFW_KEY_ESCAPE && (int)KeyCode::F12 == GLFW_KEY_F12);
static_assert((int)KeyCode::KP0 == GLFW_KEY_KP_0 && (int)KeyCode::Menu == GLFW_KEY_LAST && (int)MouseCode::ButtonLast == GLFW_MOUSE_BUTTON_LAST);
static_assert((int)GamepadButton::DPadLeft == GLFW_GAMEPAD_BUTTON_LAST && (int)GamepadButton::Start == GLFW_GAMEPAD_BUTTON_START);
static_assert((int)GamepadAxis::RightTrigger == GLFW_GAMEPAD_AXIS_LAST && (int)GamepadAxis::RightX == GLFW_GAMEPAD_AXIS_RIGHT_X);
static_assert(InputBackend::MaxGamepads == GLFW_JOYSTICK_LAST + 1);

static GLFWwindow* ToGLFW(void* window)
{
	return static_cast<GLFWwindow*>(window);
}

class GLFWInputBackend : public InputBackend
{
public:
	glm::dvec2 GetMousePosition(void* window) const override
	{
		glm::dvec2 position(0.0);
		glfwGetCursorPos(ToGLFW(window), &position.x, &position.y);
		return position;
	}

	void SetMouseCaptured(void* window, bool captured) override
	{
		glfwSetInputMode(ToGLFW(window), GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
		if (glfwRawMouseMotionSupported())
		{
			glfwSetInputMode(ToGLFW(window), GLFW_RAW_MOUSE_MOTION, captured ? GLFW_TRUE : GLFW_FALSE); // no pointer acceleration
		}
	}

	bool IsMouseCaptured(void* window) const override
	{
		return glfwGetInputMode(ToGLFW(window), GLFW_CURSOR) == GLFW_CURSOR_DISABLED;
	}

	bool ReadGamepad(int slot, InputGamepad& gamepad) const override
	{
		GLFWgamepadstate state;
		if (!glfwJoystickIsGamepad(slot) || !glfwGetGamepadState(slot, &state)) // (its layout from SDL's database of controllers)
		{
			return false;
		}
		for (int button = 0; button < (int)GamepadButton::Count; button++)
		{
			gamepad.Buttons[button] = state.buttons[button] == GLFW_PRESS;
		}
		std::copy(std::begin(state.axes), std::end(state.axes), std::begin(gamepad.Axes));
		return true;
	}

	std::vector<InputGamepadInfo> GetGamepads() const override
	{
		std::vector<InputGamepadInfo> gamepads;
		for (int slot = 0; slot < MaxGamepads; slot++)
		{
			if (!glfwJoystickPresent(slot))
			{
				continue;
			}
			InputGamepadInfo info;
			info.Index = slot;
			info.Mapped = glfwJoystickIsGamepad(slot);
			const char* name = info.Mapped ? glfwGetGamepadName(slot) : glfwGetJoystickName(slot);
			info.Name = name ? name : "?";
			gamepads.push_back(info);
		}
		return gamepads;
	}

protected:
	bool IsKeyHeld(void* window, int key) const override { return glfwGetKey(ToGLFW(window), key) == GLFW_PRESS; }
	bool IsMouseButtonHeld(void* window, int button) const override { return glfwGetMouseButton(ToGLFW(window), button) == GLFW_PRESS; }
};

InputBackend& InputBackend::Get()
{
	static GLFWInputBackend backend;
	return backend;
}
