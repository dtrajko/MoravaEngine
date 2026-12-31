// The application's files on Windows, Linux and macOS (Core/AppFiles.h): plain files, the pack beside the executable

#include "Core/AppFiles.h"

#include "Core/Process.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <system_error>


namespace fs = std::filesystem;

namespace AppFiles
{
#if defined(_WIN32)
	static std::string GetEnvironmentFolder(const wchar_t* variable)
	{
		const wchar_t* folder = _wgetenv(variable);
		return folder && *folder ? fs::path(folder).u8string() : std::string();
	}

	std::string GetWritableFolder(Folder folder)
	{
		return GetEnvironmentFolder(folder == Folder::Settings ? L"APPDATA" : L"LOCALAPPDATA");
	}
#else
	// A folder of the variable, else one in the user's home
	static std::string GetEnvironmentFolder(const char* variable, const char* inHome)
	{
		const char* folder = variable ? std::getenv(variable) : nullptr;
		if (folder && *folder)
		{
			return folder;
		}
		const char* home = std::getenv("HOME");
		return home && *home ? (fs::u8path(home) / inHome).u8string() : std::string();
	}

	std::string GetWritableFolder(Folder folder)
	{
#if defined(__APPLE__)
		(void)folder; // both in one
		return GetEnvironmentFolder(nullptr, "Library/Application Support");
#else
		return folder == Folder::Settings ? GetEnvironmentFolder("XDG_CONFIG_HOME", ".config") : GetEnvironmentFolder("XDG_DATA_HOME", ".local/share");
#endif
	}
#endif

	std::string FindInstalledPack(const char* name)
	{
		std::error_code error;
		const fs::path folder = Process::GetResourceFolder(); // the executable's (a macOS app's Resources)
		if (!fs::is_regular_file(folder / name, error))
		{
			return std::string();
		}
		fs::current_path(folder, error);
		return (folder / name).u8string();
	}

	std::unique_ptr<std::istream> OpenPack(const std::string& file)
	{
		auto in = std::make_unique<std::ifstream>(fs::u8path(file), std::ios::binary);
		return *in ? std::move(in) : nullptr;
	}
}
