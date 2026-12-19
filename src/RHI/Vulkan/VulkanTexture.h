#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include "VulkanMemoryAllocator/vk_mem_alloc.h"

#include <atomic>
#include <mutex>
#include <vector>


namespace RHI::Vulkan
{
	class VulkanTexture final : public Texture, public Destroyable
	{
	public:
		VulkanTexture(const TextureDesc& desc) : m_Desc(desc) {}

		const TextureDesc& GetDesc() const override { return m_Desc; }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device);

		// A view of a part of the texture, made the first time it is asked for and kept as long as the texture
		VkImageView GetView(TextureSubresourceRange subresources, TextureDimension dimension, Format format, VkImageAspectFlags aspects);

		VkImage GetImage() const { return m_Image; }

		// A KeepInitialState texture is in its initial state between command lists once a list has put it there (before
		// that, Vulkan's UNDEFINED: its contents don't matter yet)
		bool IsInInitialState() const { return m_InInitialState.load(); }
		void SetInInitialState() { m_InInitialState = true; }

		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		struct View
		{
			TextureSubresourceRange Subresources;
			TextureDimension Dimension;
			RHI::Format Format;
			VkImageAspectFlags Aspects;
			VkImageView Handle = VK_NULL_HANDLE;
		};

		TextureDesc m_Desc;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkImage m_Image = VK_NULL_HANDLE;
		VmaAllocation m_Allocation = nullptr;
		std::mutex m_ViewsMutex;
		std::vector<View> m_Views;
		std::atomic<bool> m_InInitialState{ false };
	};
}
