/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Core/Ref.h"

#include "VulkanChecks.h"

#include <unordered_set>


namespace H2M {
	
	class VulkanPhysicalDevice : public RefCounted
	{
	public:
		struct QueueFamilyIndices
		{
			int32_t Graphics = -1;
			int32_t Compute = -1;
			int32_t Transfer = -1;
		};
	public:
		VulkanPhysicalDevice();
		~VulkanPhysicalDevice();

		bool IsExtensionSupported(const std::string& extensionName) const;
		// The GPU can trace rays from any shader (ray queries) and has what the ray-traced effects need besides: acceleration
		// structures, buffer addresses, an array of all textures (descriptor indexing). The logical device then enables all
		// of it (VulkanDevice). False: the effects keep to their rasterized versions.
		bool IsRayTracingSupported() const { return m_RayTracingSupported; }
		// Before the device is selected (the --no-ray-tracing command line option): as on a GPU without ray tracing
		static void DisableRayTracing() { s_RayTracingDisabled = true; }
		// Vulkan 1.2's features the RHI's Vulkan backend uses (every Vulkan 1.2 GPU has them): the timeline semaphore its
		// submissions signal, and timer queries reset by the CPU
		bool IsTimelineSemaphoreSupported() const { return m_TimelineSemaphoreSupported; }
		bool IsHostQueryResetSupported() const { return m_HostQueryResetSupported; }
		uint32_t GetMemoryTypeIndex(uint32_t typeBits, VkMemoryPropertyFlags properties) const;

		VkPhysicalDevice GetVulkanPhysicalDevice() const { return m_PhysicalDevice; }
		const QueueFamilyIndices& GetQueueFamilyIndices() const { return m_QueueFamilyIndices; }

		const VkPhysicalDeviceProperties& GetProperties() const { return m_Properties; }
		const VkPhysicalDeviceLimits& GetLimits() const { return m_Properties.limits; }
		const VkPhysicalDeviceMemoryProperties& GetMemoryProperties() const { return m_MemoryProperties; }

		VkFormat GetDepthFormat() const { return m_DepthFormat; }
		const VkPhysicalDeviceFeatures& GetFeatures() const { return m_Features; } // supported by the GPU

		static Ref<VulkanPhysicalDevice> Select();

	private:
		VkFormat FindDepthFormat() const;
		QueueFamilyIndices GetQueueFamilyIndices(int queueFlags);

	private:
		QueueFamilyIndices m_QueueFamilyIndices;

		VkPhysicalDevice m_PhysicalDevice = nullptr;
		VkPhysicalDeviceProperties m_Properties;
		VkPhysicalDeviceFeatures m_Features;
		VkPhysicalDeviceMemoryProperties m_MemoryProperties;

		VkFormat m_DepthFormat = VK_FORMAT_UNDEFINED;
		bool m_RayTracingSupported = false;
		bool m_TimelineSemaphoreSupported = false;
		bool m_HostQueryResetSupported = false;
		static inline bool s_RayTracingDisabled = false;

		std::vector<VkQueueFamilyProperties> m_QueueFamilyProperties;
		std::unordered_set<std::string> m_SupportedExtensions;
		std::vector<VkDeviceQueueCreateInfo> m_QueueCreateInfos;

		friend class VulkanDevice;
	};

	// Represents a logical device
	class VulkanDevice : public RefCounted
	{
	public:
		VulkanDevice(const Ref<VulkanPhysicalDevice>& physicalDevice, VkPhysicalDeviceFeatures enabledFeatures);
		~VulkanDevice();

		void Destroy();

		VkQueue GetGraphicsQueue() { return m_Queue; } // the Graphics Queue
		VkQueue GetComputeQueue() { return m_ComputeQueue; }

		VkCommandBuffer GetCommandBuffer(bool begin, bool compute = false);
		void FlushCommandBuffer(VkCommandBuffer commandBuffer);
		void FlushCommandBuffer(VkCommandBuffer commandBuffer, VkQueue queue);

		VkCommandBuffer CreateSecondaryCommandBuffer();

		const Ref<VulkanPhysicalDevice>& GetPhysicalDevice() const { return m_PhysicalDevice; }
		VkDevice GetVulkanDevice() const { return m_LogicalDevice; }
		// The ray tracing extensions and features are enabled (see VulkanPhysicalDevice::IsRayTracingSupported)
		bool IsRayTracingSupported() const { return m_PhysicalDevice->IsRayTracingSupported(); }
		// Enabled when the GPU has them (see VulkanPhysicalDevice::IsTimelineSemaphoreSupported)
		bool IsTimelineSemaphoreEnabled() const { return m_PhysicalDevice->IsTimelineSemaphoreSupported(); }
		bool IsHostQueryResetEnabled() const { return m_PhysicalDevice->IsHostQueryResetSupported(); }
		// Render passes whose read-only depth isn't stored (VK_EXT_load_store_op_none, enabled when the GPU has it)
		bool IsStoreOpNoneEnabled() const { return m_PhysicalDevice->IsExtensionSupported(VK_EXT_LOAD_STORE_OP_NONE_EXTENSION_NAME); }

		/**** BEGIN Buffer Helper Functions (VulkanGameEngine by Brendan Galea) ****/

		void CreateBuffer(
			VkDeviceSize size,
			VkBufferUsageFlags usage,
			VkMemoryPropertyFlags properties,
			VkBuffer& buffer,
			VkDeviceMemory& bufferMemory);

		VkCommandBuffer BeginSingleTimeCommands();
		void EndSingleTimeCommands(VkCommandBuffer commandBuffer);

		void CopyBuffer(VkBuffer srcBuffer, VkBuffer dstBuffer, VkDeviceSize size);

		uint32_t FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties);

		/**** END Buffer Helper Functions (VulkanGameEngine by Brendan Galea) ****/

	private:
		VkDevice m_LogicalDevice = nullptr;
		Ref<VulkanPhysicalDevice> m_PhysicalDevice;
		VkPhysicalDeviceFeatures m_EnabledFeatures;
		VkCommandPool m_CommandPool, m_ComputeCommandPool;

	public:
		const VkPhysicalDeviceFeatures& GetEnabledFeatures() const { return m_EnabledFeatures; }

		VkQueue m_Queue; // a.k.a. Graphics Queue (default)
		VkQueue m_ComputeQueue;

		bool m_EnableDebugMarkers = false;
	};

}
