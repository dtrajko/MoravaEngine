/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Renderer/Resources/RenderServices.h"

#include "Platform/Vulkan/VulkanChecks.h"
#include "Platform/Vulkan/VulkanDevice.h"
#include "Platform/Vulkan/VulkanAllocator.h"

#include "Core/Window.h"


struct GLFWwindow;

namespace H2M
{

	class VulkanContext : public RendererContext
	{
	public:
		VulkanContext(Window* window);
		virtual ~VulkanContext();

		virtual void Init() override;

		Ref<VulkanDevice> GetDevice() { return m_Device; }

		static VkInstance GetInstance() { return s_VulkanInstance; }

		static Ref<VulkanContext> Get() { return Ref<VulkanContext>(RenderServices::GetContext()); }
		static Ref<VulkanDevice> GetCurrentDevice() { return Get()->GetDevice(); }

		// virtual void Create() override;                               // TODO: remove the method (replace with Init)
		virtual void SwapBuffers() override;                             // TODO: remove the method
		virtual void OnResize(uint32_t width, uint32_t height) override; // TODO: remove the method
		virtual void BeginFrame() override;                              // TODO: remove the method

	private:
		Window* m_Window;

		// Devices
		Ref<VulkanPhysicalDevice> m_PhysicalDevice;
		Ref<VulkanDevice> m_Device;

		// Vulkan instance
		inline static VkInstance s_VulkanInstance;
		VkDebugReportCallbackEXT m_DebugReportCallback = VK_NULL_HANDLE;
		VkPipelineCache m_PipelineCache;

		// Swapchain recreation requested by OnResize, applied in BeginFrame (see there)
		bool m_ResizePending = false;
		uint32_t m_PendingWidth = 0, m_PendingHeight = 0;

		VulkanAllocator m_Allocator;

	};
}
