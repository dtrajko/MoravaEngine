#include "RHI/Vulkan/VulkanTexture.h"
#include "RHI/Vulkan/VulkanDevice.h"

#include "Platform/Vulkan/VulkanAllocator.h"

#include "Core/Log.h"

#include <algorithm>

// The RHI frees only what the GPU is done with (RunGarbageCollection): its calls need no wait before them
#include "Platform/Vulkan/VulkanSyncShimUndef.h"


namespace RHI::Vulkan
{
	static VkImageViewType GetViewType(TextureDimension dimension)
	{
		switch (dimension)
		{
		case TextureDimension::Texture1D: return VK_IMAGE_VIEW_TYPE_1D;
		case TextureDimension::Texture2DArray: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
		case TextureDimension::TextureCube: return VK_IMAGE_VIEW_TYPE_CUBE;
		case TextureDimension::TextureCubeArray: return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
		case TextureDimension::Texture3D: return VK_IMAGE_VIEW_TYPE_3D;
		default: return VK_IMAGE_VIEW_TYPE_2D;
		}
	}

	NativeObject VulkanTexture::GetNativeObject(ObjectType type)
	{
		switch (type)
		{
		case ObjectType::VK_Image: return NativeObject((uint64_t)m_Image);
		case ObjectType::VK_ImageView: return NativeObject((uint64_t)GetView(AllSubresources, TextureDimension::Unknown, Format::UNKNOWN, 0));
		default: return NativeObject();
		}
	}

	bool VulkanTexture::Create(VkDevice device)
	{
		m_Device = device;
		const FormatInfo& info = GetFormatInfo(m_Desc.Format);
		VkImageCreateInfo imageInfo = {};
		imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		imageInfo.imageType = m_Desc.Dimension == TextureDimension::Texture1D ? VK_IMAGE_TYPE_1D :
			m_Desc.Dimension == TextureDimension::Texture3D ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
		imageInfo.format = ConvertFormat(m_Desc.Format);
		imageInfo.extent = { m_Desc.Width, m_Desc.Height, m_Desc.Dimension == TextureDimension::Texture3D ? m_Desc.Depth : 1u };
		imageInfo.mipLevels = m_Desc.MipLevels;
		imageInfo.arrayLayers = m_Desc.Dimension == TextureDimension::Texture3D ? 1u : m_Desc.ArraySize;
		imageInfo.samples = (VkSampleCountFlagBits)m_Desc.SampleCount;
		imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
		imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		if (m_Desc.Dimension == TextureDimension::TextureCube || m_Desc.Dimension == TextureDimension::TextureCubeArray)
		{
			imageInfo.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
		}
		if (m_Desc.IsTypeless)
		{
			imageInfo.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
		}
		// Every texture can be copied to and from (as NVRHI's textures)
		imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		if (m_Desc.IsShaderResource) imageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
		if (m_Desc.IsStorage) imageInfo.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
		if (m_Desc.IsRenderTarget)
		{
			imageInfo.usage |= info.HasDepth || info.HasStencil ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		}
		if (imageInfo.format == VK_FORMAT_UNDEFINED)
		{
			Log::GetLogger()->error("RHI Vulkan: texture '{0}' has no format", m_Desc.DebugName);
			return false;
		}

		VmaAllocationCreateInfo allocationInfo = {};
		allocationInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
		VmaAllocationInfo allocated = {};
		const VkResult result = vmaCreateImage(::VulkanAllocator::GetVMAAllocator(), &imageInfo, &allocationInfo, &m_Image, &m_Allocation, &allocated);
		if (result != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: texture '{0}' ({1} x {2}, {3}) not made: VkResult {4}", m_Desc.DebugName, m_Desc.Width, m_Desc.Height,
				info.Name, (int)result);
			return false;
		}
		SetObjectName(device, VK_OBJECT_TYPE_IMAGE, (uint64_t)m_Image, m_Desc.DebugName);
		m_Memory.Set(m_Desc, allocated.size);
		return true;
	}

	void VulkanTexture::CreateForImage(VkDevice device, VkImage image)
	{
		m_Device = device;
		m_Image = image;
		m_OwnsImage = false;
		SetObjectName(device, VK_OBJECT_TYPE_IMAGE, (uint64_t)m_Image, m_Desc.DebugName);
	}

	VkImageView VulkanTexture::GetView(TextureSubresourceRange subresources, TextureDimension dimension, Format format, VkImageAspectFlags aspects,
		ViewSwizzle swizzle)
	{
		if (!m_Image)
		{
			return VK_NULL_HANDLE;
		}
		if (subresources.NumMipLevels == TextureSubresourceRange::AllMipLevels)
		{
			subresources.NumMipLevels = m_Desc.MipLevels - subresources.BaseMipLevel;
		}
		if (subresources.NumArraySlices == TextureSubresourceRange::AllArraySlices)
		{
			subresources.NumArraySlices = (m_Desc.Dimension == TextureDimension::Texture3D ? 1u : m_Desc.ArraySize) - subresources.BaseArraySlice;
		}
		if (dimension == TextureDimension::Unknown)
		{
			dimension = m_Desc.Dimension;
		}
		if (format == Format::UNKNOWN)
		{
			format = m_Desc.Format;
		}
		if (aspects == 0)
		{
			aspects = GetAspects(format);
		}

		std::lock_guard<std::mutex> lock(m_ViewsMutex);
		for (const View& view : m_Views)
		{
			if (view.Subresources.BaseMipLevel == subresources.BaseMipLevel && view.Subresources.NumMipLevels == subresources.NumMipLevels &&
				view.Subresources.BaseArraySlice == subresources.BaseArraySlice && view.Subresources.NumArraySlices == subresources.NumArraySlices &&
				view.Dimension == dimension && view.Format == format && view.Aspects == aspects && view.Swizzle == swizzle)
			{
				return view.Handle;
			}
		}
		VkImageViewCreateInfo viewInfo = {};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = m_Image;
		viewInfo.viewType = GetViewType(dimension);
		viewInfo.format = ConvertFormat(format);
		viewInfo.subresourceRange = { aspects, subresources.BaseMipLevel, subresources.NumMipLevels, subresources.BaseArraySlice, subresources.NumArraySlices };
		if (swizzle == ViewSwizzle::Opaque)
		{
			viewInfo.components = { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_ONE };
		}
		else if (swizzle == ViewSwizzle::RedAsGray)
		{
			viewInfo.components = { VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ONE };
		}
		View view;
		view.Subresources = subresources;
		view.Dimension = dimension;
		view.Format = format;
		view.Aspects = aspects;
		view.Swizzle = swizzle;
		if (vkCreateImageView(m_Device, &viewInfo, nullptr, &view.Handle) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a view of texture '{0}' not made", m_Desc.DebugName);
			return VK_NULL_HANDLE;
		}
		m_Views.push_back(view);
		return view.Handle;
	}

	void VulkanTexture::DestroyNative()
	{
		if (VulkanDevice* device = GetBackendDevice())
		{
			device->GetRenderPasses().ForgetTexture(this); // the framebuffers of its views
		}
		for (const View& view : m_Views)
		{
			vkDestroyImageView(m_Device, view.Handle, nullptr);
		}
		m_Views.clear();
		if (m_Image && m_OwnsImage)
		{
			vmaDestroyImage(::VulkanAllocator::GetVMAAllocator(), m_Image, m_Allocation);
			m_Image = VK_NULL_HANDLE;
			m_Allocation = nullptr;
			m_Memory.Clear();
		}
	}

	// The pitches of a mip: a row of blocks, and a slice of rows (of a 3D texture)
	static void GetMipPitches(const TextureDesc& desc, uint32_t mip, size_t& rowPitch, size_t& slicePitch)
	{
		const FormatInfo& info = GetFormatInfo(desc.Format);
		const uint32_t block = std::max<uint32_t>(info.BlockSize, 1u);
		const uint32_t width = std::max(desc.Width >> mip, 1u), height = std::max(desc.Height >> mip, 1u);
		rowPitch = (size_t)((width + block - 1) / block) * info.BytesPerBlock;
		slicePitch = rowPitch * ((height + block - 1) / block);
	}

	bool VulkanStagingTexture::Create(Device& device, CpuAccess cpuAccess)
	{
		const uint32_t slices = m_Desc.Dimension == TextureDimension::Texture3D ? 1u : m_Desc.ArraySize;
		uint64_t size = 0;
		m_SubresourceOffsets.clear();
		for (uint32_t slice = 0; slice < slices; slice++)
		{
			for (uint32_t mip = 0; mip < m_Desc.MipLevels; mip++)
			{
				size_t rowPitch = 0, slicePitch = 0;
				GetMipPitches(m_Desc, mip, rowPitch, slicePitch);
				const uint32_t depth = m_Desc.Dimension == TextureDimension::Texture3D ? std::max(m_Desc.Depth >> mip, 1u) : 1u;
				m_SubresourceOffsets.push_back(size);
				size += ((uint64_t)slicePitch * depth + 15) & ~15ull; // (each subresource at a multiple of 16: any texel size divides it)
			}
		}
		BufferDesc desc;
		desc.ByteSize = size;
		desc.CpuAccess = cpuAccess;
		desc.DebugName = m_Desc.DebugName;
		m_Buffer = size > 0 ? device.CreateBuffer(desc) : nullptr;
		return m_Buffer != nullptr;
	}

	bool VulkanStagingTexture::Locate(const TextureRegion& region, uint64_t& offset, size_t& rowPitch, size_t& slicePitch) const
	{
		const uint32_t slices = m_Desc.Dimension == TextureDimension::Texture3D ? 1u : m_Desc.ArraySize;
		if (region.MipLevel >= m_Desc.MipLevels || region.ArraySlice >= slices)
		{
			return false;
		}
		GetMipPitches(m_Desc, region.MipLevel, rowPitch, slicePitch);
		const FormatInfo& info = GetFormatInfo(m_Desc.Format);
		const uint32_t block = std::max<uint32_t>(info.BlockSize, 1u);
		offset = m_SubresourceOffsets[(size_t)region.ArraySlice * m_Desc.MipLevels + region.MipLevel] + (uint64_t)region.Z * slicePitch +
			(uint64_t)(region.Y / block) * rowPitch + (uint64_t)(region.X / block) * info.BytesPerBlock;
		return true;
	}

	VkImageView GetVkImageView(Texture* texture, TextureSubresourceRange subresources, TextureDimension dimension, Format format, VkImageAspectFlags aspects)
	{
		return texture ? static_cast<VulkanTexture*>(texture)->GetView(subresources, dimension, format, aspects) : VK_NULL_HANDLE;
	}
}
