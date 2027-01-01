#pragma once

struct android_app;


/**
 * Android's side of the input (AndroidInputBackend.cpp): GameActivity collects the system's events on the system's thread, and the
 * window takes them between two frames. So far the gamepads'; the fingers and the Back button follow
 * (docs/android/Android_Export_Plan.html, phase 3).
 */
namespace AndroidInput
{
	// Which events the app takes: what it refuses, the system handles itself (Back leaves the app)
	void Start(android_app* app);
	// A frame begins: what was pressed and released again before it was read by now
	void BeginFrame();
	// The events collected since the last time. Also in the middle of long work, so they don't pile up
	void TakeEvents(android_app* app);
	// The app isn't in front any more: what is held is let go, its release goes to somebody else
	void ReleaseAll();
}
