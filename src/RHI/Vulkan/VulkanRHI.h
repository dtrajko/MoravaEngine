#pragma once

#include "RHI/RHIDevice.h"

#include <vulkan/vulkan.h>

namespace H2M { class VulkanDeviceH2M; }


/**
 * The RHI's Vulkan backend (docs/rendering/RHI_Plan.html, phase R1 on): resources made with VMA on the device of H2M's
 * VulkanContextH2M, freed by Device::RunGarbageCollection once no frame in flight uses them.
 *
 * The helpers below reach the Vulkan objects behind RHI resources (Resource::GetNativeObject): the escape hatch of the
 * port, for the passes that still record Vulkan commands themselves (phases R1 to R3). R4 removes them with the last
 * vk* call in the renderer.
 */
namespace RHI::Vulkan
{
	// Phase R1: the Vulkan device the RHI works on, the one the window's context made (before RHI::CreateDevice; the
	// renderer's context isn't registered yet then). R2 moves the device's making behind the RHI
	void UseContextDevice(H2M::VulkanDeviceH2M* device);

	Device* CreateDevice(const DeviceDesc& desc);

	// Phase R2.1 to R2.3: a command list that records into a command buffer of the frame's (the frame's submit is the
	// window's until R2.3 moves the frame into the device), in Open's place. The renderer's own Vulkan commands go before
	// and after its commands in the same command buffer (after them: CommandList::ClearState before its next state). Its
	// Close doesn't end the command buffer and it isn't executed: what it used is kept for the frames in flight
	void OpenWithCommandBuffer(CommandList* commandList, VkCommandBuffer commandBuffer);

	VkFormat ConvertFormat(Format format);
	Format ConvertFormat(VkFormat format); // UNKNOWN: not one of the RHI's formats

	inline VkImage GetVkImage(Texture* texture)
	{
		return texture ? texture->GetNativeObject(ObjectType::VK_Image).As<VkImage>() : VK_NULL_HANDLE;
	}

	// A view of the texture, kept by it (made the first time it is asked for). Unknown dimension, UNKNOWN format: the
	// texture's own; aspects 0: all of the format's (depth and stencil for an attachment; a sampled view of a depth-stencil
	// texture takes VK_IMAGE_ASPECT_DEPTH_BIT alone)
	VkImageView GetVkImageView(Texture* texture, TextureSubresourceRange subresources = AllSubresources,
		TextureDimension dimension = TextureDimension::Unknown, Format format = Format::UNKNOWN, VkImageAspectFlags aspects = 0);

	inline VkSampler GetVkSampler(Sampler* sampler)
	{
		return sampler ? sampler->GetNativeObject(ObjectType::VK_Sampler).As<VkSampler>() : VK_NULL_HANDLE;
	}

	inline VkBuffer GetVkBuffer(Buffer* buffer)
	{
		return buffer ? buffer->GetNativeObject(ObjectType::VK_Buffer).As<VkBuffer>() : VK_NULL_HANDLE;
	}

	inline VkDeviceAddress GetDeviceAddress(Buffer* buffer)
	{
		return buffer ? buffer->GetNativeObject(ObjectType::VK_DeviceAddress).Integer : 0;
	}

	// All of the buffer, as a descriptor set write takes it
	inline VkDescriptorBufferInfo GetDescriptorInfo(Buffer* buffer)
	{
		return { GetVkBuffer(buffer), 0, VK_WHOLE_SIZE };
	}
}
