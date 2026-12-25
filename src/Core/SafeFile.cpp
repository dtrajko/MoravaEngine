#include "SafeFile.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <system_error>
#include <thread>

#if defined(_WIN32)
	#include <io.h>
#else
	#include <unistd.h>
#endif


namespace SafeFile
{
	static std::FILE* Open(const std::filesystem::path& path, Format format)
	{
#if defined(_WIN32)
		return _wfopen(path.c_str(), format == Format::Text ? L"w" : L"wb");
#else
		(void)format; // (the same here)
		return std::fopen(path.c_str(), "wb");
#endif
	}

	// The system may keep written content in its memory for a while: this waits until the disk has it
	static bool FlushToDisk(std::FILE* file)
	{
		if (std::fflush(file) != 0)
		{
			return false;
		}
#if defined(_WIN32)
		return _commit(_fileno(file)) == 0;
#else
		return fsync(fileno(file)) == 0;
#endif
	}

	bool Write(const std::filesystem::path& path, std::string_view content, Format format, std::string& error)
	{
		std::filesystem::path written = path;
		written += ".tmp";
		std::error_code code;

		std::FILE* file = Open(written, format);
		bool complete = file && std::fwrite(content.data(), 1, content.size(), file) == content.size() && FlushToDisk(file);
		int reason = complete ? 0 : errno;
		if (file && std::fclose(file) != 0 && complete)
		{
			complete = false;
			reason = errno;
		}
		if (!complete)
		{
			error = "'" + path.u8string() + "' can't be written: " + std::generic_category().message(reason);
			if (file)
			{
				std::filesystem::remove(written, code);
			}
			return false;
		}

		// On Windows the exchange fails while another program (a virus scanner, a backup) has the old file open: mostly
		// a matter of milliseconds
		for (int attempt = 0; attempt < 5; attempt++)
		{
			if (attempt > 0)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(20));
			}
			std::filesystem::rename(written, path, code);
			if (!code)
			{
				return true;
			}
		}
		error = "'" + path.u8string() + "' can't be replaced: " + code.message();
		std::filesystem::remove(written, code);
		return false;
	}
}
