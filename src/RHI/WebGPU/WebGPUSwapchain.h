#pragma once

#include "RHI/WebGPU/WebGPUResources.h"


namespace RHI::WebGPU
{
	/**
	 * The window's surface. WebGPU keeps the back buffers itself and gives one for each frame (BeginFrame), so there is one
	 * back buffer here, another texture each frame: a pass takes it from GetBackBuffer every time.
	 */
	class WebGPUSwapchain final : public Swapchain
	{
	public:
		WebGPUSwapchain(WebGPUDevice& device, const SwapchainDesc& desc) : m_Device(device), m_Desc(desc) {}
		~WebGPUSwapchain() override;

		// Before the adapter is asked for (it must be able to present to the surface). window: a GLFWwindow*
		bool CreateSurface(const wgpu::Instance& instance, void* window);
		const wgpu::Surface& GetSurface() const { return m_Surface; }
		// Once the device is there
		bool Create(const wgpu::Adapter& adapter);

		const SwapchainDesc& GetDesc() const override { return m_Desc; }
		void ResizeSwapchain(uint32_t width, uint32_t height) override;
		void SetVSync(bool enabled) override;
		PresentMode GetPresentMode() const override { return m_PresentMode; }
		void SetPresentMode(PresentMode mode) override;
		const std::vector<PresentMode>& GetPresentModes() const override { return m_PresentModes; }
		bool BeginFrame() override;
		Texture* GetBackBuffer(uint32_t index) override { return index == 0 ? m_BackBuffer.Get() : nullptr; }
		uint32_t GetBackBufferCount() const override { return 1; }
		uint32_t GetCurrentBackBufferIndex() const override { return 0; }
		void Present() override;

	private:
		void Configure();

		WebGPUDevice& m_Device;
		SwapchainDesc m_Desc;
		wgpu::Surface m_Surface;
		wgpu::TextureUsage m_Usage = wgpu::TextureUsage::RenderAttachment;
		PresentMode m_PresentMode = PresentMode::VSync;
		std::vector<PresentMode> m_PresentModes;          // the ones the window has
		std::optional<PresentMode> m_AskedPresentMode;    // SetPresentMode's (none: by VSyncEnabled)
		TextureHandle m_BackBuffer;    // (between BeginFrame and Present)
		bool m_Configured = false;     // false: configured again by the next BeginFrame
	};
}
