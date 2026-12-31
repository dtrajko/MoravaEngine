#pragma once

#include <string>
#include <vector>


struct Project;

/**
 * What makes a built game behave like a product on someone else's machine (docs/engine/Game_Engine_Runtime_Guide.html, 11.4): a
 * log and crash dumps in the user's folder, and a message in a sentence when it can't go on.
 *
 * The log and the crash handler are for a shipped game (Project::Shipped). A developer's runs keep the standard output and the
 * debugger's view of a crash.
 */
namespace PlayerProduct
{
	// Messages are shown in a dialog only to someone who started the game as a game: not when a test or a developer named what
	// to play, or set --exit-after (nobody there to press OK)
	void SetMessagesShown(bool shown);

	// The title of the messages and the folder they name, once the project is known
	void SetProject(const Project& project);

	// Tells the player why the game can't go on: in the log, and in a dialog when one can be seen
	void ShowFatalMessage(const std::string& message);

	// Asks the player a yes or no question the same way. False also when no dialog can be seen
	bool AskPlayer(const std::string& message);

	// The GPU was lost while this scene was played (a path as projects store it): RestartAfterLostGpu needs it
	void SetLostGpuScene(const std::string& scene);

	// After the game has closed because the GPU was lost: tells the player, and if they want starts the game again in that scene.
	// arguments: the command line of this run
	void RestartAfterLostGpu(const std::vector<std::string>& arguments);

	// A shipped game's log: Player.log in the user's folder (the last run's kept as Player-previous.log), the info level unless
	// verbose. Without a folder it can write, it runs without the file
	void StartLogFile(const Project& project, bool verbose);

	// A crash from here on: a dump (Windows) and a line in the log, in the user's folder, and a message. Again after the .NET
	// runtime started: it sets its own filter
	void InstallCrashHandler(const Project& project);

	// A damaged entry of the pack: the game's files have to be installed again, it doesn't go on half loaded
	void StopOnDamagedFiles();

	// --crash-test: the check of all this. kind: abort, terminate, overflow, else a bad address
	[[noreturn]] void Crash(const std::string& kind);

	// At the normal end of the game: what is still in the log's buffer
	void FlushLog();

	// The log's file is finished: the game that starts again next (a lost GPU) keeps it as the last run's
	void CloseLogFile();

	// The first seconds of a scene (PlayerLayer's first-frames log): while on, each line of the log file is written at once and
	// the system is asked to put it on the disk (on a thread of its own: the game doesn't wait), so a computer that turns off
	// in those seconds (a laptop's power that gives out) still has the log up to its last frame. Off: the info lines every
	// two seconds, as the rest of the run
	void SetDurableLog(bool durable);
	bool HasLogFile();
}
