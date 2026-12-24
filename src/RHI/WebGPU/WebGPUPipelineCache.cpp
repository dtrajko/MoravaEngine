#include "RHI/WebGPU/WebGPUPipelineCache.h"

#include "Core/Log.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <vector>


namespace RHI::WebGPU
{
	static constexpr const char* Extension = ".pipeline";
	static constexpr uint64_t MaxFolderBytes = 512ull * 1024 * 1024;

	struct FileHeader
	{
		char Magic[4] = { 'M', 'P', 'C', '1' };
		uint32_t KeySize = 0;
		uint64_t ValueSize = 0;
		uint64_t Checksum = 0; // of the key and the value
	};

	// FNV-1a, continued from hash
	static uint64_t Hash(const uint8_t* bytes, size_t size, uint64_t hash = 14695981039346656037ull)
	{
		for (size_t i = 0; i < size; i++)
		{
			hash = (hash ^ bytes[i]) * 1099511628211ull;
		}
		return hash;
	}

	PipelineCache::PipelineCache(const std::string& folder) : m_Folder(folder)
	{
		struct Entry
		{
			std::filesystem::path Path;
			std::filesystem::file_time_type Time;
			uint64_t Size;
		};
		std::vector<Entry> entries;
		uint64_t total = 0;
		std::error_code error;
		for (const std::filesystem::directory_entry& file : std::filesystem::directory_iterator(m_Folder, error))
		{
			std::error_code fileError;
			if (file.path().extension() == Extension && file.is_regular_file(fileError))
			{
				entries.push_back({ file.path(), file.last_write_time(fileError), file.file_size(fileError) });
				total += entries.back().Size;
			}
		}
		if (total > MaxFolderBytes)
		{
			std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.Time < b.Time; });
			for (const Entry& entry : entries)
			{
				if (total <= MaxFolderBytes / 2)
				{
					break;
				}
				std::filesystem::remove(entry.Path, error);
				total -= entry.Size;
			}
		}
		Log::GetLogger()->info("Pipeline cache (WebGPU): {1} files, {2} MB in '{0}'", folder, entries.size(), total / (1024 * 1024));
	}

	std::filesystem::path PipelineCache::GetFile(const uint8_t* key, size_t keySize) const
	{
		char name[32];
		std::snprintf(name, sizeof(name), "%016llx", (unsigned long long)Hash(key, keySize));
		return m_Folder / (std::string(name) + Extension);
	}

	size_t PipelineCache::Load(const uint8_t* key, size_t keySize, uint8_t* value, size_t valueSize) const
	{
		// Dawn asks twice, for the size and for the data: what was read for the first call is kept for the second
		thread_local std::vector<uint8_t> lastKey, lastValue;
		if (lastKey.size() != keySize || std::memcmp(lastKey.data(), key, keySize) != 0)
		{
			lastKey.clear();
			lastValue.clear();
			std::ifstream file(GetFile(key, keySize), std::ios::binary | std::ios::ate);
			const uint64_t fileSize = file ? (uint64_t)file.tellg() : 0;
			FileHeader header;
			if (fileSize < sizeof(header))
			{
				return 0;
			}
			file.seekg(0);
			file.read(reinterpret_cast<char*>(&header), sizeof(header));
			if (std::memcmp(header.Magic, FileHeader().Magic, sizeof(header.Magic)) != 0 || header.KeySize != keySize ||
				header.ValueSize != fileSize - sizeof(header) - keySize)
			{
				return 0;
			}
			std::vector<uint8_t> storedKey(keySize), storedValue((size_t)header.ValueSize);
			file.read(reinterpret_cast<char*>(storedKey.data()), (std::streamsize)storedKey.size());
			file.read(reinterpret_cast<char*>(storedValue.data()), (std::streamsize)storedValue.size());
			if (!file || std::memcmp(storedKey.data(), key, keySize) != 0 ||
				Hash(storedValue.data(), storedValue.size(), Hash(storedKey.data(), keySize)) != header.Checksum)
			{
				return 0;
			}
			lastKey = std::move(storedKey);
			lastValue = std::move(storedValue);
		}
		const size_t size = lastValue.size();
		if (value && valueSize >= size)
		{
			std::memcpy(value, lastValue.data(), size);
			lastKey.clear();
			lastValue = std::vector<uint8_t>(); // (some are megabytes)
		}
		return size;
	}

	void PipelineCache::Store(const uint8_t* key, size_t keySize, const uint8_t* value, size_t valueSize) const
	{
		if (valueSize == 0)
		{
			return;
		}
		FileHeader header;
		header.KeySize = (uint32_t)keySize;
		header.ValueSize = valueSize;
		header.Checksum = Hash(value, valueSize, Hash(key, keySize));

		// Written under another name first: a file with the key's name is always a whole one, also when the program ends here
		// or a second one writes the same
		static const uint32_t s_Run = std::random_device()();
		static std::atomic<uint32_t> s_Count = 0;
		std::error_code error;
		std::filesystem::create_directories(m_Folder, error);
		const std::filesystem::path path = GetFile(key, keySize);
		std::filesystem::path temporary = path;
		temporary += "." + std::to_string(s_Run) + "_" + std::to_string(s_Count++) + ".tmp";
		{
			std::ofstream file(temporary, std::ios::binary);
			file.write(reinterpret_cast<const char*>(&header), sizeof(header));
			file.write(reinterpret_cast<const char*>(key), (std::streamsize)keySize);
			file.write(reinterpret_cast<const char*>(value), (std::streamsize)valueSize);
			if (!file)
			{
				file.close();
				std::filesystem::remove(temporary, error);
				return; // (compiled again next time)
			}
		}
		std::filesystem::rename(temporary, path, error);
		if (error)
		{
			std::filesystem::remove(temporary, error);
		}
	}
}
