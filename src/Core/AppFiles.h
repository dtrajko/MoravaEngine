#pragma once

#include <istream>
#include <memory>
#include <string>


/**
 * Where a platform keeps an application's files: the game's pack, which is only read, and the folders the program may write in.
 * One file per platform implements it: on the desktop Platform/Desktop/DesktopFiles.cpp. What is in those folders is the
 * caller's (GameSettings::GetUserFolder: <Company>/<Product>).
 */
namespace AppFiles
{
	enum class Folder
	{
		Settings, // what the user would take along to another machine: the settings, the save data
		Data,     // what stays on this one: the log, crash dumps, caches
	};
	// UTF-8; empty when the platform doesn't say. The folder needn't exist yet
	std::string GetWritableFolder(Folder folder);

	// The finished game's pack where the platform installs it (name: AssetFiles::DefaultPackName); empty: there is none, as for the
	// engine's own player. On the desktop the game's folder becomes the current one, so a shortcut or another folder it is
	// started from doesn't matter
	std::string FindInstalledPack(const char* name);
	// A pack's bytes from its beginning, which can be read from any place in it (nullptr: it can't be opened)
	std::unique_ptr<std::istream> OpenPack(const std::string& file);
}
