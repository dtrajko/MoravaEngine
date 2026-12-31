#include "VulkanTarget.h"

#include <algorithm>


namespace VulkanTarget
{
	static uint32_t s_Highest = Highest;
	static bool s_UsesExtensions = true;
	static Functions s_Functions;

	uint32_t GetHighest() { return s_Highest; }

	bool SetHighest(const std::string& name)
	{
		if (name != "1.1" && name != "1.1-bare" && name != "1.2")
		{
			return false;
		}
		s_Highest = name == "1.2" ? VK_API_VERSION_1_2 : VK_API_VERSION_1_1;
		s_UsesExtensions = name != "1.1-bare";
		return true;
	}

	bool UsesExtensions() { return s_UsesExtensions; }

	uint32_t GetUsed(uint32_t deviceVersion)
	{
		// (without the patch: 1.1.177 is used as 1.1)
		return std::min(VK_MAKE_API_VERSION(0, VK_API_VERSION_MAJOR(deviceVersion), VK_API_VERSION_MINOR(deviceVersion), 0), s_Highest);
	}

	std::string GetName(uint32_t version)
	{
		return "Vulkan " + std::to_string(VK_API_VERSION_MAJOR(version)) + "." + std::to_string(VK_API_VERSION_MINOR(version));
	}

	void LoadFunctions(VkDevice device, uint32_t usedVersion)
	{
		const bool core = usedVersion >= VK_API_VERSION_1_2;
		const auto load = [&](const char* name, const char* extensionName) { return vkGetDeviceProcAddr(device, core ? name : extensionName); };
		s_Functions.WaitSemaphores = (PFN_vkWaitSemaphores)load("vkWaitSemaphores", "vkWaitSemaphoresKHR");
		s_Functions.GetSemaphoreCounterValue = (PFN_vkGetSemaphoreCounterValue)load("vkGetSemaphoreCounterValue", "vkGetSemaphoreCounterValueKHR");
		s_Functions.ResetQueryPool = (PFN_vkResetQueryPool)load("vkResetQueryPool", "vkResetQueryPoolEXT");
		s_Functions.GetBufferDeviceAddress = (PFN_vkGetBufferDeviceAddress)load("vkGetBufferDeviceAddress", "vkGetBufferDeviceAddressKHR");
	}

	const Functions& Get() { return s_Functions; }
}
