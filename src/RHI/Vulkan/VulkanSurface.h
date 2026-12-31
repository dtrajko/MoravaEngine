#pragma once

#include <vulkan/vulkan.h>

#include <vector>


/**
 * What the window system adds to Vulkan: the instance extensions its surfaces need, and the surface of a window. Each
 * platform has these functions once: Platform/GLFW/GLFWVulkanSurface.cpp for Windows, Linux and macOS, Android's from its
 * ANativeWindow (docs/android/Android_Export_Plan.html).
 */
namespace RHI::Vulkan
{
	// Empty: Vulkan can't show pictures here
	std::vector<const char*> GetSurfaceExtensions();

	// window: DeviceDesc::WindowHandle (a GLFWwindow*)
	VkResult CreateSurface(VkInstance instance, void* window, VkSurfaceKHR* surface);
}
