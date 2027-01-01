#pragma once

#include <functional>


/**
 * Long work on the main thread (a scene's models, the pipelines, the sky's maps) says here that it is still going on, several times a
 * second. A phone's system waits for an application's answer when it is touched, turned or put away, and after five seconds says to the
 * player that the application isn't responding. What happened takes effect later, at the frame's usual place (Window::ProcessEvents).
 */
namespace SystemEvents
{
	// The window's answer, where the platform needs one (Platform/Android/AndroidWindow.cpp); nullptr: none
	void SetAnswer(std::function<void()> answer);

	// From any thread: only the one that set the answer does something
	void Answer();
}
