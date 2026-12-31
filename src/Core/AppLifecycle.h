#pragma once


// What a system tells an application about its life (Application::OnLifecycle). A phone does all of it: the player answers a call,
// turns the screen off, comes back an hour later. On a desktop the window's focus and its minimizing make the pauses
enum class AppLifecycle
{
	Pause,          // not in use any more: time and sound stop. The system may end a paused app without another word, so what
	                // must not be lost is saved now
	Resume,         // in use again
	SurfaceLost,    // the window has nothing to draw into any more
	SurfaceCreated, // it has again
	LowMemory,      // the system is short of memory: what can be read again should go
};
