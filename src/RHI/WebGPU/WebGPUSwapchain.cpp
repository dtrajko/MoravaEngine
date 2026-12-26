#include "RHI/WebGPU/WebGPUSwapchain.h"
#include "RHI/WebGPU/WebGPUDevice.h"

#include "Core/Log.h"

#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>


namespace RHI::WebGPU
{
	static wgpu::PresentMode ConvertPresentMode(PresentMode mode)
	{
		switch (mode)
		{
			case PresentMode::VSyncRelaxed: return wgpu::PresentMode::FifoRelaxed;
			case PresentMode::Mailbox:      return wgpu::PresentMode::Mailbox;
			case PresentMode::Immediate:    return wgpu::PresentMode::Immediate;
			default:                        return wgpu::PresentMode::Fifo;
		}
	}

	WebGPUSwapchain::~WebGPUSwapchain()
	{
		m_BackBuffer = nullptr;
		if (m_Configured)
		{
			m_Surface.Unconfigure();
		}
	}

	bool WebGPUSwapchain::CreateSurface(const wgpu::Instance& instance, void* window)
	{
		// (Windows only so far, as the backend's build: cmake/WebGPU.cmake)
		wgpu::SurfaceSourceWindowsHWND source = {};
		source.hinstance = GetModuleHandleW(nullptr);
		source.hwnd = glfwGetWin32Window((GLFWwindow*)window);
		wgpu::SurfaceDescriptor desc = {};
		desc.nextInChain = &source;
		desc.label = "the window";
		m_Surface = source.hwnd ? instance.CreateSurface(&desc) : nullptr;
		if (!m_Surface)
		{
			Log::GetLogger()->error("RHI WebGPU: the window's surface not made");
		}
		return (bool)m_Surface;
	}

	bool WebGPUSwapchain::Create(const wgpu::Adapter& adapter)
	{
		wgpu::SurfaceCapabilities capabilities;
		if (m_Surface.GetCapabilities(adapter, &capabilities) != wgpu::Status::Success || capabilities.formatCount == 0)
		{
			Log::GetLogger()->error("RHI WebGPU: the GPU can't present to the window");
			return false;
		}
		// Not an sRGB format: the engine's last shader writes display colors (ViewportComposite.glsl)
		m_Desc.BackBufferFormat = Format::UNKNOWN;
		for (Format format : { Format::BGRA8_UNORM, Format::RGBA8_UNORM })
		{
			const auto end = capabilities.formats + capabilities.formatCount;
			if (m_Desc.BackBufferFormat == Format::UNKNOWN && std::find(capabilities.formats, end, ConvertFormat(format)) != end)
			{
				m_Desc.BackBufferFormat = format;
			}
		}
		if (m_Desc.BackBufferFormat == Format::UNKNOWN)
		{
			Log::GetLogger()->error("RHI WebGPU: the window's surface has no 8-bit format");
			return false;
		}
		m_Desc.BackBufferCount = 1;
		// (screenshots copy from the back buffer, where the surface allows it)
		m_Usage = wgpu::TextureUsage::RenderAttachment | (capabilities.usages & wgpu::TextureUsage::CopySrc);
		const wgpu::PresentMode* const modes = capabilities.presentModes;
		for (const PresentMode mode : { PresentMode::VSync, PresentMode::VSyncRelaxed, PresentMode::Mailbox, PresentMode::Immediate })
		{
			if (std::find(modes, modes + capabilities.presentModeCount, ConvertPresentMode(mode)) != modes + capabilities.presentModeCount)
			{
				m_PresentModes.push_back(mode);
			}
		}
		return m_Device.Checked([&] { Configure(); });
	}

	void WebGPUSwapchain::Configure()
	{
		if (m_Desc.BackBufferWidth == 0 || m_Desc.BackBufferHeight == 0)
		{
			return;   // (minimized)
		}
		wgpu::SurfaceConfiguration config = {};
		config.device = m_Device.Get();
		config.format = ConvertFormat(m_Desc.BackBufferFormat);
		config.usage = m_Usage;
		config.width = m_Desc.BackBufferWidth;
		config.height = m_Desc.BackBufferHeight;
		m_PresentMode = ChoosePresentMode(m_PresentModes, m_Desc.VSyncEnabled, m_AskedPresentMode);
		config.presentMode = ConvertPresentMode(m_PresentMode);
		m_Surface.Configure(&config);
		m_Configured = true;
	}

	void WebGPUSwapchain::ResizeSwapchain(uint32_t width, uint32_t height)
	{
		if (width != m_Desc.BackBufferWidth || height != m_Desc.BackBufferHeight)
		{
			m_Desc.BackBufferWidth = width;
			m_Desc.BackBufferHeight = height;
			m_Configured = false;   // (an open frame is still presented at its size)
		}
	}

	void WebGPUSwapchain::SetVSync(bool enabled)
	{
		if (enabled != m_Desc.VSyncEnabled || m_AskedPresentMode)
		{
			m_Desc.VSyncEnabled = enabled;
			m_AskedPresentMode.reset();
			m_Configured = false;
		}
	}

	void WebGPUSwapchain::SetPresentMode(PresentMode mode)
	{
		if (m_AskedPresentMode != mode)
		{
			m_AskedPresentMode = mode;
			m_Configured = false;
		}
	}

	bool WebGPUSwapchain::BeginFrame()
	{
		m_BackBuffer = nullptr;
		if (m_Desc.BackBufferWidth == 0 || m_Desc.BackBufferHeight == 0)
		{
			return false;
		}
		// Out of date (a resize the window hasn't told yet, a display change): once more, configured again
		for (int attempt = 0; attempt < 2; attempt++)
		{
			if (!m_Configured)
			{
				Configure();
			}
			wgpu::SurfaceTexture current;
			m_Surface.GetCurrentTexture(&current);
			if (current.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal || current.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal)
			{
				TextureDesc desc;
				desc.Width = current.texture.GetWidth();
				desc.Height = current.texture.GetHeight();
				desc.Format = m_Desc.BackBufferFormat;
				desc.IsShaderResource = false;
				desc.IsRenderTarget = true;
				desc.InitialState = ResourceStates::Present;
				desc.DebugName = "back buffer";
				WebGPUTexture* texture = new WebGPUTexture(desc);
				texture->Adopt(current.texture, m_Usage);
				m_BackBuffer = texture;
				// (suboptimal: this frame is good, the next one gets a surface that fits)
				m_Configured = current.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal;
				return true;
			}
			m_Configured = false;
			if (current.status == wgpu::SurfaceGetCurrentTextureStatus::Error || current.status == wgpu::SurfaceGetCurrentTextureStatus::Lost)
			{
				Log::GetLogger()->error("RHI WebGPU: no back buffer: status {0}", (int)current.status);
				return false;
			}
		}
		return false;
	}

	void WebGPUSwapchain::Present()
	{
		if (m_BackBuffer)
		{
			m_Surface.Present();
			m_BackBuffer = nullptr;
		}
	}
}
