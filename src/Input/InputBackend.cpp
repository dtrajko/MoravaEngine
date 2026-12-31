#include "InputBackend.h"

#include "Core/Log.h"

#include <algorithm>


// ---- The fingers

int InputTouches::Find(int finger) const
{
	for (size_t i = 0; i < m_Fingers.size(); i++)
	{
		if (m_Fingers[i].Number == finger && !m_Fingers[i].Lifted)
		{
			return (int)i;
		}
	}
	return -1;
}

void InputTouches::Lift(size_t touch, InputTouchPhase end)
{
	m_Fingers[touch].Lifted = true;
	m_Fingers[touch].End = end;
	if (m_Touches[touch].Phase != InputTouchPhase::Began)
	{
		m_Touches[touch].Phase = end; // (one that began in this frame is seen beginning now, and ends in the next)
	}
}

void InputTouches::Press(int finger, const glm::vec2& position)
{
	Release(finger, position); // (when its release never came)
	InputTouch touch;
	touch.Id = m_NextId++;
	touch.Position = position;
	m_Touches.push_back(touch);
	m_Fingers.push_back({ finger });
}

void InputTouches::Move(int finger, const glm::vec2& position)
{
	const int index = Find(finger);
	if (index < 0 || m_Touches[index].Position == position)
	{
		return;
	}
	InputTouch& touch = m_Touches[index];
	touch.Delta += position - touch.Position;
	touch.Position = position;
	if (touch.Phase == InputTouchPhase::Stationary)
	{
		touch.Phase = InputTouchPhase::Moved;
	}
}

void InputTouches::Release(int finger, const glm::vec2& position)
{
	Move(finger, position);
	if (const int index = Find(finger); index >= 0)
	{
		Lift((size_t)index, InputTouchPhase::Ended);
	}
}

void InputTouches::Cancel()
{
	for (size_t i = 0; i < m_Touches.size(); i++)
	{
		if (!m_Fingers[i].Lifted)
		{
			Lift(i, InputTouchPhase::Canceled);
		}
	}
}

void InputTouches::BeginFrame()
{
	for (size_t i = m_Touches.size(); i-- > 0;)
	{
		InputTouch& touch = m_Touches[i];
		if (touch.Phase == InputTouchPhase::Ended || touch.Phase == InputTouchPhase::Canceled)
		{
			m_Touches.erase(m_Touches.begin() + i);
			m_Fingers.erase(m_Fingers.begin() + i);
			continue;
		}
		touch.Phase = m_Fingers[i].Lifted ? m_Fingers[i].End : InputTouchPhase::Stationary;
		touch.Delta = glm::vec2(0.0f);
	}
}

bool InputTouches::SelfTest()
{
	InputTouches touches;
	const auto is = [&touches](size_t index, InputTouchPhase phase, const glm::vec2& position, const glm::vec2& delta)
	{
		const std::vector<InputTouch>& list = touches.Get();
		return index < list.size() && list[index].Phase == phase && list[index].Position == position && list[index].Delta == delta;
	};
	const auto fail = [](const char* what)
	{
		Log::GetLogger()->error("Touch self-test failed: {0}", what);
		return false;
	};
	const glm::vec2 none(0.0f), a(10.0f, 20.0f), b(15.0f, 20.0f), c(300.0f, 100.0f);

	// One finger: down, still, moved twice within a frame, lifted
	touches.BeginFrame();
	touches.Press(0, a);
	const int first = touches.Get()[0].Id;
	bool ok = is(0, InputTouchPhase::Began, a, none);
	touches.BeginFrame();
	ok = ok && is(0, InputTouchPhase::Stationary, a, none);
	touches.BeginFrame();
	touches.Move(0, c);
	touches.Move(0, b);
	ok = ok && is(0, InputTouchPhase::Moved, b, b - a);
	// A second finger meanwhile
	touches.Press(1, c);
	ok = ok && is(1, InputTouchPhase::Began, c, none);
	touches.BeginFrame();
	touches.Release(0, b);
	ok = ok && is(0, InputTouchPhase::Ended, b, none) && is(1, InputTouchPhase::Stationary, c, none) && touches.Get()[0].Id == first;
	touches.BeginFrame();
	ok = ok && touches.Get().size() == 1 && is(0, InputTouchPhase::Stationary, c, none);
	if (!ok)
	{
		return fail("two fingers");
	}

	// The system takes the finger
	touches.Cancel();
	ok = is(0, InputTouchPhase::Canceled, c, none);
	touches.BeginFrame();
	if (!ok || !touches.Get().empty())
	{
		return fail("a canceled touch");
	}

	// Two taps with the same finger within one frame: both begin in it, and end in the next
	touches.Press(0, a);
	touches.Release(0, a);
	touches.Press(0, c);
	touches.Release(0, c);
	ok = touches.Get().size() == 2 && is(0, InputTouchPhase::Began, a, none) && is(1, InputTouchPhase::Began, c, none) && touches.Get()[0].Id != touches.Get()[1].Id;
	touches.BeginFrame();
	ok = ok && is(0, InputTouchPhase::Ended, a, none) && is(1, InputTouchPhase::Ended, c, none);
	touches.BeginFrame();
	return ok && touches.Get().empty() ? true : fail("two taps in a frame");
}

// ---- The keyboard and the mouse

bool InputBackend::WasPressed(void* window, int code, bool mouse) const
{
	return std::any_of(m_Pressed.begin(), m_Pressed.end(), [&](const Press& press)
	{
		return press.Window == window && press.Code == code && press.Mouse == mouse;
	});
}

bool InputBackend::IsKeyDown(void* window, int key) const
{
	return window && key >= 0 && (IsKeyHeld(window, key) || WasPressed(window, key, false));
}

bool InputBackend::IsMouseButtonDown(void* window, int button) const
{
	return window && button >= 0 && (IsMouseButtonHeld(window, button) || WasPressed(window, button, true));
}

uint32_t InputBackend::ReadMouseButtons(void* window) const
{
	uint32_t buttons = 0;
	for (int button = 0; window && button <= (int)MouseCode::ButtonLast; button++)
	{
		buttons |= IsMouseButtonDown(window, button) ? 1u << button : 0u;
	}
	return buttons;
}

void InputBackend::BeginEvents()
{
	m_Pressed.clear();
	m_Touches.BeginFrame();
}

float InputBackend::TakeMouseWheel()
{
	const float notches = m_MouseWheel;
	m_MouseWheel = 0.0f;
	return notches;
}
