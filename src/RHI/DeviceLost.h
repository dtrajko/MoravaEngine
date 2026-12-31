#pragma once

#include <string>


/**
 * A lost device: the graphics driver stopped the GPU and started it again (work that hung or took longer than the system
 * allows, a driver that was updated or crashed, a GPU without enough power). Nothing the program made on the GPU exists any
 * more, and every later call fails without an effect: a program that goes on shows its last picture for ever, while it still
 * runs behind it (the user's laptop, 2026-12-30: docs/rendering/RHI_Plan.html, #lost-gpu).
 *
 * The backends report it where they first see it. The main loop (Application::Run) looks once a frame, tells the program
 * (the player offers to start the game again, the editor saves the scene's unsaved changes beside it) and ends.
 */
namespace RHI
{
	// By the backends, from any thread; only the first report counts. how: where it was seen, for the log
	void ReportDeviceLost(const std::string& how);
	bool IsDeviceLost();
}
