#include "RHI/Vulkan/VulkanSurface.h"

#include <android/native_window.h>
#include <vulkan/vulkan_android.h>


namespace RHI::Vulkan
{
	std::vector<const char*> GetSurfaceExtensions()
	{
		return { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME };
	}

	VkResult CreateSurface(VkInstance instance, void* window, VkSurfaceKHR* surface)
	{
		VkAndroidSurfaceCreateInfoKHR info = {};
		info.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
		info.window = static_cast<ANativeWindow*>(window);
		return vkCreateAndroidSurfaceKHR(instance, &info, nullptr, surface);
	}
}
