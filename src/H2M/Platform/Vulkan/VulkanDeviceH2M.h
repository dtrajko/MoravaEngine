/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Core/RefH2M.h"

#include "VulkanH2M.h"

#include <unordered_set>


namespace H2M {
	
	class VulkanPhysicalDeviceH2M : public RefCountedH2M
	{
	public:
		struct QueueFamilyIndicesH2M
		{
			int32_t Graphics = -1;
			int32_t Compute = -1;
			int32_t Transfer = -1;
		};
	public:
		VulkanPhysicalDeviceH2M();
		~VulkanPhysicalDeviceH2M();

		bool IsExtensionSupported(const std::string& extensionName) const;
		// The GPU can trace rays from any shader (ray queries) and has what the ray-traced effects need besides: acceleration
		// structures, buffer addresses, an array of all textures (descriptor indexing). The logical device then enables all
		// of it (VulkanDeviceH2M). False: the effects keep to their rasterized versions.
		bool IsRayTracingSupported() const { return m_RayTracingSupported; }
		// Before the device is selected (the --no-ray-tracing command line option): as on a GPU without ray tracing
		static void DisableRayTracing() { s_RayTracingDisabled = true; }
		// Vulkan 1.2's features the RHI's Vulkan backend uses (every Vulkan 1.2 GPU has them): the timeline semaphore its
		// submissions signal, and timer queries reset by the CPU
		bool IsTimelineSemaphoreSupported() const { return m_TimelineSemaphoreSupported; }
		bool IsHostQueryResetSupported() const { return m_HostQueryResetSupported; }
		uint32_t GetMemoryTypeIndex(uint32_t typeBits, VkMemoryPropertyFlags properties) const;

		VkPhysicalDevice GetVulkanPhysicalDevice() const { return m_PhysicalDevice; }
		const QueueFamilyIndicesH2M& GetQueueFamilyIndices() const { return m_QueueFamilyIndices; }

		const VkPhysicalDeviceProperties& GetProperties() const { return m_Properties; }
		const VkPhysicalDeviceLimits& GetLimits() const { return m_Properties.limits; }
		const VkPhysicalDeviceMemoryProperties& GetMemoryProperties() const { return m_MemoryProperties; }

		VkFormat GetDepthFormat() const { return m_DepthFormat; }
		const VkPhysicalDeviceFeatures& GetFeatures() const { return m_Features; } // supported by the GPU

		static RefH2M<VulkanPhysicalDeviceH2M> Select();

	private:
		VkFormat FindDepthFormat() const;
		QueueFamilyIndicesH2M GetQueueFamilyIndices(int queueFlags);

	private:
		QueueFamilyIndicesH2M m_QueueFamilyIndices;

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

		friend class VulkanDeviceH2M;
	};

	// Represents a logical device
	class VulkanDeviceH2M : public RefCountedH2M
	{
	public:
		VulkanDeviceH2M(const RefH2M<VulkanPhysicalDeviceH2M>& physicalDevice, VkPhysicalDeviceFeatures enabledFeatures);
		~VulkanDeviceH2M();

		void Destroy();

		VkQueue GetGraphicsQueue() { return m_Queue; } // the Graphics Queue
		VkQueue GetComputeQueue() { return m_ComputeQueue; }

		VkCommandBuffer GetCommandBuffer(bool begin, bool compute = false);
		void FlushCommandBuffer(VkCommandBuffer commandBuffer);
		void FlushCommandBuffer(VkCommandBuffer commandBuffer, VkQueue queue);

		VkCommandBuffer CreateSecondaryCommandBuffer();

		const RefH2M<VulkanPhysicalDeviceH2M>& GetPhysicalDevice() const { return m_PhysicalDevice; }
		VkDevice GetVulkanDevice() const { return m_LogicalDevice; }
		// The ray tracing extensions and features are enabled (see VulkanPhysicalDeviceH2M::IsRayTracingSupported)
		bool IsRayTracingSupported() const { return m_PhysicalDevice->IsRayTracingSupported(); }
		// Enabled when the GPU has them (see VulkanPhysicalDeviceH2M::IsTimelineSemaphoreSupported)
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
		RefH2M<VulkanPhysicalDeviceH2M> m_PhysicalDevice;
		VkPhysicalDeviceFeatures m_EnabledFeatures;
		VkCommandPool m_CommandPool, m_ComputeCommandPool;

	public:
		const VkPhysicalDeviceFeatures& GetEnabledFeatures() const { return m_EnabledFeatures; }

		VkQueue m_Queue; // a.k.a. Graphics Queue (default)
		VkQueue m_ComputeQueue;

		bool m_EnableDebugMarkers = false;
	};

}
