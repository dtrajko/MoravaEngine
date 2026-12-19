#include "RHI/Vulkan/VulkanCommandList.h"
#include "RHI/Vulkan/VulkanDevice.h"
#include "RHI/Vulkan/VulkanResources.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include "H2M/Platform/Vulkan/VulkanAllocatorH2M.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>


namespace RHI::Vulkan
{
	// A texture state as Vulkan sees it: the image layout, and the accesses and stages that wait on (or for) it
	struct VulkanState
	{
		VkImageLayout Layout = VK_IMAGE_LAYOUT_UNDEFINED;
		VkAccessFlags Access = 0;
		VkPipelineStageFlags Stages = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
	};

	// (One state at a time: the states a command list asks a texture for here are single ones)
	static VulkanState ConvertTextureState(ResourceStates state, VkPipelineStageFlags shaderStages)
	{
		const VkPipelineStageFlags depthTests = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		switch (state)
		{
		case ResourceStates::Unknown: return {};
		case ResourceStates::FragmentShaderResource:
			return { VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT };
		case ResourceStates::NonFragmentShaderResource:
			return { VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, shaderStages & ~VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT };
		case ResourceStates::ShaderResource:
			return { VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, shaderStages };
		case ResourceStates::Storage:
			return { VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, shaderStages };
		case ResourceStates::RenderTarget:
			return { VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
		case ResourceStates::DepthWrite:
			return { VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, depthTests };
		case ResourceStates::DepthRead:
			return { VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT, depthTests };
		case ResourceStates::CopyDest:
		case ResourceStates::ResolveDest:
			return { VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT };
		case ResourceStates::CopySource:
		case ResourceStates::ResolveSource:
			return { VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT };
		case ResourceStates::Present:
			return { VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT };
		default:
			return { VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT };
		}
	}

	static bool IsWriteState(ResourceStates state)
	{
		return state == ResourceStates::Storage || state == ResourceStates::RenderTarget || state == ResourceStates::DepthWrite ||
			state == ResourceStates::CopyDest || state == ResourceStates::ResolveDest;
	}

	// ---- Command lists

	VulkanCommandList::~VulkanCommandList()
	{
		if (!GetBackendDevice())
		{
			return; // (after DestroyDevice: left to the process's end)
		}
		if (m_CommandBuffer)
		{
			m_Device.FreeCommandBuffer(m_CommandBuffer);
		}
		ReleaseStaging();
	}

	void VulkanCommandList::Open()
	{
		if (m_CommandBuffer)
		{
			// Opened again without being executed: its last recording runs now
			m_Device.FreeCommandBuffer(TakeCommandBuffer());
		}
		ReleaseStaging();
		m_Textures.clear();
		m_Barriers.clear();
		m_BarrierSrcStages = m_BarrierDstStages = 0;
		m_Copied = false;
		m_Open = true;
	}

	void VulkanCommandList::ReleaseStaging()
	{
		for (const Staging& staging : m_Staging)
		{
			vmaDestroyBuffer(H2M::VulkanAllocatorH2M::GetVMAAllocator(), staging.Buffer, staging.Allocation);
		}
		m_Staging.clear();
	}

	void VulkanCommandList::Close()
	{
		// The textures back to their initial states, for whatever uses them after this list
		for (TrackedTexture& tracked : m_Textures)
		{
			const TextureDesc& desc = tracked.Texture->GetDesc();
			if (desc.KeepInitialState && desc.InitialState != ResourceStates::Unknown)
			{
				RequireTextureState(tracked.Texture.Get(), AllSubresources, desc.InitialState);
			}
		}
		CommitBarriers();
		for (TrackedTexture& tracked : m_Textures)
		{
			if (tracked.Texture->GetDesc().KeepInitialState)
			{
				static_cast<VulkanTexture*>(tracked.Texture.Get())->SetInInitialState();
			}
		}
		m_Textures.clear();

		if (m_CommandBuffer && m_Copied)
		{
			// The copies' writes before whatever reads the buffers after (the frame's work, submitted later)
			VkMemoryBarrier barrier = {};
			barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
			vkCmdPipelineBarrier(m_CommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
		}
		m_Open = false;
	}

	VkCommandBuffer VulkanCommandList::GetCommandBuffer()
	{
		if (!m_CommandBuffer)
		{
			m_CommandBuffer = m_Device.BeginCommandBuffer();
		}
		return m_CommandBuffer;
	}

	void VulkanCommandList::WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes)
	{
		if (!buffer || !data || byteSize == 0)
		{
			return;
		}
		VulkanBuffer* vulkanBuffer = static_cast<VulkanBuffer*>(buffer);
		if (destOffsetBytes + byteSize > buffer->GetDesc().ByteSize)
		{
			Log::GetLogger()->error("RHI Vulkan: WriteBuffer past the end of '{0}' ({1} + {2} > {3} bytes)", buffer->GetDesc().DebugName, destOffsetBytes,
				byteSize, buffer->GetDesc().ByteSize);
			return;
		}
		if (buffer->GetDesc().CpuAccess == CpuAccess::Write)
		{
			// Into its memory when no frame in flight reads it any more: at Present (VulkanFrameSync; at once with one frame in
			// flight)
			uint8_t* destination = (uint8_t*)vulkanBuffer->GetMapped() + destOffsetBytes;
			H2M::VulkanFrameSync::WriteMapped(vulkanBuffer->GetMemory(), destination, data, byteSize);
			return;
		}

		// A GPU-only buffer: through a staging buffer and a copy
		void* mapped = nullptr;
		const VkBuffer staging = CreateStaging(byteSize, &mapped);
		if (!staging)
		{
			return;
		}
		std::memcpy(mapped, data, byteSize);
		VkBufferCopy region = {};
		region.dstOffset = destOffsetBytes;
		region.size = byteSize;
		vkCmdCopyBuffer(GetCommandBuffer(), staging, GetVkBuffer(buffer), 1, &region);
		m_Copied = true;
	}

	VkBuffer VulkanCommandList::CreateStaging(size_t byteSize, void** mapped)
	{
		VkBufferCreateInfo bufferInfo = {};
		bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bufferInfo.size = byteSize;
		bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
		bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		VmaAllocationCreateInfo allocationInfo = {};
		allocationInfo.usage = VMA_MEMORY_USAGE_CPU_ONLY;
		allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
		Staging staging;
		VmaAllocationInfo allocated = {};
		const VkResult result = vmaCreateBuffer(H2M::VulkanAllocatorH2M::GetVMAAllocator(), &bufferInfo, &allocationInfo, &staging.Buffer,
			&staging.Allocation, &allocated);
		if (result != VK_SUCCESS || !allocated.pMappedData)
		{
			Log::GetLogger()->error("RHI Vulkan: a staging buffer of {0} bytes not made: VkResult {1}", byteSize, (int)result);
			if (result == VK_SUCCESS)
			{
				vmaDestroyBuffer(H2M::VulkanAllocatorH2M::GetVMAAllocator(), staging.Buffer, staging.Allocation);
			}
			return VK_NULL_HANDLE;
		}
		m_Staging.push_back(staging);
		*mapped = allocated.pMappedData;
		return staging.Buffer;
	}

	// ---- Texture states (the part of R2's state tracking the uploads need)

	VulkanCommandList::TrackedTexture* VulkanCommandList::Track(Texture* texture)
	{
		for (TrackedTexture& tracked : m_Textures)
		{
			if (tracked.Texture.Get() == texture)
			{
				return &tracked;
			}
		}
		const TextureDesc& desc = texture->GetDesc();
		const uint32_t slices = desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize;
		ResourceStates state = ResourceStates::Unknown;
		if (!desc.KeepInitialState)
		{
			NotYet("CommandList::BeginTrackingTextureState (a texture without KeepInitialState)", "R2");
		}
		else if (static_cast<VulkanTexture*>(texture)->IsInInitialState())
		{
			state = desc.InitialState;
		}
		TrackedTexture& tracked = m_Textures.emplace_back();
		tracked.Texture = texture;
		tracked.States.assign((size_t)desc.MipLevels * slices, state);
		return &tracked;
	}

	void VulkanCommandList::RequireTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates state)
	{
		TrackedTexture* tracked = Track(texture);
		const TextureDesc& desc = texture->GetDesc();
		const uint32_t slices = desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize;
		if (subresources.NumMipLevels == TextureSubresourceRange::AllMipLevels)
		{
			subresources.NumMipLevels = desc.MipLevels - subresources.BaseMipLevel;
		}
		if (subresources.NumArraySlices == TextureSubresourceRange::AllArraySlices)
		{
			subresources.NumArraySlices = slices - subresources.BaseArraySlice;
		}
		const VkPipelineStageFlags shaderStages = m_Device.GetShaderStages();
		const VulkanState after = ConvertTextureState(state, shaderStages);
		const VkImageAspectFlags aspects = GetAspects(desc.Format);
		for (uint32_t mip = subresources.BaseMipLevel; mip < subresources.BaseMipLevel + subresources.NumMipLevels && mip < desc.MipLevels; mip++)
		{
			for (uint32_t slice = subresources.BaseArraySlice; slice < subresources.BaseArraySlice + subresources.NumArraySlices && slice < slices; slice++)
			{
				ResourceStates& current = tracked->States[(size_t)mip * slices + slice];
				// A write after a write waits too (two uploads into one level)
				if (current == state && !IsWriteState(state))
				{
					continue;
				}
				const VulkanState before = ConvertTextureState(current, shaderStages);
				VkImageMemoryBarrier barrier = {};
				barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
				barrier.srcAccessMask = before.Access;
				barrier.dstAccessMask = after.Access;
				barrier.oldLayout = before.Layout;
				barrier.newLayout = after.Layout;
				barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
				barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
				barrier.image = static_cast<VulkanTexture*>(texture)->GetImage();
				barrier.subresourceRange = { aspects, mip, 1, slice, 1 };
				m_Barriers.push_back(barrier);
				m_BarrierSrcStages |= before.Stages;
				m_BarrierDstStages |= after.Stages;
				current = state;
			}
		}
	}

	void VulkanCommandList::CommitBarriers()
	{
		if (m_Barriers.empty())
		{
			return;
		}
		vkCmdPipelineBarrier(GetCommandBuffer(), m_BarrierSrcStages, m_BarrierDstStages, 0, 0, nullptr, 0, nullptr, (uint32_t)m_Barriers.size(),
			m_Barriers.data());
		m_Barriers.clear();
		m_BarrierSrcStages = m_BarrierDstStages = 0;
	}

	ResourceStates VulkanCommandList::GetTextureSubresourceState(Texture* texture, uint32_t arraySlice, uint32_t mipLevel)
	{
		for (const TrackedTexture& tracked : m_Textures)
		{
			if (tracked.Texture.Get() == texture)
			{
				const TextureDesc& desc = texture->GetDesc();
				const uint32_t slices = desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize;
				const size_t index = (size_t)mipLevel * slices + arraySlice;
				return index < tracked.States.size() ? tracked.States[index] : ResourceStates::Unknown;
			}
		}
		return ResourceStates::Unknown;
	}

	// ---- Uploads into textures

	void VulkanCommandList::WriteTexture(Texture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch)
	{
		if (!dest || !data)
		{
			return;
		}
		const TextureDesc& desc = dest->GetDesc();
		const FormatInfo& info = GetFormatInfo(desc.Format);
		if (mipLevel >= desc.MipLevels || arraySlice >= (desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize) || info.HasDepth ||
			info.HasStencil)
		{
			Log::GetLogger()->error("RHI Vulkan: WriteTexture into '{0}' (mip level {1}, array slice {2}) can't be done", desc.DebugName, mipLevel,
				arraySlice);
			return;
		}
		// The level's size in texels, and in the format's blocks (compressed formats: 4 x 4 texels a block)
		const uint32_t width = std::max(desc.Width >> mipLevel, 1u);
		const uint32_t height = std::max(desc.Height >> mipLevel, 1u);
		const uint32_t depth = desc.Dimension == TextureDimension::Texture3D ? std::max(desc.Depth >> mipLevel, 1u) : 1u;
		const uint32_t blockSize = std::max<uint32_t>(info.BlockSize, 1u);
		const uint32_t blockRows = (height + blockSize - 1) / blockSize;
		const size_t rowBytes = (size_t)((width + blockSize - 1) / blockSize) * info.BytesPerBlock;
		const size_t byteSize = rowBytes * blockRows * depth;

		// Into the staging buffer, the rows packed (the source's rows may be further apart)
		void* mapped = nullptr;
		const VkBuffer staging = CreateStaging(byteSize, &mapped);
		if (!staging)
		{
			return;
		}
		uint8_t* destination = (uint8_t*)mapped;
		const uint8_t* source = (const uint8_t*)data;
		if (rowPitch == rowBytes && (depth == 1 || depthPitch == rowBytes * blockRows))
		{
			std::memcpy(destination, source, byteSize);
		}
		else
		{
			for (uint32_t z = 0; z < depth; z++)
			{
				for (uint32_t row = 0; row < blockRows; row++)
				{
					std::memcpy(destination + (z * blockRows + row) * rowBytes, source + z * depthPitch + row * rowPitch, rowBytes);
				}
			}
		}

		RequireTextureState(dest, TextureSubresourceRange(mipLevel, 1, arraySlice, 1), ResourceStates::CopyDest);
		CommitBarriers();
		VkBufferImageCopy region = {};
		region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mipLevel, arraySlice, 1 };
		region.imageExtent = { width, height, depth };
		vkCmdCopyBufferToImage(GetCommandBuffer(), staging, static_cast<VulkanTexture*>(dest)->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
			&region);
	}

	void VulkanCommandList::GenerateMips(Texture* texture)
	{
		if (!texture)
		{
			return;
		}
		const TextureDesc& desc = texture->GetDesc();
		const FormatInfo& info = GetFormatInfo(desc.Format);
		if (info.BlockSize > 1 || info.HasDepth || info.HasStencil || desc.Dimension == TextureDimension::Texture3D)
		{
			Log::GetLogger()->error("RHI Vulkan: GenerateMips of '{0}' ({1}): only for uncompressed color textures", desc.DebugName, info.Name);
			return;
		}
		// Each level made from the one before it, filtered (a blit)
		const VkImage image = static_cast<VulkanTexture*>(texture)->GetImage();
		RequireTextureState(texture, TextureSubresourceRange(0, 1, 0, TextureSubresourceRange::AllArraySlices), ResourceStates::CopySource);
		for (uint32_t mip = 1; mip < desc.MipLevels; mip++)
		{
			RequireTextureState(texture, TextureSubresourceRange(mip, 1, 0, TextureSubresourceRange::AllArraySlices), ResourceStates::CopyDest);
			CommitBarriers();
			VkImageBlit blit = {};
			blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 0, desc.ArraySize };
			blit.srcOffsets[1] = { (int32_t)std::max(desc.Width >> (mip - 1), 1u), (int32_t)std::max(desc.Height >> (mip - 1), 1u), 1 };
			blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, desc.ArraySize };
			blit.dstOffsets[1] = { (int32_t)std::max(desc.Width >> mip, 1u), (int32_t)std::max(desc.Height >> mip, 1u), 1 };
			vkCmdBlitImage(GetCommandBuffer(), image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
				VK_FILTER_LINEAR);
			RequireTextureState(texture, TextureSubresourceRange(mip, 1, 0, TextureSubresourceRange::AllArraySlices), ResourceStates::CopySource);
		}
		CommitBarriers();
	}

	void VulkanCommandList::ClearBufferUInt(Buffer* buffer, uint32_t clearValue)
	{
		if (!buffer)
		{
			return;
		}
		vkCmdFillBuffer(GetCommandBuffer(), GetVkBuffer(buffer), 0, VK_WHOLE_SIZE, clearValue);
		m_Copied = true;
	}

	void VulkanCommandList::CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes)
	{
		if (!dest || !src || dataSizeBytes == 0)
		{
			return;
		}
		VkBufferCopy region = {};
		region.srcOffset = srcOffsetBytes;
		region.dstOffset = destOffsetBytes;
		region.size = dataSizeBytes;
		vkCmdCopyBuffer(GetCommandBuffer(), GetVkBuffer(src), GetVkBuffer(dest), 1, &region);
		m_Copied = true;
	}
}
