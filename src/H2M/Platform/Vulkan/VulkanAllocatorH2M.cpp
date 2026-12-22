/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */
#include "VulkanAllocatorH2M.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"

#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "RHI/Vulkan/VulkanTarget.h"
#include "H2M/Utilities/StringUtils.h"

#include "Core/Log.h"

// VMA calls Vulkan through its table of functions ("GetVulkanFunctions().vkDestroyBuffer(...)"), which the frames in flight
// shim would also take for a call: off for VMA's own code (the engine's frees above wait in Free, DestroyImage, DestroyBuffer)
#include "VulkanSyncShimUndefH2M.h"
#define VMA_IMPLEMENTATION
#include "VulkanMemoryAllocator/vk_mem_alloc.h"


#if HZ_LOG_RENDERER_ALLOCATIONS
#define HZ_ALLOCATOR_LOG(...) HZ_CORE_TRACE(__VA_ARGS__)
#else
#define HZ_ALLOCATOR_LOG(...)
#endif

namespace H2M
{

	struct VulkanAllocatorData
	{
		VmaAllocator Allocator;
		uint64_t TotalAllocatedBytes = 0;
	};

	static VulkanAllocatorData* s_Data = nullptr;


	VulkanAllocatorH2M::VulkanAllocatorH2M(const Ref<VulkanDeviceH2M>& device, const std::string& tag)
		: m_Device(device), m_Tag(tag)
	{
	}

	VulkanAllocatorH2M::VulkanAllocatorH2M(const std::string& tag)
		: m_Device(VulkanContextH2M::GetCurrentDevice()), m_Tag(tag)
	{
	}

	VulkanAllocatorH2M::~VulkanAllocatorH2M()
	{
	}

	VmaAllocation VulkanAllocatorH2M::AllocateBuffer(VkBufferCreateInfo bufferCreateInfo, VmaMemoryUsage usage, VkBuffer& outBuffer)
	{
		VmaAllocationCreateInfo allocCreateInfo = {};
		allocCreateInfo.usage = usage;

		VmaAllocation allocation;
		vmaCreateBuffer(s_Data->Allocator, &bufferCreateInfo, &allocCreateInfo, &outBuffer, &allocation, nullptr);

		// TODO: Tracking
		VmaAllocationInfo allocInfo{};
		vmaGetAllocationInfo(s_Data->Allocator, allocation, &allocInfo);
		HZ_ALLOCATOR_LOG("VulkanAllocator ({0}): allocating buffer; size = {1}", m_Tag, Utils::BytesToString(allocInfo.size));

		{
			s_Data->TotalAllocatedBytes += allocInfo.size;
			HZ_ALLOCATOR_LOG("VulkanAllocator ({0}): total allocated since start is {1}", m_Tag, Utils::BytesToString(s_Data->TotalAllocatedBytes));
		}

		return allocation;
	}

	void VulkanAllocatorH2M::Allocate(VkMemoryRequirements requirements, VkDeviceMemory* dest, VkMemoryPropertyFlags flags /*= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT*/,
		bool deviceAddress /*= false*/)
	{
		MORAVA_CORE_ASSERT(m_Device);

		// TODO: Tracking
		Log::GetLogger()->trace("VulkanAllocator ({0}): allocating {1} bytes", m_Tag, requirements.size);

		VkMemoryAllocateInfo memAlloc = {};
		memAlloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		memAlloc.allocationSize = requirements.size;
		memAlloc.memoryTypeIndex = m_Device->GetPhysicalDevice()->GetMemoryTypeIndex(requirements.memoryTypeBits, flags);
		VkMemoryAllocateFlagsInfo allocateFlags = {};
		if (deviceAddress)
		{
			allocateFlags.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
			allocateFlags.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
			memAlloc.pNext = &allocateFlags;
		}
		VK_CHECK_RESULT_H2M(vkAllocateMemory(m_Device->GetVulkanDevice(), &memAlloc, nullptr, dest));
	}

	VmaAllocation VulkanAllocatorH2M::AllocateImage(VkImageCreateInfo imageCreateInfo, VmaMemoryUsage usage, VkImage& outImage)
	{
		VmaAllocationCreateInfo allocCreateInfo = {};
		allocCreateInfo.usage = usage;

		VmaAllocation allocation;
		vmaCreateImage(s_Data->Allocator, &imageCreateInfo, &allocCreateInfo, &outImage, &allocation, nullptr);

		// TODO: Tracking
		VmaAllocationInfo allocInfo;
		vmaGetAllocationInfo(s_Data->Allocator, allocation, &allocInfo);
		HZ_ALLOCATOR_LOG("VulkanAllocator ({0}): allocating image; size = {1}", m_Tag, Utils::BytesToString(allocInfo.size));

		{
			s_Data->TotalAllocatedBytes += allocInfo.size;
			HZ_ALLOCATOR_LOG("VulkanAllocator ({0}): total allocated since start is {1}", m_Tag, Utils::BytesToString(s_Data->TotalAllocatedBytes));
		}
		return allocation;
	}

	void VulkanAllocatorH2M::Free(VmaAllocation allocation)
	{
		VulkanFrameSync::WaitForGpu(); // frames in flight: the last frame may still use it
		vmaFreeMemory(s_Data->Allocator, allocation);
	}

	void VulkanAllocatorH2M::DestroyImage(VkImage image, VmaAllocation allocation)
	{
		MORAVA_CORE_ASSERT(image);
		MORAVA_CORE_ASSERT(allocation);
		VulkanFrameSync::WaitForGpu(); // frames in flight: the last frame may still use it
		vmaDestroyImage(s_Data->Allocator, image, allocation);
	}

	void VulkanAllocatorH2M::DestroyBuffer(VkBuffer buffer, VmaAllocation allocation)
	{
		MORAVA_CORE_ASSERT(buffer);
		MORAVA_CORE_ASSERT(allocation);
		VulkanFrameSync::WaitForGpu(); // frames in flight: the last frame may still use it
		vmaDestroyBuffer(s_Data->Allocator, buffer, allocation);
	}

	void VulkanAllocatorH2M::UnmapMemory(VmaAllocation allocation)
	{
		vmaUnmapMemory(s_Data->Allocator, allocation);
	}

	void VulkanAllocatorH2M::DumpStats()
	{
	}

	GPUMemoryStatsH2M VulkanAllocatorH2M::GetStats()
	{
		return GPUMemoryStatsH2M();
	}

	void VulkanAllocatorH2M::Init(Ref<VulkanDeviceH2M> device)
	{
		s_Data = new VulkanAllocatorData();

		// Initialize VulkanMemoryAllocator
		VmaAllocatorCreateInfo allocatorInfo = {};
		allocatorInfo.vulkanApiVersion = MoravaVulkanVersion;
		allocatorInfo.physicalDevice = device->GetPhysicalDevice()->GetVulkanPhysicalDevice();
		allocatorInfo.device = device->GetVulkanDevice();
		allocatorInfo.instance = VulkanContextH2M::GetInstance();
		// The RHI's buffers that ray tracing reads by their address (vertices and indices, acceleration structures)
		if (device->IsRayTracingSupported())
		{
			allocatorInfo.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
		}

		vmaCreateAllocator(&allocatorInfo, &s_Data->Allocator);
	}

	void VulkanAllocatorH2M::Shutdown()
	{
		vmaDestroyAllocator(s_Data->Allocator);

		delete s_Data;
		s_Data = nullptr;
	}

	VmaAllocator& VulkanAllocatorH2M::GetVMAAllocator()
	{
		return s_Data->Allocator;
	}

}
