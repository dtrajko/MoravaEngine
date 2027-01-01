#include "RHI/Vulkan/VulkanPipelineCache.h"

#include "Core/Log.h"
#include "Core/SystemEvents.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>


namespace fs = std::filesystem;

namespace RHI::Vulkan
{
	static constexpr char Magic[4] = { 'M', 'V', 'P', 'C' };
	static constexpr size_t LargestFile = 64u << 20; // more has grown over many versions of a game: begun again

	struct FileHeader
	{
		char Magic[4];
		uint32_t Size;
		uint64_t Hash; // a damaged file never reaches the driver: not every one checks it
	};

	static uint64_t HashBytes(const uint8_t* bytes, size_t size)
	{
		uint64_t hash = 14695981039346656037ull;
		for (size_t i = 0; i < size; i++)
		{
			hash = (hash ^ bytes[i]) * 1099511628211ull;
		}
		return hash;
	}

	// The file's contents, if they are whole and this driver's (empty: not)
	static std::vector<uint8_t> ReadCacheFile(const std::string& file, const VkPhysicalDeviceProperties& properties)
	{
		std::ifstream in(fs::u8path(file), std::ios::binary);
		FileHeader header = {};
		if (!in.read(reinterpret_cast<char*>(&header), sizeof(header)) || memcmp(header.Magic, Magic, sizeof(Magic)) != 0 || header.Size > LargestFile)
		{
			return {};
		}
		std::vector<uint8_t> bytes(header.Size);
		VkPipelineCacheHeaderVersionOne vulkan = {};
		if (bytes.size() < sizeof(vulkan) || !in.read(reinterpret_cast<char*>(bytes.data()), (std::streamsize)bytes.size()) || HashBytes(bytes.data(), bytes.size()) != header.Hash)
		{
			return {};
		}
		memcpy(&vulkan, bytes.data(), sizeof(vulkan));
		const bool isThisDriver = vulkan.vendorID == properties.vendorID && vulkan.deviceID == properties.deviceID &&
			memcmp(vulkan.pipelineCacheUUID, properties.pipelineCacheUUID, VK_UUID_SIZE) == 0;
		return isThisDriver ? bytes : std::vector<uint8_t>();
	}

	void VulkanPipelineCache::Create(VkDevice device, const VkPhysicalDeviceProperties& properties, const std::string& folder)
	{
		if (folder.empty())
		{
			return;
		}
		m_Device = device;
		char name[64];
		snprintf(name, sizeof(name), "/Vulkan_%04x_%04x.bin", properties.vendorID, properties.deviceID);
		m_File = folder + name;
		const std::vector<uint8_t> bytes = ReadCacheFile(m_File, properties);
		VkPipelineCacheCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
		info.initialDataSize = bytes.size();
		info.pInitialData = bytes.data();
		if (vkCreatePipelineCache(device, &info, nullptr, &m_Cache) != VK_SUCCESS)
		{
			m_Cache = VK_NULL_HANDLE;
			Log::GetLogger()->warn("RHI Vulkan: no pipeline cache: every start compiles the pipelines again");
			return;
		}
		m_StoredSize = bytes.size();
		if (bytes.empty())
		{
			Log::GetLogger()->info("RHI Vulkan: no compiled pipelines kept yet for this driver: this start takes longer");
		}
		else
		{
			Log::GetLogger()->info("RHI Vulkan: {0:.1f} MB of compiled pipelines from the last runs", bytes.size() / (1024.0 * 1024.0));
		}
	}

	void VulkanPipelineCache::Destroy()
	{
		if (m_Cache)
		{
			Write();
			vkDestroyPipelineCache(m_Device, m_Cache, nullptr);
			m_Cache = VK_NULL_HANDLE;
		}
	}

	void VulkanPipelineCache::NoteMade(Time start)
	{
		SystemEvents::Answer(); // (one may take a second on a phone)
		const Time now = std::chrono::steady_clock::now();
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_New++;
		m_NewMs += std::chrono::duration<double, std::milli>(now - start).count();
		m_LastMade = now;
	}

	void VulkanPipelineCache::Update()
	{
		if (!m_Cache)
		{
			return;
		}
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			if (m_New == 0 || std::chrono::steady_clock::now() - m_LastMade < std::chrono::seconds(2))
			{
				return;
			}
		}
		Write();
	}

	void VulkanPipelineCache::Write()
	{
		uint32_t made = 0;
		double ms = 0.0;
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			std::swap(made, m_New);
			std::swap(ms, m_NewMs);
		}
		size_t size = 0;
		if (made == 0 || vkGetPipelineCacheData(m_Device, m_Cache, &size, nullptr) != VK_SUCCESS)
		{
			return;
		}
		Log::GetLogger()->info("RHI Vulkan: {0} pipelines made in {1:.0f} ms, {2:.1f} MB kept for the next start", made, ms, size / (1024.0 * 1024.0));
		std::vector<uint8_t> bytes(size);
		if (size == m_StoredSize || size == 0 || size > LargestFile || vkGetPipelineCacheData(m_Device, m_Cache, &size, bytes.data()) != VK_SUCCESS)
		{
			return; // (nothing the file doesn't have)
		}
		bytes.resize(size);
		FileHeader header = {};
		memcpy(header.Magic, Magic, sizeof(Magic));
		header.Size = (uint32_t)size;
		header.Hash = HashBytes(bytes.data(), size);

		// Under another name until it is whole
		std::error_code error;
		const fs::path file = fs::u8path(m_File), temporary = fs::u8path(m_File + ".tmp");
		fs::create_directories(file.parent_path(), error);
		bool written = false;
		{
			std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
			out.write(reinterpret_cast<const char*>(&header), sizeof(header));
			out.write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size());
			out.close();
			written = !out.fail();
		}
		if (written)
		{
			fs::rename(temporary, file, error);
		}
		if (!written || error)
		{
			fs::remove(temporary, error);
			Log::GetLogger()->warn("RHI Vulkan: the compiled pipelines couldn't be kept in '{0}'", m_File);
			return;
		}
		m_StoredSize = size;
	}
}
