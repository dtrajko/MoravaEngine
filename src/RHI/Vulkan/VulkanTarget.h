#pragma once

// The Vulkan versions the renderer runs on, in one place. It needs 1.1 (many Android phones have no more) and uses 1.2 where
// the GPU has it: ray tracing, and timeline semaphores and query resets without extensions. A newer driver (say Vulkan
// 1.4) still runs the renderer at 1.2. The instance asks for the highest one, a device below the lowest is refused
// (RHI/Vulkan/VulkanSupport), and the shaders are compiled for the lowest one, but for the ray-traced ones (Assets/ShaderCompile).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>


namespace VulkanTarget
{
	constexpr uint32_t Lowest = VK_API_VERSION_1_1;
	constexpr uint32_t Highest = VK_API_VERSION_1_2;

	// The highest version to use: Highest, or less with --vulkan (a test: the validation layer then reports what needs more)
	uint32_t GetHighest();

	// --vulkan 1.1, as on a phone; 1.1-bare: without the extensions for timeline semaphores and query resets too, as on an
	// old one; 1.2: as without the option. False: none of these. Before the instance is made
	bool SetHighest(const std::string& name);
	bool UsesExtensions(); // false: 1.1-bare

	// The version the renderer uses on a device of this one (VkPhysicalDeviceProperties::apiVersion)
	uint32_t GetUsed(uint32_t deviceVersion);

	// "Vulkan 1.2"
	std::string GetName(uint32_t version);

	// The functions that came with Vulkan 1.2, or before it with an extension: asked of the device, as a program linked with
	// them wouldn't start on an Android phone whose Vulkan library is of 1.1. Null: the device has neither
	struct Functions
	{
		PFN_vkWaitSemaphores WaitSemaphores = nullptr;
		PFN_vkGetSemaphoreCounterValue GetSemaphoreCounterValue = nullptr;
		PFN_vkResetQueryPool ResetQueryPool = nullptr;
		PFN_vkGetBufferDeviceAddress GetBufferDeviceAddress = nullptr;
	};
	void LoadFunctions(VkDevice device, uint32_t usedVersion);
	const Functions& Get();
}
