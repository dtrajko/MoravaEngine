#pragma once

#include "RHI/GpuMemory.h"
#include "RHI/Vulkan/VulkanBackend.h"

#include "VulkanMemoryAllocator/vk_mem_alloc.h"

#include <atomic>
#include <mutex>
#include <vector>


namespace RHI::Vulkan
{
	// A view's channels: as they are, with alpha 1 (opaque), the first one as gray with alpha 1 (a depth texture shown)
	enum class ViewSwizzle : uint8_t
	{
		Identity,
		Opaque,
		RedAsGray,
	};

	class VulkanTexture final : public Texture, public Destroyable
	{
	public:
		VulkanTexture(const TextureDesc& desc) : m_Desc(desc) {}

		const TextureDesc& GetDesc() const override { return m_Desc; }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device);
		// An image made elsewhere (a swapchain's back buffer): its views are the texture's, the image isn't
		void CreateForImage(VkDevice device, VkImage image);

		// A view of a part of the texture, made the first time it is asked for and kept as long as the texture
		VkImageView GetView(TextureSubresourceRange subresources, TextureDimension dimension, Format format, VkImageAspectFlags aspects,
			ViewSwizzle swizzle = ViewSwizzle::Identity);

		VkImage GetImage() const { return m_Image; }

		// A KeepInitialState texture is in its initial state between command lists once a list has put it there (before
		// that, Vulkan's UNDEFINED: its contents don't matter yet)
		bool IsInInitialState() const { return m_InInitialState.load(); }
		void SetInInitialState() { m_InInitialState = true; }

		// The state it is in between command lists after SetPermanentTextureState (Unknown: none)
		ResourceStates GetPermanentState() const { return m_PermanentState.load(); }
		void SetPermanentState(ResourceStates state) { m_PermanentState = state; }

		// A command list used it in a state it didn't know: true the first time (logged once)
		bool NoteUntracked() { return !m_UntrackedNoted.exchange(true); }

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
			ViewSwizzle Swizzle = ViewSwizzle::Identity;
			VkImageView Handle = VK_NULL_HANDLE;
		};

		TextureDesc m_Desc;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkImage m_Image = VK_NULL_HANDLE;
		VmaAllocation m_Allocation = nullptr;
		GpuMemoryEntry m_Memory;
		bool m_OwnsImage = true;
		std::mutex m_ViewsMutex;
		std::vector<View> m_Views;
		std::atomic<bool> m_InInitialState{ false };
		std::atomic<ResourceStates> m_PermanentState{ ResourceStates::Unknown };
		std::atomic<bool> m_UntrackedNoted{ false };
	};

	/**
	 * A texture the CPU reads or writes (a readback, an upload), as a buffer of its own: its subresources one after the
	 * other (slice by slice, in each its mips), a row as long as its texels (or blocks) take, no padding. Mapped as long as
	 * it lives; mapping doesn't wait for the GPU (unlike NVRHI's): the caller reads it after the work that copied into it
	 * is done (an event query, or the frames in flight).
	 */
	class VulkanStagingTexture final : public StagingTexture
	{
	public:
		VulkanStagingTexture(const TextureDesc& desc) : m_Desc(desc) {}

		const TextureDesc& GetDesc() const override { return m_Desc; }

		// cpuAccess: Read (copies from textures) or Write (copies into them)
		bool Create(Device& device, CpuAccess cpuAccess);
		Buffer* GetBuffer() const { return m_Buffer.Get(); }
		// Where the region's first texel is in the buffer (bytes), and the row pitch of its subresource; false outside the texture
		bool Locate(const TextureRegion& region, uint64_t& offset, size_t& rowPitch, size_t& slicePitch) const;

	private:
		TextureDesc m_Desc;
		BufferHandle m_Buffer;                  // (freed after the frames in flight that use it, as any buffer)
		std::vector<uint64_t> m_SubresourceOffsets; // by slice * MipLevels + mip
	};
}
