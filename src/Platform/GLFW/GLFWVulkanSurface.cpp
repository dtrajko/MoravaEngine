#if defined(GRAPHICS_API_VULKAN)

#include "RHI/Vulkan/VulkanSurface.h"

#include <GLFW/glfw3.h>


namespace RHI::Vulkan
{
	std::vector<const char*> GetSurfaceExtensions()
	{
		uint32_t count = 0;
		const char** extensions = glfwVulkanSupported() ? glfwGetRequiredInstanceExtensions(&count) : nullptr;
		return extensions ? std::vector<const char*>(extensions, extensions + count) : std::vector<const char*>();
	}

	VkResult CreateSurface(VkInstance instance, void* window, VkSurfaceKHR* surface)
	{
		return glfwCreateWindowSurface(instance, static_cast<GLFWwindow*>(window), nullptr, surface);
	}
}

#endif
