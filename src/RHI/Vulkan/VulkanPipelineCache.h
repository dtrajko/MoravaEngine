#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include <chrono>
#include <mutex>
#include <string>


namespace RHI::Vulkan
{
	/**
	 * The compiled pipelines, kept in a file between runs (DeviceDesc::PipelineCacheFolder): for drivers that keep none themselves, as
	 * phones' (a PC's do: the folder is empty there). Without it the same seconds of compiling come at every start.
	 */
	class VulkanPipelineCache
	{
	public:
		void Create(VkDevice device, const VkPhysicalDeviceProperties& properties, const std::string& folder);
		void Destroy(); // written first, if there is something new

		VkPipelineCache Get() const { return m_Cache; } // (none without a folder)

		// Around each pipeline's creation, from any thread
		using Time = std::chrono::steady_clock::time_point;
		void NoteMade(Time start);
		// Each frame: written when no pipeline was made for a while. A phone may end an application without a word
		void Update();

	private:
		void Write();

		VkDevice m_Device = VK_NULL_HANDLE;
		VkPipelineCache m_Cache = VK_NULL_HANDLE;
		std::string m_File;
		size_t m_StoredSize = 0; // what the file holds
		std::mutex m_Mutex;
		uint32_t m_New = 0; // pipelines since the last writing, and how long they took
		double m_NewMs = 0.0;
		Time m_LastMade;
	};
}
