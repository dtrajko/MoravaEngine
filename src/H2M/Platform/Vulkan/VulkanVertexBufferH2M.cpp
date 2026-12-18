/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "VulkanVertexBufferH2M.h"

#include "VulkanContextH2M.h"

#include "H2M/Renderer/RendererH2M.h"

namespace H2M
{

	VulkanVertexBufferH2M::VulkanVertexBufferH2M(uint32_t size, VertexBufferUsageH2M usage)
		: m_Size(size)
	{
	}

	VulkanVertexBufferH2M::VulkanVertexBufferH2M(void* data, uint32_t size, VertexBufferUsageH2M usage)
		: m_Size(size)
	{
		m_LocalData = BufferH2M::Copy(data, size);

		//	Ref<VulkanVertexBuffer> instance = this;
		//	HazelRenderer::Submit([instance]() mutable
		//	{
		//		// TODO: Use staging
		//		auto device = VulkanContext::GetCurrentDevice()->GetVulkanDevice();
		//	
		//		// Index buffer
		//		VkBufferCreateInfo indexbufferInfo = {};
		//		indexbufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		//		indexbufferInfo.size = instance->m_Size;
		//		indexbufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
		//	
		//		// Copy index data to a buffer visible to the host
		//		VK_CHECK_RESULT_H2M(vkCreateBuffer(device, &indexbufferInfo, nullptr, &instance->m_VulkanBuffer));
		//		VkMemoryRequirements memoryRequirements;
		//		vkGetBufferMemoryRequirements(device, instance->m_VulkanBuffer, &memoryRequirements);
		//	
		//		VulkanAllocator allocator(device, "VertexBuffer");
		//		allocator.Allocate(memoryRequirements, &instance->m_DeviceMemory, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
		//	
		//		void* dstBuffer;
		//		VK_CHECK_RESULT_H2M(vkMapMemory(device, instance->m_DeviceMemory, 0, instance->m_Size, 0, &dstBuffer));
		//		memcpy(dstBuffer, instance->m_LocalData.Data, instance->m_Size);
		//		vkUnmapMemory(device, instance->m_DeviceMemory);
		//	
		//		VK_CHECK_RESULT_H2M(vkBindBufferMemory(device, instance->m_VulkanBuffer, instance->m_DeviceMemory, 0));
		//	});

		// An RHI buffer (docs/rendering/RHI_Plan.html, phase R1), in memory the CPU writes, as before: filled here, where no frame
		// uses it yet. Freed after the frames in flight that drew with it (RHI::Device::RunGarbageCollection)
		RHI::BufferDesc desc;
		desc.ByteSize = m_Size;
		desc.IsVertexBuffer = true;
		desc.CpuAccess = RHI::CpuAccessMode::Write;
		desc.DebugName = "Vertex buffer";
		// With ray tracing every mesh can be put into an acceleration structure, and a ray hit (or the compute skinning)
		// reads the buffer by its address or as a storage buffer
		if (RHI::GetDevice()->QueryFeatureSupport(RHI::Feature::RayTracingAccelStruct))
		{
			desc.IsAccelStructBuildInput = true;
			desc.IsStorageBuffer = true;
		}
		m_Buffer = RHI::GetDevice()->CreateBuffer(desc);
		if (m_Buffer)
		{
			memcpy(RHI::GetDevice()->MapBuffer(m_Buffer.Get(), RHI::CpuAccessMode::Write), m_LocalData.Data, m_Size);
		}
	}

	VulkanVertexBufferH2M::~VulkanVertexBufferH2M()
	{
		m_LocalData.Release();
	}

	void VulkanVertexBufferH2M::SetData(void* buffer, uint32_t size, uint32_t offset)
	{
	}

	void VulkanVertexBufferH2M::RT_SetData(void* buffer, uint32_t size, uint32_t offset)
	{
	}

}
