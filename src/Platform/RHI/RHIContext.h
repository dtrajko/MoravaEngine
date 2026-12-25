#pragma once

#include "Renderer/Resources/RendererContext.h"

#include "RHI/RHIDevice.h"

struct ApplicationCommandLine;


/**
 * The window's rendering context on the RHI: it makes the RHI's device for the window, with its swapchain, and drives the
 * swapchain's frames. As it is for a backend that needs nothing else (WebGPU); Vulkan's (VulkanContext) makes the instance and
 * the Vulkan device first.
 */
class RHIContext : public RendererContext
{
public:
	explicit RHIContext(Window* window) : m_Window(window) {}
	~RHIContext() override;

	void Init() override;
	void BeginFrame() override;
	void SwapBuffers() override;
	void OnResize(uint32_t width, uint32_t height) override;

	// The graphics API the window's device is made for: --rhi and --webgpu-api, before the window. False: one this build
	// doesn't have (logged)
	static bool SelectGraphicsAPI(const ApplicationCommandLine& commandLine);
	static RHI::GraphicsAPI GetGraphicsAPI();

	// Called when no device can be made, before the application ends: the player tells whoever started the game
	static void SetNoDeviceHandler(void (*handler)());

protected:
	// The RHI's device for the window. None on this machine: the application ends with a message, nothing can be drawn
	void CreateDevice();

	Window* m_Window;

private:
	// The window's new size (OnResize), taken over in BeginFrame
	bool m_ResizePending = false;
	uint32_t m_PendingWidth = 0, m_PendingHeight = 0;
};
