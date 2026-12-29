#include "RHI/D3D12/D3D12Swapchain.h"
#include "RHI/D3D12/D3D12Device.h"

#include "Core/Log.h"

#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>


namespace RHI::D3D12
{
	static const char* GetPresentModeName(PresentMode mode)
	{
		return mode == PresentMode::VSync ? "VSync" : mode == PresentMode::Mailbox ? "mailbox" : "immediate";
	}

	// Without waiting for the screen the back buffers must never run out: the GPU works on two frames, the screen shows one, the next to
	// be shown waits for the refresh, and those it overtook come back late. With three the GPU waited for the screen to give one back
	// (Racing at 180 Hz: 270 frames per second), with four sometimes (365, once 240), with six not any more (390, as with eight). With
	// VSync each one more would only be a finished frame more in line, shown later
	static uint32_t GetWantedBackBuffers(PresentMode mode) { return mode == PresentMode::VSync ? 3 : 6; }

	// (Here, not in the header: else its virtual table is in two object files, which the incremental linker refuses, LNK1163)
	D3D12Swapchain::D3D12Swapchain(D3D12Device& device, const SwapchainDesc& desc) : m_Device(device), m_Desc(desc)
	{
	}

	D3D12Swapchain::~D3D12Swapchain()
	{
		ReleaseBackBuffers();
	}

	bool D3D12Swapchain::Create(IDXGIAdapter1* adapter, void* window)
	{
		const HWND hwnd = glfwGetWin32Window(static_cast<GLFWwindow*>(window));
		ComPtr<IDXGIFactory5> factory;
		if (!hwnd || !m_Device.CheckResult(adapter->GetParent(IID_PPV_ARGS(&factory)), "the window's DXGI factory"))
		{
			return false;
		}
		// DXGI has no late frame that tears (Vulkan's relaxed VSync). Tearing: Windows 10 and a driver that can
		BOOL tearing = FALSE;
		if (FAILED(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing))))
		{
			tearing = FALSE;
		}
		m_PresentModes = { PresentMode::VSync, PresentMode::Mailbox };
		if (tearing)
		{
			m_PresentModes.push_back(PresentMode::Immediate);
			m_Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
		}
		m_PresentMode = ChoosePresentMode(m_PresentModes, m_Desc.VSyncEnabled, m_AskedPresentMode);

		// 8 bits a channel, linear (the composite writes display colors), as Vulkan's
		m_Desc.BackBufferFormat = Format::RGBA8_UNORM;
		m_Desc.BackBufferCount = GetWantedBackBuffers(m_PresentMode);
		DXGI_SWAP_CHAIN_DESC1 desc = {};
		desc.Width = m_Desc.BackBufferWidth;   // (0: the window's)
		desc.Height = m_Desc.BackBufferHeight;
		desc.Format = ConvertFormat(m_Desc.BackBufferFormat).Target;
		desc.SampleDesc.Count = 1;
		desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		desc.BufferCount = m_Desc.BackBufferCount;
		desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
		desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
		desc.Flags = m_Flags;
		ComPtr<IDXGISwapChain1> swapchain;
		if (!m_Device.CheckResult(factory->CreateSwapChainForHwnd(m_Device.GetQueue(), hwnd, &desc, nullptr, nullptr, &swapchain), "the window's swapchain") ||
			!m_Device.CheckResult(swapchain.As(&m_Swapchain), "the window's swapchain"))
		{
			return false;
		}
		// Alt+Enter is the application's: DXGI's own would take the screen for itself
		factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
		if (m_Desc.BackBufferWidth == 0 || m_Desc.BackBufferHeight == 0)
		{
			return true; // (minimized: its back buffers are taken when the window is back)
		}
		return TakeBackBuffers();
	}

	bool D3D12Swapchain::TakeBackBuffers()
	{
		m_BackBuffers.clear();
		for (uint32_t i = 0; i < m_Desc.BackBufferCount; i++)
		{
			ComPtr<ID3D12Resource> resource;
			if (!m_Device.CheckResult(m_Swapchain->GetBuffer(i, IID_PPV_ARGS(&resource)), "a back buffer"))
			{
				ReleaseBackBuffers();
				return false;
			}
			TextureDesc desc;
			desc.Width = m_Desc.BackBufferWidth;
			desc.Height = m_Desc.BackBufferHeight;
			desc.Format = m_Desc.BackBufferFormat;
			desc.IsRenderTarget = true;
			desc.IsShaderResource = false;
			desc.InitialState = ResourceStates::Present;
			desc.KeepInitialState = true;
			desc.DebugName = "Back buffer " + std::to_string(i);
			D3D12Texture* texture = new D3D12Texture(desc);
			m_BackBuffers.push_back(TextureHandle(texture));
			texture->Adopt(resource);
		}
		m_Current = m_Swapchain->GetCurrentBackBufferIndex();
		Log::GetLogger()->info("RHI DirectX 12: swapchain {0} x {1}, {2} back buffers, {3}", m_Desc.BackBufferWidth, m_Desc.BackBufferHeight, m_Desc.BackBufferCount,
			GetPresentModeName(m_PresentMode));
		return true;
	}

	void D3D12Swapchain::ReleaseBackBuffers()
	{
		if (m_BackBuffers.empty())
		{
			return;
		}
		m_Device.WaitForIdle();
		for (const TextureHandle& texture : m_BackBuffers)
		{
			static_cast<D3D12Texture*>(texture.Get())->ReleaseNative();
		}
		m_BackBuffers.clear();
		m_FrameOpen = false;
	}

	void D3D12Swapchain::ResizeSwapchain(uint32_t width, uint32_t height)
	{
		if (width != m_Desc.BackBufferWidth || height != m_Desc.BackBufferHeight)
		{
			Remake(width, height);
		}
	}

	void D3D12Swapchain::Remake(uint32_t width, uint32_t height)
	{
		ReleaseBackBuffers();
		m_Desc.BackBufferCount = GetWantedBackBuffers(m_PresentMode);
		m_Desc.BackBufferWidth = width;
		m_Desc.BackBufferHeight = height;
		if (width == 0 || height == 0)
		{
			return; // (minimized)
		}
		if (m_Device.CheckResult(m_Swapchain->ResizeBuffers(m_Desc.BackBufferCount, width, height, DXGI_FORMAT_UNKNOWN, m_Flags), "the swapchain's new size or number of back buffers"))
		{
			TakeBackBuffers();
		}
	}

	void D3D12Swapchain::SetVSync(bool enabled)
	{
		m_Desc.VSyncEnabled = enabled;
		m_AskedPresentMode.reset();
		m_PresentMode = ChoosePresentMode(m_PresentModes, enabled, m_AskedPresentMode);
	}

	void D3D12Swapchain::SetPresentMode(PresentMode mode)
	{
		m_AskedPresentMode = mode;
		m_PresentMode = ChoosePresentMode(m_PresentModes, m_Desc.VSyncEnabled, m_AskedPresentMode);
	}

	bool D3D12Swapchain::BeginFrame()
	{
		if (!m_BackBuffers.empty() && m_Desc.BackBufferCount != GetWantedBackBuffers(m_PresentMode))
		{
			Remake(m_Desc.BackBufferWidth, m_Desc.BackBufferHeight); // (VSync on or off since the last frame)
		}
		if (m_BackBuffers.empty())
		{
			return false;
		}
		m_Current = m_Swapchain->GetCurrentBackBufferIndex();
		m_FrameOpen = true;
		m_IsDrawn = false;
		return true;
	}

	void D3D12Swapchain::Present()
	{
		if (!m_FrameOpen)
		{
			return;
		}
		if (!m_IsDrawn)
		{
			// Nothing drew into the back buffer this frame, and what it holds is an old one's or nothing: cleared
			CommandListParameters params;
			params.DebugName = "Swapchain: an empty frame";
			CommandListHandle list = m_Device.CreateCommandList(params);
			list->Open();
			list->ClearTextureFloat(m_BackBuffers[m_Current].Get(), AllSubresources, Color(0.1f, 0.1f, 0.1f, 1.0f));
			list->Close();
			m_Device.ExecuteCommandList(list.Get());
		}
		m_FrameOpen = false;
		m_Device.CheckResult(m_Swapchain->Present(m_PresentMode == PresentMode::VSync ? 1 : 0, m_PresentMode == PresentMode::Immediate ? DXGI_PRESENT_ALLOW_TEARING : 0), "a present");
		m_Device.SignalPresent();
	}
}
