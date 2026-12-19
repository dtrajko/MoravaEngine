#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include "VulkanMemoryAllocator/vk_mem_alloc.h"


/**
 * The backend's small resource classes: buffers and samplers (R2 adds shaders, queries, binding layouts and sets). A
 * class that grows large moves to its own header, as the texture did (VulkanTexture.h).
 */
namespace RHI::Vulkan
{
	class VulkanBuffer final : public Buffer, public Destroyable
	{
	public:
		VulkanBuffer(const BufferDesc& desc) : m_Desc(desc) {}

		const BufferDesc& GetDesc() const override { return m_Desc; }
		NativeObject GetNativeObject(ObjectType type) override;

		void* GetMapped() const { return m_AllocationInfo.pMappedData; }

		// Its memory: the key of the writes kept for Present (VulkanFrameSync)
		VkDeviceMemory GetMemory() const { return m_AllocationInfo.deviceMemory; }

		bool Create(VkDevice device, bool deviceAddress);
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		BufferDesc m_Desc;
		VkBuffer m_Buffer = VK_NULL_HANDLE;
		VmaAllocation m_Allocation = nullptr;
		VmaAllocationInfo m_AllocationInfo = {};
		VkDeviceAddress m_Address = 0;
	};

	class VulkanSampler final : public Sampler, public Destroyable
	{
	public:
		VulkanSampler(const SamplerDesc& desc) : m_Desc(desc) {}

		const SamplerDesc& GetDesc() const override { return m_Desc; }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device);
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		SamplerDesc m_Desc;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkSampler m_Sampler = VK_NULL_HANDLE;
	};
}
