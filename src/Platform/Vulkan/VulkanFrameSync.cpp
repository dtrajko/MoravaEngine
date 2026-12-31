#include "VulkanFrameSync.h"

#include "RHI/Vulkan/VulkanTarget.h"

// This file calls the Vulkan functions themselves, not the shim's waiting forms
#include "VulkanSyncShimUndef.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>


namespace VulkanFrameSync
{
	namespace
	{
		std::atomic<uint32_t> s_FramesInFlight{ MaxFramesInFlight };
		VkDevice s_Device = VK_NULL_HANDLE;

		// The frame on the GPU that hasn't been waited for: done when the timeline semaphore reaches the value (none: null)
		std::mutex s_FenceMutex;
		VkSemaphore s_Timeline = VK_NULL_HANDLE;
		uint64_t s_InFlight = 0;
		std::atomic<bool> s_HasInFlight{ false };

		// The kept writes, in the order they were made
		std::mutex s_WritesMutex;
		struct UniformCopy
		{
			std::vector<uint8_t> Bytes;
			bool Pending = false;
		};
		std::unordered_map<void*, UniformCopy> s_Uniforms; // by the mapped memory they go to
		struct Write
		{
			VkDeviceMemory Memory = VK_NULL_HANDLE;
			VkDeviceSize Offset = 0;
			void* Destination = nullptr; // WriteMapped: where; WriteMemory: nullptr (mapped when written)
			std::vector<uint8_t> Bytes;
		};
		std::vector<Write> s_Writes;

		std::atomic<uint64_t> s_DescriptorUpdates{ 0 };

		std::mutex s_StatsMutex;
		Stats s_Stats;

		// Waits for the frame in flight (the timeline semaphore); true when it had to (the GPU was still busy), and how long
		bool Wait(double& blockedMs)
		{
			blockedMs = 0.0;
			if (!s_HasInFlight.load())
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(s_FenceMutex);
			if (s_Timeline == VK_NULL_HANDLE)
			{
				return false;
			}
			bool blocked = false;
			uint64_t reached = 0;
			VulkanTarget::Get().GetSemaphoreCounterValue(s_Device, s_Timeline, &reached);
			if (reached < s_InFlight)
			{
				const auto start = std::chrono::steady_clock::now();
				VkSemaphoreWaitInfo waitInfo = {};
				waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
				waitInfo.semaphoreCount = 1;
				waitInfo.pSemaphores = &s_Timeline;
				waitInfo.pValues = &s_InFlight;
				VulkanTarget::Get().WaitSemaphores(s_Device, &waitInfo, UINT64_MAX);
				blockedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
				blocked = true;
			}
			s_Timeline = VK_NULL_HANDLE;
			s_HasInFlight.store(false);
			return blocked;
		}

		void WriteNow(VkDeviceMemory memory, VkDeviceSize offset, const void* data, size_t size)
		{
			void* mapped = nullptr;
			if (size > 0 && vkMapMemory(s_Device, memory, offset, (VkDeviceSize)size, 0, &mapped) == VK_SUCCESS)
			{
				std::memcpy(mapped, data, size);
				vkUnmapMemory(s_Device, memory);
			}
		}
	}

	void SetFramesInFlight(uint32_t count)
	{
		s_FramesInFlight.store(std::clamp(count, 1u, MaxFramesInFlight));
	}

	uint32_t GetFramesInFlight()
	{
		return s_FramesInFlight.load();
	}

	bool IsDeferring()
	{
		return s_FramesInFlight.load() > 1 && s_Device != VK_NULL_HANDLE;
	}

	void SetDevice(VkDevice device)
	{
		s_Device = device;
	}

	void SetInFlight(VkSemaphore timeline, uint64_t value)
	{
		std::lock_guard<std::mutex> lock(s_FenceMutex);
		s_Timeline = timeline;
		s_InFlight = value;
		s_HasInFlight.store(timeline != VK_NULL_HANDLE);
	}

	void WaitForGpu()
	{
		double blockedMs = 0.0;
		if (Wait(blockedMs))
		{
			std::lock_guard<std::mutex> lock(s_StatsMutex);
			s_Stats.BlockingWaits++;
			s_Stats.BlockedMs += blockedMs;
		}
	}

	double WaitForLastFrame()
	{
		double blockedMs = 0.0;
		Wait(blockedMs);
		return blockedMs;
	}

	void* BeginUniformWrite(void* destination, VkDeviceSize size)
	{
		std::lock_guard<std::mutex> lock(s_WritesMutex);
		UniformCopy& copy = s_Uniforms[destination];
		if (copy.Bytes.size() != (size_t)size)
		{
			copy.Bytes.resize((size_t)size, 0);
		}
		return copy.Bytes.data();
	}

	void EndUniformWrite(void* destination)
	{
		std::lock_guard<std::mutex> lock(s_WritesMutex);
		auto it = s_Uniforms.find(destination);
		if (it != s_Uniforms.end())
		{
			it->second.Pending = true;
		}
	}

	void WriteMemory(VkDeviceMemory memory, VkDeviceSize offset, const void* data, size_t size)
	{
		if (size == 0)
		{
			return;
		}
		if (!IsDeferring())
		{
			WriteNow(memory, offset, data, size);
			return;
		}
		Write write;
		write.Memory = memory;
		write.Offset = offset;
		write.Bytes.assign((const uint8_t*)data, (const uint8_t*)data + size);
		std::lock_guard<std::mutex> lock(s_WritesMutex);
		s_Writes.push_back(std::move(write));
	}

	void WriteMapped(VkDeviceMemory memory, void* destination, const void* data, size_t size)
	{
		if (size == 0)
		{
			return;
		}
		if (!IsDeferring())
		{
			std::memcpy(destination, data, size);
			return;
		}
		Write write;
		write.Memory = memory;
		write.Destination = destination;
		write.Bytes.assign((const uint8_t*)data, (const uint8_t*)data + size);
		std::lock_guard<std::mutex> lock(s_WritesMutex);
		s_Writes.push_back(std::move(write));
	}

	void ForgetMemory(VkDeviceMemory memory)
	{
		std::lock_guard<std::mutex> lock(s_WritesMutex);
		s_Writes.erase(std::remove_if(s_Writes.begin(), s_Writes.end(), [memory](const Write& write) { return write.Memory == memory; }), s_Writes.end());
	}

	void ForgetMapped(const void* mapped, size_t size)
	{
		const uint8_t* begin = (const uint8_t*)mapped;
		const auto inside = [begin, size](const void* p) { return p && (const uint8_t*)p >= begin && (const uint8_t*)p < begin + size; };
		std::lock_guard<std::mutex> lock(s_WritesMutex);
		s_Writes.erase(std::remove_if(s_Writes.begin(), s_Writes.end(), [&](const Write& write) { return inside(write.Destination); }), s_Writes.end());
		for (auto it = s_Uniforms.begin(); it != s_Uniforms.end();)
		{
			it = inside(it->first) ? s_Uniforms.erase(it) : std::next(it);
		}
	}

	void FlushWrites()
	{
		WaitForGpu();
		std::lock_guard<std::mutex> lock(s_WritesMutex);
		uint64_t bytes = 0;
		for (auto& [destination, copy] : s_Uniforms)
		{
			if (copy.Pending)
			{
				std::memcpy(destination, copy.Bytes.data(), copy.Bytes.size());
				copy.Pending = false;
				bytes += copy.Bytes.size();
			}
		}
		for (const Write& write : s_Writes)
		{
			if (write.Destination)
			{
				std::memcpy(write.Destination, write.Bytes.data(), write.Bytes.size());
			}
			else
			{
				WriteNow(write.Memory, write.Offset, write.Bytes.data(), write.Bytes.size());
			}
			bytes += write.Bytes.size();
		}
		s_Writes.clear();
		std::lock_guard<std::mutex> statsLock(s_StatsMutex);
		s_Stats.DeferredBytes += bytes;
	}

	void CountDescriptorUpdate()
	{
		s_DescriptorUpdates.fetch_add(1);
	}

	uint64_t GetDescriptorUpdateCount()
	{
		return s_DescriptorUpdates.load();
	}

	Stats GetStats()
	{
		std::lock_guard<std::mutex> lock(s_StatsMutex);
		return s_Stats;
	}

	void CountFrame()
	{
		std::lock_guard<std::mutex> lock(s_StatsMutex);
		s_Stats.Frames++;
	}
}
