#include "ShaderSource.h"

#include "Core/Assertions.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <regex>
#include <sstream>


namespace ShaderSource
{
	bool ReadTextFile(const std::filesystem::path& path, std::string& text)
	{
		std::ifstream in(path, std::ios::in | std::ios::binary);
		if (!in)
		{
			return false;
		}
		std::stringstream buffer;
		buffer << in.rdbuf();
		text = buffer.str();
		return true;
	}

	// The files a shader includes, directly or through other includes (so editing one recompiles the shaders using it)
	static void CollectShaderIncludes(const std::filesystem::path& file, std::set<std::filesystem::path>& includes)
	{
		std::string text;
		if (!ReadTextFile(file, text))
		{
			return;
		}
		static const std::regex s_IncludePattern("^[ \\t]*#[ \\t]*include[ \\t]+\"([^\"]+)\"");
		std::istringstream lines(text);
		std::string line;
		std::smatch match;
		while (std::getline(lines, line))
		{
			if (std::regex_search(line, match, s_IncludePattern))
			{
				std::filesystem::path include = (file.parent_path() / match[1].str()).lexically_normal();
				if (includes.insert(include).second)
				{
					CollectShaderIncludes(include, includes);
				}
			}
		}
	}

	std::set<std::filesystem::path> GetIncludes(const std::filesystem::path& shader)
	{
		std::set<std::filesystem::path> includes;
		CollectShaderIncludes(shader, includes);
		return includes;
	}

	bool Mentions(const std::filesystem::path& shader, const std::string& word)
	{
		std::string text;
		if (ReadTextFile(shader, text) && text.find(word) != std::string::npos)
		{
			return true;
		}
		const std::set<std::filesystem::path> includes = GetIncludes(shader);
		return std::any_of(includes.begin(), includes.end(), [&](const std::filesystem::path& include)
			{ return ReadTextFile(include, text) && text.find(word) != std::string::npos; });
	}

	bool IsOlderThanSource(const std::filesystem::path& cached, const std::filesystem::path& shader)
	{
		std::error_code error;
		auto sourceTime = std::filesystem::last_write_time(shader, error);
		if (error)
		{
			return false;
		}
		for (const std::filesystem::path& include : GetIncludes(shader))
		{
			const auto includeTime = std::filesystem::last_write_time(include, error);
			if (!error && includeTime > sourceTime)
			{
				sourceTime = includeTime;
			}
		}
		const auto cacheTime = std::filesystem::last_write_time(cached, error);
		return error || cacheTime < sourceTime;
	}

	std::map<RHI::ShaderType, std::string> SplitStages(const std::string& source)
	{
		std::map<RHI::ShaderType, std::string> stages;
		const char* typeToken = "#type";
		const size_t typeTokenLength = strlen(typeToken);
		size_t pos = source.find(typeToken, 0);
		while (pos != std::string::npos)
		{
			const size_t eol = source.find_first_of("\r\n", pos);
			MORAVA_CORE_ASSERT(eol != std::string::npos, "Syntax error");
			const size_t begin = pos + typeTokenLength + 1;
			const std::string type = source.substr(begin, eol - begin);
			MORAVA_CORE_ASSERT(type == "vertex" || type == "fragment" || type == "pixel" || type == "compute", "Invalid shader type specified");

			const size_t nextLinePos = source.find_first_not_of("\r\n", eol);
			pos = source.find(typeToken, nextLinePos);
			const RHI::ShaderType stage = type == "vertex" ? RHI::ShaderType::Vertex : type == "compute" ? RHI::ShaderType::Compute : RHI::ShaderType::Fragment;
			stages[stage] = source.substr(nextLinePos, pos - (nextLinePos == std::string::npos ? source.size() - 1 : nextLinePos));
		}
		return stages;
	}
}
