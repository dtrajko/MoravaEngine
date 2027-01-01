#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include <vector>


namespace RHI::Vulkan
{
	class VulkanDevice;

	/**
	 * The window's swapchain (R2.3a: the RHI's, made by the device for DeviceDesc::WindowHandle). Its back buffers are RHI
	 * textures (the images are the swapchain's). A frame: BeginFrame acquires the next image; the submission that uses its
	 * back buffer waits for the acquire (Device::ExecuteCommandLists asks TakeAcquireWait); Present signals that the
	 * frame is done with the image and presents it. An image out of date (a resize the window hasn't told yet, a monitor
	 * change): the swapchain is made again at the surface's size. The surface itself may go too, and come back (Android
	 * takes an app's window away when it leaves the screen): ReleaseWindow and SetWindow, or a lost surface found by a frame.
	 */
	class VulkanSwapchain final : public Swapchain
	{
	public:
		VulkanSwapchain(VulkanDevice& device, void* window, const SwapchainDesc& desc) : m_Device(device), m_Window(window), m_Desc(desc) {}
		~VulkanSwapchain() override;

		bool Create();

		const SwapchainDesc& GetDesc() const override { return m_Desc; }
		void ResizeSwapchain(uint32_t width, uint32_t height) override;
		void SetVSync(bool enabled) override;
		PresentMode GetPresentMode() const override { return m_PresentMode; }
		void SetPresentMode(PresentMode mode) override;
		const std::vector<PresentMode>& GetPresentModes() const override { return m_PresentModes; }
		bool BeginFrame() override;
		Texture* GetBackBuffer(uint32_t index) override { return index < m_BackBuffers.size() ? m_BackBuffers[index].Get() : nullptr; }
		uint32_t GetBackBufferCount() const override { return (uint32_t)m_BackBuffers.size(); }
		uint32_t GetCurrentBackBufferIndex() const override { return m_Image; }
		uint32_t GetQuarterTurns() const override { return m_QuarterTurns; }
		void Present() override;
		void ReleaseWindow() override;
		bool SetWindow(void* window) override;

		// For the device's submissions: the acquired image's semaphore, once (VK_NULL_HANDLE: none waiting, or it was
		// taken), when the submission uses the current back buffer
		VkSemaphore TakeAcquireWait(const HeldResources& held);
		bool IsFrameOpen() const { return m_FrameOpen; }

	private:
		bool CreateSurface(); // of m_Window, with its format
		bool CreateSwapchain();
		void DestroyBackBuffers();
		bool HasOtherShape() const; // another size than its surface now, or turned another way

		VulkanDevice& m_Device;
		void* m_Window = nullptr;
		SwapchainDesc m_Desc;
		VkSurfaceKHR m_Surface = VK_NULL_HANDLE;
		VkSwapchainKHR m_Swapchain = VK_NULL_HANDLE;
		VkSurfaceTransformFlagBitsKHR m_Transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR; // the back buffers' (preTransform)
		uint32_t m_QuarterTurns = 0;
		VkFormat m_Format = VK_FORMAT_UNDEFINED;
		VkColorSpaceKHR m_ColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
		PresentMode m_PresentMode = PresentMode::VSync;
		std::vector<PresentMode> m_PresentModes;          // the ones the window has
		std::optional<PresentMode> m_AskedPresentMode;    // SetPresentMode's (none: by VSyncEnabled)
		std::vector<TextureHandle> m_BackBuffers;
		// Signaled when the acquired image can be drawn into: one per frame slot (a slot comes round once its last frame
		// is done). Signaled when the frame is done with the image (waited for by its presentation): one per image
		std::vector<VkSemaphore> m_AcquireSemaphores, m_RenderComplete;
		uint32_t m_Image = 0;
		bool m_FrameOpen = false;     // BeginFrame, not presented yet
		bool m_AcquirePending = false; // the acquire semaphore not waited for by a submission yet
	};
}
