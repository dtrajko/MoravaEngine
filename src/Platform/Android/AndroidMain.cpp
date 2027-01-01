// The app's start: GameActivity has loaded libMoravaPlayer.so and runs android_main on a thread of the app's own, which is the
// player's main thread

#include "AndroidApp.h"

#include "Core/AppFiles.h"
#include "Core/Log.h"
#include "Player/PlayerMain.h"

#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <unistd.h>

#include <cstdlib>
#include <string>
#include <vector>


void android_main(android_app* app)
{
	AndroidApp::Set(app);
	Log::Init();
	if (app->activity->internalDataPath && chdir(app->activity->internalDataPath) == 0) // (an app starts in /, where nothing can be written)
	{
		Log::GetLogger()->info("Android: {0}, API {1}", AppFiles::GetWritableFolder(AppFiles::Folder::Data), app->activity->sdkVersion);
	}

	std::vector<std::string> arguments = AndroidApp::GetArguments();
	arguments.insert(arguments.begin(), "MoravaPlayer");
	std::vector<char*> argv;
	for (std::string& argument : arguments)
	{
		argv.push_back(argument.data());
	}
	const int exitCode = RunPlayer((int)argv.size(), argv.data());
	Log::GetLogger()->info("The player ended with {0}", exitCode);

	// The app leaves the screen, and the system says when it is done. Then the process ends: kept, the next start would find the static
	// variables of this run
	GameActivity_finish(app->activity);
	while (!app->destroyRequested)
	{
		android_poll_source* source = nullptr;
		if (ALooper_pollOnce(-1, nullptr, nullptr, reinterpret_cast<void**>(&source)) >= 0 && source)
		{
			source->process(app, source);
		}
	}
	std::_Exit(exitCode);
}
