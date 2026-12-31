/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "VulkanDevice.h"
#include "Platform/Vulkan/VulkanFrameSync.h"

#include "VulkanContext.h"
#include "Core/Assertions.h"

#include "Core/Log.h"
#include "RHI/GpuFeatures.h"
#include "RHI/Vulkan/VulkanSupport.h"
#include "RHI/Vulkan/VulkanTarget.h"

#include <algorithm>
#include <cstring>

// VK_KHR_portability_subset (MoltenVK) is a provisional extension: its types are only in vulkan_beta.h
#include <vulkan/vulkan_beta.h>


////////////////////////////////////////////////////////////////////////////////////
// Vulkan Physical Device
////////////////////////////////////////////////////////////////////////////////////

// What ray tracing needs of the GPU, in the structures the features are asked for and enabled with. The descriptor
// indexing features are for the array of all textures a ray hit reads its material's maps from.
struct RayTracingFeatures
{
	VkPhysicalDeviceVulkan12Features Vulkan12 = {};
	VkPhysicalDeviceAccelerationStructureFeaturesKHR AccelerationStructure = {};
	VkPhysicalDeviceRayQueryFeaturesKHR RayQuery = {};

	// The start of the chain (the address of this object must not change afterwards)
	void* Chain()
	{
		Vulkan12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
		Vulkan12.pNext = &AccelerationStructure;
		AccelerationStructure.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
		AccelerationStructure.pNext = &RayQuery;
		RayQuery.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
		RayQuery.pNext = nullptr;
		return &Vulkan12;
	}

	bool HasAll() const
	{
		return Vulkan12.bufferDeviceAddress && Vulkan12.scalarBlockLayout && Vulkan12.runtimeDescriptorArray &&
			Vulkan12.descriptorBindingPartiallyBound && Vulkan12.shaderSampledImageArrayNonUniformIndexing &&
			Vulkan12.descriptorBindingSampledImageUpdateAfterBind && Vulkan12.descriptorBindingUpdateUnusedWhilePending &&
			AccelerationStructure.accelerationStructure && RayQuery.rayQuery;
	}

	// Only what is needed, whatever else the GPU has
	void EnableNeeded()
	{
		Chain();
		Vulkan12.bufferDeviceAddress = VK_TRUE;
		Vulkan12.scalarBlockLayout = VK_TRUE;
		Vulkan12.descriptorIndexing = VK_TRUE;
		Vulkan12.runtimeDescriptorArray = VK_TRUE;
		Vulkan12.descriptorBindingPartiallyBound = VK_TRUE;
		Vulkan12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
		Vulkan12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
		Vulkan12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
		AccelerationStructure.accelerationStructure = VK_TRUE;
		RayQuery.rayQuery = VK_TRUE;
	}
};

// On Vulkan 1.1: the two features the renderer uses of 1.2 without ray tracing, each from its extension
struct TimelineAndQueryReset
{
	VkPhysicalDeviceTimelineSemaphoreFeatures Timeline = {};
	VkPhysicalDeviceHostQueryResetFeatures QueryReset = {};

	// The start of the chain (null: neither; the address of this object must not change afterwards)
	void* Chain(bool timeline, bool queryReset)
	{
		Timeline.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;
		Timeline.pNext = queryReset ? &QueryReset : nullptr;
		QueryReset.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES;
		QueryReset.pNext = nullptr;
		return timeline ? (void*)&Timeline : queryReset ? (void*)&QueryReset : nullptr;
	}
};

static const char* const s_RayTracingExtensions[] = {
	VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
	VK_KHR_RAY_QUERY_EXTENSION_NAME,
	VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME, // required by the acceleration structure extension
};

bool VulkanPhysicalDevice::HasRayTracing(VkPhysicalDevice device)
{
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(device, &properties);
	if (VulkanTarget::GetUsed(properties.apiVersion) < VK_API_VERSION_1_2)
	{
		return false;
	}
	uint32_t count = 0;
	vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
	std::vector<VkExtensionProperties> extensions(count);
	vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
	for (const char* needed : s_RayTracingExtensions)
	{
		if (std::none_of(extensions.begin(), extensions.end(), [&](const VkExtensionProperties& extension) { return strcmp(extension.extensionName, needed) == 0; }))
		{
			return false;
		}
	}
	RayTracingFeatures features;
	VkPhysicalDeviceFeatures2 features2 = {};
	features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	features2.pNext = features.Chain();
	vkGetPhysicalDeviceFeatures2(device, &features2);
	return features.HasAll();
}

VulkanPhysicalDevice::VulkanPhysicalDevice()
{
	auto vkInstance = VulkanContext::GetInstance();

	uint32_t gpuCount = 0;
	// Get number of available physical devices
	vkEnumeratePhysicalDevices(vkInstance, &gpuCount, nullptr);
	MORAVA_CORE_ASSERT(gpuCount > 0, "");
	// Enumerate devices
	std::vector<VkPhysicalDevice> physicalDevices(gpuCount);
	VK_CHECK_RESULT(vkEnumeratePhysicalDevices(vkInstance, &gpuCount, physicalDevices.data()));

	VkPhysicalDevice selectedPhysicalDevice = VulkanSupport::ChooseDevice(physicalDevices);
	MORAVA_CORE_ASSERT(selectedPhysicalDevice, "Could not find any physical devices!");
	m_PhysicalDevice = selectedPhysicalDevice;
	vkGetPhysicalDeviceProperties(m_PhysicalDevice, &m_Properties);

	// Device info
	MORAVA_CORE_TRACE("=======================================");
	MORAVA_CORE_TRACE(" Device info");
	MORAVA_CORE_TRACE("   Device count: {0}", gpuCount);
	MORAVA_CORE_TRACE("   Physical Device: {0}", m_Properties.deviceName);
	MORAVA_CORE_TRACE("=======================================");

	vkGetPhysicalDeviceFeatures(m_PhysicalDevice, &m_Features);
	vkGetPhysicalDeviceMemoryProperties(m_PhysicalDevice, &m_MemoryProperties);

	uint32_t queueFamilyCount;
	vkGetPhysicalDeviceQueueFamilyProperties(m_PhysicalDevice, &queueFamilyCount, nullptr);
	MORAVA_CORE_ASSERT(queueFamilyCount > 0, "");
	m_QueueFamilyProperties.resize(queueFamilyCount);
	vkGetPhysicalDeviceQueueFamilyProperties(m_PhysicalDevice, &queueFamilyCount, m_QueueFamilyProperties.data());

	uint32_t extCount = 0;
	vkEnumerateDeviceExtensionProperties(m_PhysicalDevice, nullptr, &extCount, nullptr);
	if (extCount > 0)
	{
		std::vector<VkExtensionProperties> extensions(extCount);
		if (vkEnumerateDeviceExtensionProperties(m_PhysicalDevice, nullptr, &extCount, &extensions.front()) == VK_SUCCESS)
		{
			MORAVA_CORE_TRACE("Selected physical device has {0} extensions", extensions.size());
			for (const auto& ext : extensions)
			{
				m_SupportedExtensions.emplace(ext.extensionName);
				MORAVA_CORE_TRACE("  {0}", ext.extensionName);
			}
		}
	}

	{
		const bool isSupported = HasRayTracing(m_PhysicalDevice), isSwitchedOff = RHI::IsSwitchedOff(RHI::Feature::RayQuery);
		m_RayTracingSupported = isSupported && !isSwitchedOff;
		MORAVA_CORE_INFO("Vulkan ray tracing (acceleration structures, ray queries): {0}", m_RayTracingSupported ? "enabled" :
			(isSupported ? "switched off (--without ray-tracing, or the renderer's Basic level)" : "not supported"));
	}

	// The RHI's (see IsTimelineSemaphoreSupported)
	if (VulkanTarget::GetUsed(m_Properties.apiVersion) < VK_API_VERSION_1_2)
	{
		// Vulkan 1.1: the same as extensions, where the GPU has them
		TimelineAndQueryReset features;
		VkPhysicalDeviceFeatures2 features2 = {};
		features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
		features2.pNext = features.Chain(HasTimelineExtension(), HasQueryResetExtension());
		vkGetPhysicalDeviceFeatures2(m_PhysicalDevice, &features2);
		m_TimelineSemaphoreSupported = features.Timeline.timelineSemaphore == VK_TRUE;
		m_HostQueryResetSupported = features.QueryReset.hostQueryReset == VK_TRUE;
	}
	else
	{
		VkPhysicalDeviceVulkan12Features vulkan12 = {};
		vulkan12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
		VkPhysicalDeviceFeatures2 features2 = {};
		features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
		features2.pNext = &vulkan12;
		vkGetPhysicalDeviceFeatures2(m_PhysicalDevice, &features2);
		m_TimelineSemaphoreSupported = vulkan12.timelineSemaphore == VK_TRUE;
		m_HostQueryResetSupported = vulkan12.hostQueryReset == VK_TRUE;
	}
	MORAVA_CORE_INFO("{0}; timeline semaphores: {1}, host query reset: {2}", VulkanTarget::GetName(VulkanTarget::GetUsed(m_Properties.apiVersion)), m_TimelineSemaphoreSupported ? "yes" : "no",
		m_HostQueryResetSupported ? "yes" : "no");

	// Queue families
	// Desired queues need to be requested upon logical device creation
	// Due to differing queue family configurations of Vulkan implementations this can be a bit tricky, especially if the application
	// requests different queue types

	// Get queue family indices for the requested queue family types
	// Note that the indices may overlap depending on the implementation

	static const float defaultQueuePriority(0.0f);

	int requestedQueueTypes = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT;
	m_QueueFamilyIndices = GetQueueFamilyIndices(requestedQueueTypes);
	
	// Graphics queue
	if (requestedQueueTypes & VK_QUEUE_GRAPHICS_BIT)
	{
		VkDeviceQueueCreateInfo queueInfo{};
		queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queueInfo.queueFamilyIndex = m_QueueFamilyIndices.Graphics;
		queueInfo.queueCount = 1;
		queueInfo.pQueuePriorities = &defaultQueuePriority;
		m_QueueCreateInfos.push_back(queueInfo);
	}

	// Dedicated compute queue
	if (requestedQueueTypes & VK_QUEUE_COMPUTE_BIT)
	{
		if (m_QueueFamilyIndices.Compute != m_QueueFamilyIndices.Graphics)
		{
			// If compute family index differs, we need an additional queue create info for the compute queue
			VkDeviceQueueCreateInfo queueInfo{};
			queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
			queueInfo.queueFamilyIndex = m_QueueFamilyIndices.Compute;
			queueInfo.queueCount = 1;
			queueInfo.pQueuePriorities = &defaultQueuePriority;
			m_QueueCreateInfos.push_back(queueInfo);
		}
	}

	// Dedicated transfer queue
	if (requestedQueueTypes & VK_QUEUE_TRANSFER_BIT)
	{
		if ((m_QueueFamilyIndices.Transfer != m_QueueFamilyIndices.Graphics) && (m_QueueFamilyIndices.Transfer != m_QueueFamilyIndices.Compute))
		{
			// If compute family index differs, we need an additional queue create info for the compute queue
			VkDeviceQueueCreateInfo queueInfo{};
			queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
			queueInfo.queueFamilyIndex = m_QueueFamilyIndices.Transfer;
			queueInfo.queueCount = 1;
			queueInfo.pQueuePriorities = &defaultQueuePriority;
			m_QueueCreateInfos.push_back(queueInfo);
		}
	}

	m_DepthFormat = FindDepthFormat();
	MORAVA_CORE_ASSERT(m_DepthFormat);
}

VulkanPhysicalDevice::~VulkanPhysicalDevice()
{
}

VkFormat VulkanPhysicalDevice::FindDepthFormat() const
{
	// Since all depth formats may be optional, we need to find a suitable depth format to use
	// Start with the highest precision packed format
	std::vector<VkFormat> depthFormats = {
		VK_FORMAT_D32_SFLOAT_S8_UINT,
		VK_FORMAT_D32_SFLOAT,
		VK_FORMAT_D24_UNORM_S8_UINT,
		VK_FORMAT_D16_UNORM_S8_UINT,
		VK_FORMAT_D16_UNORM
	};

	// TODO: Move to VulkanPhysicalDevice
	for (auto& format : depthFormats)
	{
		VkFormatProperties formatProps;
		vkGetPhysicalDeviceFormatProperties(m_PhysicalDevice, format, &formatProps);
		// Format must support depth stencil attachment for optimal tiling
		if (formatProps.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
			return format;
	}
	return VK_FORMAT_UNDEFINED;
}

bool VulkanPhysicalDevice::IsExtensionSupported(const std::string& extensionName) const
{
	return m_SupportedExtensions.find(extensionName) != m_SupportedExtensions.end();
}

VulkanPhysicalDevice::QueueFamilyIndices VulkanPhysicalDevice::GetQueueFamilyIndices(int flags)
{
	QueueFamilyIndices indices;

	// Dedicated queue for compute
	// Try to find a queue family index that supports compute but not graphics
	if (flags & VK_QUEUE_COMPUTE_BIT)
	{
		for (uint32_t i = 0; i < m_QueueFamilyProperties.size(); i++)
		{
			auto& queueFamilyProperties = m_QueueFamilyProperties[i];
			if ((queueFamilyProperties.queueFlags & VK_QUEUE_COMPUTE_BIT) && ((queueFamilyProperties.queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0))
			{
				indices.Compute = i;
				break;
			}
		}
	}

	// Dedicated queue for transfer
	// Try to find a queue family index that supports transfer but not graphics and compute
	if (flags & VK_QUEUE_TRANSFER_BIT)
	{
		for (uint32_t i = 0; i < m_QueueFamilyProperties.size(); i++)
		{
			auto& queueFamilyProperties = m_QueueFamilyProperties[i];
			if ((queueFamilyProperties.queueFlags & VK_QUEUE_TRANSFER_BIT) && ((queueFamilyProperties.queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) && ((queueFamilyProperties.queueFlags & VK_QUEUE_COMPUTE_BIT) == 0))
			{
				indices.Transfer = i;
				break;
			}
		}
	}

	// For other queue types or if no separate compute queue is present, return the first one to support the requested flags
	for (uint32_t i = 0; i < m_QueueFamilyProperties.size(); i++)
	{
		if ((flags & VK_QUEUE_TRANSFER_BIT) && indices.Transfer == -1)
		{
			if (m_QueueFamilyProperties[i].queueFlags & VK_QUEUE_TRANSFER_BIT)
				indices.Transfer = i;
		}

		if ((flags & VK_QUEUE_COMPUTE_BIT) && indices.Compute == -1)
		{
			if (m_QueueFamilyProperties[i].queueFlags & VK_QUEUE_COMPUTE_BIT)
				indices.Compute = i;
		}

		// The first graphics family, as for the others (it took the last one: MoltenVK has four identical families, and
		// graphics became family 3 while compute and the command pools were on family 0)
		if ((flags & VK_QUEUE_GRAPHICS_BIT) && indices.Graphics == -1)
		{
			if (m_QueueFamilyProperties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
				indices.Graphics = i;
		}
	}

	return indices;
}

uint32_t VulkanPhysicalDevice::GetMemoryTypeIndex(uint32_t typeBits, VkMemoryPropertyFlags properties) const
{
	// Iterate over all memory types available for the device used in this example
	for (uint32_t i = 0; i < m_MemoryProperties.memoryTypeCount; i++)
	{
		if ((typeBits & 1) == 1)
		{
			if ((m_MemoryProperties.memoryTypes[i].propertyFlags & properties) == properties)
				return i;
		}
		typeBits >>= 1;
	}

	MORAVA_CORE_ASSERT(false, "Could not find a suitable memory type!");
	return UINT32_MAX;
}

bool VulkanPhysicalDevice::HasTimelineExtension() const
{
	return VulkanTarget::UsesExtensions() && IsExtensionSupported(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);
}

bool VulkanPhysicalDevice::HasQueryResetExtension() const
{
	return VulkanTarget::UsesExtensions() && IsExtensionSupported(VK_EXT_HOST_QUERY_RESET_EXTENSION_NAME);
}

Ref<VulkanPhysicalDevice> VulkanPhysicalDevice::Select()
{
	return Ref<VulkanPhysicalDevice>::Create();
}

////////////////////////////////////////////////////////////////////////////////////
// Vulkan Device
////////////////////////////////////////////////////////////////////////////////////

VulkanDevice::VulkanDevice(const Ref<VulkanPhysicalDevice>& physicalDevice, VkPhysicalDeviceFeatures enabledFeatures)
	: m_PhysicalDevice(physicalDevice), m_EnabledFeatures(enabledFeatures)
{
	// Do we need to enable any other extensions (eg. NV_RAYTRACING?)
	std::vector<const char*> deviceExtensions;
	// If the device will be used for presenting to a display via a swapchain we need to request the swapchain extension
	MORAVA_CORE_ASSERT(m_PhysicalDevice->IsExtensionSupported(VK_KHR_SWAPCHAIN_EXTENSION_NAME));
	deviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

	// A portability driver (MoltenVK) lists VK_KHR_portability_subset, which must then be enabled (the spec requires it).
	// Its features count only when enabled at device creation, so all those the device supports are (image view
	// swizzle, comparison samplers in descriptor writes...). Declared here: the chain is read by vkCreateDevice below
	VkPhysicalDevicePortabilitySubsetFeaturesKHR portabilityFeatures = {};
	// VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR: vulkan_core.h declares it only with
	// VK_ENABLE_BETA_EXTENSIONS, and the precompiled header has included it without
	portabilityFeatures.sType = static_cast<VkStructureType>(1000163000);
	const bool portabilitySubset = m_PhysicalDevice->IsExtensionSupported(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME);
	if (portabilitySubset)
	{
		deviceExtensions.push_back(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME);

		VkPhysicalDeviceFeatures2 supportedFeatures2 = {};
		supportedFeatures2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
		supportedFeatures2.pNext = &portabilityFeatures;
		vkGetPhysicalDeviceFeatures2(m_PhysicalDevice->GetVulkanPhysicalDevice(), &supportedFeatures2);
		portabilityFeatures.pNext = nullptr;
		MORAVA_CORE_INFO("Vulkan device: portability subset (MoltenVK) enabled; imageViewFormatSwizzle {0}, mutableComparisonSamplers {1}",
			portabilityFeatures.imageViewFormatSwizzle ? "yes" : "no", portabilityFeatures.mutableComparisonSamplers ? "yes" : "no");
	}

	VkDeviceCreateInfo deviceCreateInfo = {};
	deviceCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceCreateInfo.queueCreateInfoCount = static_cast<uint32_t>(physicalDevice->m_QueueCreateInfos.size());;
	deviceCreateInfo.pQueueCreateInfos = physicalDevice->m_QueueCreateInfos.data();
	deviceCreateInfo.pEnabledFeatures = &enabledFeatures;

	// If a pNext(Chain) has been passed, we need to add it to the device creation info
	VkPhysicalDeviceFeatures2 physicalDeviceFeatures2{};

	// Enable the debug marker extension if it is present (likely meaning a debugging tool is present)
	if (m_PhysicalDevice->IsExtensionSupported(VK_EXT_DEBUG_MARKER_EXTENSION_NAME))
	{
		deviceExtensions.push_back(VK_EXT_DEBUG_MARKER_EXTENSION_NAME);
		m_EnableDebugMarkers = true;
	}

	if (IsStoreOpNoneEnabled())
	{
		deviceExtensions.push_back(VK_EXT_LOAD_STORE_OP_NONE_EXTENSION_NAME);
	}

	// Ray tracing, when the GPU has all of it (feature structures in pNext may accompany pEnabledFeatures)
	RayTracingFeatures rayTracingFeatures;
	VkPhysicalDeviceVulkan12Features vulkan12 = {}; // without ray tracing: the RHI's Vulkan 1.2 features alone
	vulkan12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
	TimelineAndQueryReset extensionFeatures; // Vulkan 1.1
	const uint32_t usedVersion = VulkanTarget::GetUsed(m_PhysicalDevice->GetProperties().apiVersion);
	const bool timeline = m_PhysicalDevice->IsTimelineSemaphoreSupported(), queryReset = m_PhysicalDevice->IsHostQueryResetSupported();
	if (m_PhysicalDevice->IsRayTracingSupported())
	{
		for (const char* extension : s_RayTracingExtensions)
		{
			deviceExtensions.push_back(extension);
		}
		rayTracingFeatures.EnableNeeded();
		deviceCreateInfo.pNext = rayTracingFeatures.Chain();
	}
	if (usedVersion < VK_API_VERSION_1_2)
	{
		if (timeline)
		{
			deviceExtensions.push_back(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);
		}
		if (queryReset)
		{
			deviceExtensions.push_back(VK_EXT_HOST_QUERY_RESET_EXTENSION_NAME);
		}
		extensionFeatures.Timeline.timelineSemaphore = VK_TRUE;
		extensionFeatures.QueryReset.hostQueryReset = VK_TRUE;
		deviceCreateInfo.pNext = extensionFeatures.Chain(timeline, queryReset);
	}
	else
	{
		VkPhysicalDeviceVulkan12Features& enabled12 = m_PhysicalDevice->IsRayTracingSupported() ? rayTracingFeatures.Vulkan12 : vulkan12;
		enabled12.timelineSemaphore = timeline ? VK_TRUE : VK_FALSE;
		enabled12.hostQueryReset = queryReset ? VK_TRUE : VK_FALSE;
		if (!m_PhysicalDevice->IsRayTracingSupported() && (timeline || queryReset))
		{
			deviceCreateInfo.pNext = &vulkan12;
		}
	}

	// The supported portability features, in front of whatever the chain already holds
	if (portabilitySubset)
	{
		portabilityFeatures.pNext = const_cast<void*>(deviceCreateInfo.pNext);
		deviceCreateInfo.pNext = &portabilityFeatures;
	}

	if (deviceExtensions.size() > 0)
	{
		deviceCreateInfo.enabledExtensionCount = (uint32_t)deviceExtensions.size();
		deviceCreateInfo.ppEnabledExtensionNames = deviceExtensions.data();
	}

	VkResult result = vkCreateDevice(m_PhysicalDevice->GetVulkanPhysicalDevice(), &deviceCreateInfo, nullptr, &m_LogicalDevice);
	MORAVA_CORE_ASSERT(result == VK_SUCCESS);
	VulkanTarget::LoadFunctions(m_LogicalDevice, usedVersion);

	VkCommandPoolCreateInfo cmdPoolInfo = {};
	cmdPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	cmdPoolInfo.queueFamilyIndex = m_PhysicalDevice->m_QueueFamilyIndices.Graphics;
	cmdPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	VK_CHECK_RESULT(vkCreateCommandPool(m_LogicalDevice, &cmdPoolInfo, nullptr, &m_CommandPool));

	cmdPoolInfo.queueFamilyIndex = m_PhysicalDevice->m_QueueFamilyIndices.Compute;
	VK_CHECK_RESULT(vkCreateCommandPool(m_LogicalDevice, &cmdPoolInfo, nullptr, &m_ComputeCommandPool));

	// Get a graphics queue from the device
	vkGetDeviceQueue(m_LogicalDevice, m_PhysicalDevice->m_QueueFamilyIndices.Graphics, 0, &m_Queue);
	vkGetDeviceQueue(m_LogicalDevice, m_PhysicalDevice->m_QueueFamilyIndices.Compute, 0, &m_ComputeQueue);
}

VulkanDevice::~VulkanDevice()
{
}

void VulkanDevice::Destroy()
{
	vkDestroyCommandPool(m_LogicalDevice, m_CommandPool, nullptr);
	vkDestroyCommandPool(m_LogicalDevice, m_ComputeCommandPool, nullptr);

	vkDeviceWaitIdle(m_LogicalDevice);
	vkDestroyDevice(m_LogicalDevice, nullptr);
}

VkCommandBuffer VulkanDevice::GetCommandBuffer(bool begin, bool compute)
{
	VkCommandBuffer cmdBuffer;

	VkCommandBufferAllocateInfo cmdBufAllocateInfo = {};
	cmdBufAllocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	cmdBufAllocateInfo.commandPool = compute ? m_ComputeCommandPool : m_CommandPool;
	cmdBufAllocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	cmdBufAllocateInfo.commandBufferCount = 1;

	VK_CHECK_RESULT(vkAllocateCommandBuffers(m_LogicalDevice, &cmdBufAllocateInfo, &cmdBuffer));

	// If requested, also start the new command buffer
	if (begin)
	{
		VkCommandBufferBeginInfo cmdBufferBeginInfo{};
		cmdBufferBeginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		VK_CHECK_RESULT(vkBeginCommandBuffer(cmdBuffer, &cmdBufferBeginInfo));
	}

	return cmdBuffer;
}

void VulkanDevice::FlushCommandBuffer(VkCommandBuffer commandBuffer)
{
	FlushCommandBuffer(commandBuffer, m_Queue);
}

void VulkanDevice::FlushCommandBuffer(VkCommandBuffer commandBuffer, VkQueue queue)
{
	const uint64_t DEFAULT_FENCE_TIMEOUT = 100000000000;

	MORAVA_CORE_ASSERT(commandBuffer != VK_NULL_HANDLE);

	VK_CHECK_RESULT(vkEndCommandBuffer(commandBuffer));

	VkSubmitInfo submitInfo = {};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &commandBuffer;

	// Create fence to ensure that the command buffer has finished executing
	VkFenceCreateInfo fenceCreateInfo = {};
	fenceCreateInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	fenceCreateInfo.flags = 0;
	VkFence fence;
	VK_CHECK_RESULT(vkCreateFence(m_LogicalDevice, &fenceCreateInfo, nullptr, &fence));

	// Frames in flight: the writes kept for Present first (this work may read them; the GPU is waited for)
	VulkanFrameSync::FlushWrites();
	// Submit to the queue
	VK_CHECK_RESULT(vkQueueSubmit(queue, 1, &submitInfo, fence));
	// Wait for the fence to signal that command buffer has finished executing
	VK_CHECK_RESULT(vkWaitForFences(m_LogicalDevice, 1, &fence, VK_TRUE, DEFAULT_FENCE_TIMEOUT));

	vkDestroyFence(m_LogicalDevice, fence, nullptr);
	vkFreeCommandBuffers(m_LogicalDevice, m_CommandPool, 1, &commandBuffer);
}

VkCommandBuffer VulkanDevice::CreateSecondaryCommandBuffer()
{
	VkCommandBuffer cmdBuffer;

	VkCommandBufferAllocateInfo cmdBufAllocateInfo = {};
	cmdBufAllocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	cmdBufAllocateInfo.commandPool = m_CommandPool;
	cmdBufAllocateInfo.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
	cmdBufAllocateInfo.commandBufferCount = 1;

	VK_CHECK_RESULT(vkAllocateCommandBuffers(m_LogicalDevice, &cmdBufAllocateInfo, &cmdBuffer));
	return cmdBuffer;
}

/**
 * Buffer Helper Functions (VulkanGameEngine by Brendan Galea) 
 */
void VulkanDevice::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, VkBuffer& buffer, VkDeviceMemory& bufferMemory)
{
	VkBufferCreateInfo bufferInfo{};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = size;
	bufferInfo.usage = usage;
	bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	if (vkCreateBuffer(m_LogicalDevice, &bufferInfo, nullptr, &buffer) != VK_SUCCESS) {
		throw std::runtime_error("failed to create vertex buffer!");
	}

	VkMemoryRequirements memRequirements;
	vkGetBufferMemoryRequirements(m_LogicalDevice, buffer, &memRequirements);

	VkMemoryAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocInfo.allocationSize = memRequirements.size;
	allocInfo.memoryTypeIndex = FindMemoryType(memRequirements.memoryTypeBits, properties);

	if (vkAllocateMemory(m_LogicalDevice, &allocInfo, nullptr, &bufferMemory) != VK_SUCCESS) {
		throw std::runtime_error("failed to allocate vertex buffer memory!");
	}

	vkBindBufferMemory(m_LogicalDevice, buffer, bufferMemory, 0);
}

/**
 * Buffer Helper Functions (VulkanGameEngine by Brendan Galea)
 */
VkCommandBuffer VulkanDevice::BeginSingleTimeCommands()
{
	VkCommandBufferAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocInfo.commandPool = m_CommandPool;
	allocInfo.commandBufferCount = 1;

	VkCommandBuffer commandBuffer;
	vkAllocateCommandBuffers(m_LogicalDevice, &allocInfo, &commandBuffer);

	VkCommandBufferBeginInfo beginInfo{};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

	vkBeginCommandBuffer(commandBuffer, &beginInfo);
	return commandBuffer;
}

/**
 * Buffer Helper Functions (VulkanGameEngine by Brendan Galea)
 */
void VulkanDevice::EndSingleTimeCommands(VkCommandBuffer commandBuffer)
{
	vkEndCommandBuffer(commandBuffer);

	VkSubmitInfo submitInfo{};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &commandBuffer;

	VulkanFrameSync::FlushWrites(); // frames in flight: the writes kept for Present first
	vkQueueSubmit(m_Queue, 1, &submitInfo, VK_NULL_HANDLE);
	vkQueueWaitIdle(m_Queue);

	vkFreeCommandBuffers(m_LogicalDevice, m_CommandPool, 1, &commandBuffer);
}

/**
 * Buffer Helper Functions (VulkanGameEngine by Brendan Galea)
 */
void VulkanDevice::CopyBuffer(VkBuffer srcBuffer, VkBuffer dstBuffer, VkDeviceSize size)
{
	VkCommandBuffer commandBuffer = BeginSingleTimeCommands();

	VkBufferCopy copyRegion{};
	copyRegion.srcOffset = 0;  // Optional
	copyRegion.dstOffset = 0;  // Optional
	copyRegion.size = size;
	vkCmdCopyBuffer(commandBuffer, srcBuffer, dstBuffer, 1, &copyRegion);

	EndSingleTimeCommands(commandBuffer);
}

/**
 * Buffer Helper Functions (VulkanGameEngine by Brendan Galea)
 */
uint32_t VulkanDevice::FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties)
{
	VkPhysicalDeviceMemoryProperties memProperties;
	vkGetPhysicalDeviceMemoryProperties(m_PhysicalDevice->GetVulkanPhysicalDevice(), &memProperties);
	for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++)
	{
		if ((typeFilter & (1 << i)) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties)
		{
			return i;
		}
	}

	throw std::runtime_error("failed to find suitable memory type!");
}
