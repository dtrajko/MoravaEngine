// Android's input (Input/InputBackend.h): none so far. The fingers, the gamepads and the Back button come with phase 3 of
// docs/android/Android_Export_Plan.html

#include "Input/InputBackend.h"


class AndroidInputBackend final : public InputBackend
{
public:
	glm::dvec2 GetMousePosition(void*) const override { return glm::dvec2(0.0); }
	void SetMouseCaptured(void*, bool) override {}
	bool IsMouseCaptured(void*) const override { return false; }
	bool ReadGamepad(int, InputGamepad&) const override { return false; }
	std::vector<InputGamepadInfo> GetGamepads() const override { return {}; }

protected:
	bool IsKeyHeld(void*, int) const override { return false; }
	bool IsMouseButtonHeld(void*, int) const override { return false; }
};

InputBackend& InputBackend::Get()
{
	static AndroidInputBackend backend;
	return backend;
}
