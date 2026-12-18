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

	VkFormat ConvertFormat(Format format);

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
