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

	// An open command list's command buffer, for the passes that still record Vulkan commands into it (the frame's list:
	// the renderer's Vulkan commands and the RHI's in one command buffer; after Vulkan commands, CommandList::ClearState
	// before the list's next state). Resources used by those commands are kept until the frame is done (the garbage
	// collection frees a released resource after the submission of the frame it was released in)
	inline VkCommandBuffer GetVkCommandBuffer(CommandList* commandList)
	{
		return commandList ? commandList->GetNativeObject(ObjectType::VK_CommandBuffer).As<VkCommandBuffer>() : VK_NULL_HANDLE;
	}

	// A render pass compatible with those of the RHI's render passes into these formats: for a pipeline made outside the
	// RHI that draws in one (ImGui's, in the back buffer's)
	VkRenderPass GetCompatibleRenderPass(const FramebufferInfo& info);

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

	// A binding layout's descriptor set layout: for the pipelines made outside the RHI whose sets are RHI binding sets
	// (VulkanShaderH2M's declared layouts, phase R3)
	inline VkDescriptorSetLayout GetVkDescriptorSetLayout(BindingLayout* layout)
	{
		return layout ? layout->GetNativeObject(ObjectType::VK_DescriptorSetLayout).As<VkDescriptorSetLayout>() : VK_NULL_HANDLE;
	}

	// A binding set's descriptor set, bound by the passes that still record Vulkan commands (until R3.4 and R4 move them)
	inline VkDescriptorSet GetVkDescriptorSet(BindingSet* set)
	{
		return set ? set->GetNativeObject(ObjectType::VK_DescriptorSet).As<VkDescriptorSet>() : VK_NULL_HANDLE;
	}

	// The descriptor type of a binding layout's item (VK_DESCRIPTOR_TYPE_MAX_ENUM: none, as for draw constants)
	VkDescriptorType GetDescriptorType(ResourceType type);

	// All of the buffer, as a descriptor set write takes it
	inline VkDescriptorBufferInfo GetDescriptorInfo(Buffer* buffer)
	{
		return { GetVkBuffer(buffer), 0, VK_WHOLE_SIZE };
	}
}
