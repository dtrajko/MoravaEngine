/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Renderer/Resources/RenderServices.h"

#include "Platform/RHI/RHIContext.h"

#include "Platform/Vulkan/VulkanChecks.h"
#include "Platform/Vulkan/VulkanDevice.h"
#include "Platform/Vulkan/VulkanAllocator.h"

#include "Core/Window.h"


struct GLFWwindow;

// The Vulkan instance, the device and the RHI's device on it (RHIContext: the window's frames)
class VulkanContext : public RHIContext
{
public:
	VulkanContext(Window* window);
	virtual ~VulkanContext();

	virtual void Init() override;

	Ref<VulkanDevice> GetDevice() { return m_Device; }

	static VkInstance GetInstance() { return s_VulkanInstance; }

	static Ref<VulkanContext> Get() { return Ref<VulkanContext>(RenderServices::GetContext()); }
	static Ref<VulkanDevice> GetCurrentDevice() { return Get()->GetDevice(); }

private:
	// Devices
	Ref<VulkanPhysicalDevice> m_PhysicalDevice;
	Ref<VulkanDevice> m_Device;

	// Vulkan instance
	inline static VkInstance s_VulkanInstance;
	VkDebugReportCallbackEXT m_DebugReportCallback = VK_NULL_HANDLE;
	VkPipelineCache m_PipelineCache;

	VulkanAllocator m_Allocator;

};
