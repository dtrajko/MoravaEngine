#pragma once

#include <filesystem>
#include <string>
#include <string_view>


// Writes a file so that its old content is never lost: the new content goes into a second file beside it, is ordered out
// to the disk, and only then takes the old one's place (a rename: all or nothing). A crash, a full disk or a power cut
// leaves the old file or the new one, never half of one.
namespace SafeFile
{
	enum class Format
	{
		Text,  // line ends as the system writes them (Windows: \r\n)
		Binary // the bytes as they are
	};

	// The folder must exist. False: the old file is unchanged, and error says why
	bool Write(const std::filesystem::path& path, std::string_view content, Format format, std::string& error);
}
