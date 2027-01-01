#pragma once

#include <string>
#include <vector>

struct android_app;


/**
 * The Android app around the player: MoravaActivity (Platforms/Android), a GameActivity of Google's Android Game Development Kit,
 * starts libMoravaPlayer.so, whose android_main (AndroidMain.cpp) keeps the system's side of it here for the window, the files and
 * the dialogs.
 *
 * The system talks to the app on a thread of its own and waits for the answer: events are taken between two frames
 * (AndroidWindow::ProcessEvents).
 */
namespace AndroidApp
{
	void Set(android_app* app); // android_main's
	android_app* Get();

	// What a test starts the app with (Tools/Testing/Run-Android.ps1): the launch intent's text "args", split at its spaces. Only an app
	// built for debugging takes them: any other app on the phone could send them
	std::vector<std::string> GetArguments();

	// A message in the middle of the screen, until it is answered. question: with Yes and No (true: Yes), else with OK
	bool ShowMessage(const std::string& title, const std::string& message, bool question);

	// The first picture is on the screen: the activity's loading picture goes
	void HideLoading();

	// The Back button or gesture was used since this was last asked
	bool TakeBack();

	// The phone's home screen comes, the app stays in the background
	void MoveToBack();

	// The size of the window's surface, which the activity tells (0 x 0: not yet). ANativeWindow's own answer is the swapchain's size
	// once there is one, so it doesn't change when the phone is turned
	void GetSurfaceSize(int& width, int& height);

	// The display's refresh rate in Hz (0: not known)
	float GetRefreshRate();

	// The controllers the phone knows now (asks Java: after a change only), and whether one came or went since this was last asked
	struct Gamepad
	{
		int Device = 0; // the system's number for it, which its events carry
		std::string Name;
	};
	std::vector<Gamepad> GetGamepads();
	bool TakeGamepadsChanged();
}
