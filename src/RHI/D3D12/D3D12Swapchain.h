#pragma once

#include "RHI/D3D12/D3D12Resources.h"


namespace RHI::D3D12
{
	/**
	 * The window's back buffers, from DXGI. Unlike Vulkan's swapchain it needs no semaphores (DXGI presents after the queue's
	 * work so far), says itself which back buffer is next, and how a frame is presented is chosen at each Present, so another
	 * present mode doesn't make it again.
	 */
	class D3D12Swapchain final : public Swapchain
	{
	public:
		D3D12Swapchain(D3D12Device& device, const SwapchainDesc& desc);
		// (The GPU is idle: ~D3D12Device)
		~D3D12Swapchain() override;

		// window: a GLFWwindow*
		bool Create(IDXGIAdapter1* adapter, void* window);

		const SwapchainDesc& GetDesc() const override { return m_Desc; }
		void ResizeSwapchain(uint32_t width, uint32_t height) override;
		void SetVSync(bool enabled) override;
		PresentMode GetPresentMode() const override { return m_PresentMode; }
		void SetPresentMode(PresentMode mode) override;
		const std::vector<PresentMode>& GetPresentModes() const override { return m_PresentModes; }
		bool BeginFrame() override;
		Texture* GetBackBuffer(uint32_t index) override { return index < m_BackBuffers.size() ? m_BackBuffers[index].Get() : nullptr; }
		uint32_t GetBackBufferCount() const override { return (uint32_t)m_BackBuffers.size(); }
		uint32_t GetCurrentBackBufferIndex() const override { return m_Current; }
		void Present() override;

		// A command list that uses the texture was executed (D3D12Device::Execute): is the frame's back buffer drawn?
		void OnExecuted(const Texture* texture) { m_IsDrawn = m_IsDrawn || texture == GetBackBuffer(m_Current); }

	private:
		bool TakeBackBuffers();
		void Remake(uint32_t width, uint32_t height); // of this size, with as many back buffers as the present mode wants
		void ReleaseBackBuffers(); // the GPU done with them, and none of the engine's references keeps DXGI's

		D3D12Device& m_Device;
		SwapchainDesc m_Desc;
		ComPtr<IDXGISwapChain3> m_Swapchain;
		UINT m_Flags = 0;
		PresentMode m_PresentMode = PresentMode::VSync;
		std::vector<PresentMode> m_PresentModes;
		std::optional<PresentMode> m_AskedPresentMode;  // SetPresentMode's (none: by VSyncEnabled)
		std::vector<TextureHandle> m_BackBuffers;       // none while the window is minimized
		uint32_t m_Current = 0;
		bool m_FrameOpen = false;
		bool m_IsDrawn = false;
	};
}
