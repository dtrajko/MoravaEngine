#include "RHI/GpuSpeed.h"

#include "Core/Log.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>


namespace RHI
{
	// The first line of the file. Raised when the test changes: its old numbers mean something else then
	static const char* const FileVersion = "GPU speeds 1";

	static std::string s_File;
	static std::map<std::string, GpuSpeed> s_Speeds;
	static bool s_IsRead = false;

	static std::string GetKey(const GpuDescription& gpu)
	{
		std::string key = gpu.API + " | " + gpu.Name + " | " + gpu.Driver;
		for (char& c : key)
		{
			c = c == '\t' || c == '\n' || c == '\r' ? ' ' : c;
		}
		return key;
	}

	// A line each: speed, ray tracing speed, 1 for a failed test, the key; a tab between them
	static void ReadFile()
	{
		if (s_IsRead)
		{
			return;
		}
		s_IsRead = true;
		std::ifstream file(std::filesystem::u8path(s_File));
		std::string line;
		if (s_File.empty() || !std::getline(file, line) || line.compare(0, std::string(FileVersion).size(), FileVersion) != 0)
		{
			return;
		}
		while (std::getline(file, line))
		{
			GpuSpeed speed;
			int failed = 0, read = 0;
			if (std::sscanf(line.c_str(), "%f\t%f\t%d\t%n", &speed.Speed, &speed.RayTracingSpeed, &failed, &read) == 3 && read > 0 &&
				speed.Speed >= 0.0f && speed.RayTracingSpeed >= 0.0f)
			{
				speed.Failed = failed != 0;
				std::string key = line.substr((size_t)read);
				key.erase(key.find_last_not_of('\r') + 1);
				s_Speeds[key] = speed;
			}
		}
	}

	static void WriteFile()
	{
		if (s_File.empty())
		{
			return;
		}
		const std::filesystem::path path = std::filesystem::u8path(s_File);
		std::error_code error;
		std::filesystem::create_directories(path.parent_path(), error);
		std::ofstream file(path, std::ios::trunc);
		file << FileVersion << "\n";
		for (const auto& [key, kept] : s_Speeds)
		{
			char numbers[64];
			std::snprintf(numbers, sizeof(numbers), "%.2f\t%.2f\t%d\t", kept.Speed, kept.RayTracingSpeed, kept.Failed ? 1 : 0);
			file << numbers << key << "\n";
		}
		if (!file.flush())
		{
			Log::GetLogger()->warn("GPU speed: '{0}' can't be written, it is measured again in the next run", s_File);
		}
	}

	void SetGpuSpeedFile(const std::string& path)
	{
		s_File = path;
		s_Speeds.clear();
		s_IsRead = false;
	}

	std::optional<GpuSpeed> FindGpuSpeed(const GpuDescription& gpu)
	{
		ReadFile();
		const auto found = s_Speeds.find(GetKey(gpu));
		return found == s_Speeds.end() ? std::nullopt : std::optional<GpuSpeed>(found->second);
	}

	void KeepGpuSpeed(const GpuDescription& gpu, const GpuSpeed& speed)
	{
		ReadFile();
		s_Speeds[GetKey(gpu)] = speed;
		WriteFile();
	}

	void ForgetGpuSpeed(const GpuDescription& gpu)
	{
		ReadFile();
		s_Speeds.erase(GetKey(gpu));
		WriteFile();
	}

	void AddGpuSpeeds(std::vector<GpuDescription>& gpus)
	{
		for (GpuDescription& gpu : gpus)
		{
			if (const std::optional<GpuSpeed> speed = FindGpuSpeed(gpu))
			{
				gpu.Speed = speed->Speed;
				gpu.RayTracingSpeed = speed->RayTracingSpeed;
				gpu.SpeedTestFailed = speed->Failed;
			}
		}
	}

	std::vector<int> FindGpusToMeasure(const std::vector<GpuDescription>& gpus, const std::string& asked)
	{
		std::vector<int> candidates;
		const GpuChoice choice = ChooseGpu(gpus, asked);
		if (!asked.empty() && choice.AskedProblem.empty())
		{
			return candidates; // (the one asked for is used, however fast it is)
		}
		for (int i = 0; i < (int)gpus.size(); i++)
		{
			if (IsWorthMeasuring(gpus[i]))
			{
				candidates.push_back(i);
			}
		}
		if (candidates.size() < 2)
		{
			return {};
		}
		std::vector<int> missing;
		for (int candidate : candidates)
		{
			if (!FindGpuSpeed(gpus[candidate]))
			{
				missing.push_back(candidate);
			}
		}
		return missing;
	}
}
