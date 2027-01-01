#include "RHI/Vulkan/VulkanSwapchain.h"
#include "RHI/Vulkan/VulkanDevice.h"
#include "RHI/Vulkan/VulkanSurface.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include "Platform/Vulkan/VulkanContext.h"
#include "Platform/Vulkan/VulkanFrameSync.h"

#include "Core/Log.h"

#include <algorithm>
#include <string>
#include <utility>


namespace RHI::Vulkan
{
	// A turned surface's quarter turns clockwise (upright, and the mirrored ones no screen has: 0)
	static uint32_t GetTurns(VkSurfaceTransformFlagBitsKHR transform)
	{
		return transform == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ? 1 : transform == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR ? 2 :
			transform == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR ? 3 : 0;
	}

	VulkanSwapchain::~VulkanSwapchain()
	{
		const VkDevice device = m_Device.GetVkDevice();
		vkDeviceWaitIdle(device);
		DestroyBackBuffers();
		if (m_Swapchain)
		{
			vkDestroySwapchainKHR(device, m_Swapchain, nullptr);
		}
		for (VkSemaphore semaphore : m_AcquireSemaphores)
		{
			vkDestroySemaphore(device, semaphore, nullptr);
		}
		for (VkSemaphore semaphore : m_RenderComplete)
		{
			vkDestroySemaphore(device, semaphore, nullptr);
		}
		if (m_Surface)
		{
			vkDestroySurfaceKHR(::VulkanContext::GetInstance(), m_Surface, nullptr);
		}
	}

	bool VulkanSwapchain::Create()
	{
		if (!CreateSurface())
		{
			return false;
		}
		// The semaphores: an acquire one per frame slot (they don't depend on the size)
		VkSemaphoreCreateInfo semaphoreInfo = {};
		semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		m_AcquireSemaphores.resize(::VulkanFrameSync::MaxFramesInFlight);
		for (VkSemaphore& semaphore : m_AcquireSemaphores)
		{
			vkCreateSemaphore(m_Device.GetVkDevice(), &semaphoreInfo, nullptr, &semaphore);
		}
		return CreateSwapchain();
	}

	bool VulkanSwapchain::CreateSurface()
	{
		const VkResult result = Vulkan::CreateSurface(::VulkanContext::GetInstance(), m_Window, &m_Surface);
		if (result != VK_SUCCESS)
		{
			m_Surface = VK_NULL_HANDLE;
			Log::GetLogger()->error("RHI Vulkan: the window's surface not made: VkResult {0}", (int)result);
			return false;
		}
		const VkPhysicalDevice physicalDevice = m_Device.GetVkPhysicalDevice();
		VkBool32 presents = VK_FALSE;
		vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, m_Device.GetQueueFamily(), m_Surface, &presents);
		if (!presents)
		{
			Log::GetLogger()->error("RHI Vulkan: the graphics queue can't present to the window");
			return false;
		}

		// The back buffers' format: 8 bits a channel, linear (the composite writes display colors): RGBA, else BGRA (MoltenVK
		// offers only that), else the first the surface has
		uint32_t count = 0;
		vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, m_Surface, &count, nullptr);
		std::vector<VkSurfaceFormatKHR> formats(count);
		vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, m_Surface, &count, formats.data());
		if (formats.empty())
		{
			Log::GetLogger()->error("RHI Vulkan: the window's surface has no formats");
			return false;
		}
		VkSurfaceFormatKHR chosen = formats[0];
		if (count == 1 && formats[0].format == VK_FORMAT_UNDEFINED)
		{
			chosen.format = VK_FORMAT_R8G8B8A8_UNORM;
		}
		else
		{
			for (VkFormat wanted : { VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM })
			{
				auto found = std::find_if(formats.begin(), formats.end(), [&](const VkSurfaceFormatKHR& f) { return f.format == wanted; });
				if (found != formats.end())
				{
					chosen = *found;
					break;
				}
			}
		}
		m_Format = chosen.format;
		m_ColorSpace = chosen.colorSpace;
		m_Desc.BackBufferFormat = ConvertFormat(m_Format);
		return true;
	}

	void VulkanSwapchain::ReleaseWindow()
	{
		if (!m_Surface)
		{
			return;
		}
		const VkDevice device = m_Device.GetVkDevice();
		vkDeviceWaitIdle(device);
		m_Device.WaitForIdle(); // (what the submissions held goes)
		DestroyBackBuffers();
		if (m_Swapchain)
		{
			vkDestroySwapchainKHR(device, m_Swapchain, nullptr);
			m_Swapchain = VK_NULL_HANDLE;
		}
		// (a presentation may never have taken its semaphore: another surface gets new ones)
		for (VkSemaphore semaphore : m_RenderComplete)
		{
			vkDestroySemaphore(device, semaphore, nullptr);
		}
		m_RenderComplete.clear();
		vkDestroySurfaceKHR(::VulkanContext::GetInstance(), m_Surface, nullptr);
		m_Surface = VK_NULL_HANDLE;
		m_FrameOpen = false;
		Log::GetLogger()->info("RHI Vulkan: the window's surface released");
	}

	bool VulkanSwapchain::SetWindow(void* window)
	{
		ReleaseWindow();
		m_Window = window;
		return m_Window && CreateSurface() && CreateSwapchain();
	}

	bool VulkanSwapchain::CreateSwapchain()
	{
		const VkDevice device = m_Device.GetVkDevice();
		const VkPhysicalDevice physicalDevice = m_Device.GetVkPhysicalDevice();
		VkSurfaceCapabilitiesKHR capabilities = {};
		if (!m_Surface || vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, m_Surface, &capabilities) != VK_SUCCESS)
		{
			return false; // (no window now, or it is going)
		}

		// The size: the surface's when it has one (else the one asked for)
		if (capabilities.currentExtent.width != UINT32_MAX)
		{
			m_Desc.BackBufferWidth = capabilities.currentExtent.width;
			m_Desc.BackBufferHeight = capabilities.currentExtent.height;
		}
		if (m_Desc.BackBufferWidth == 0 || m_Desc.BackBufferHeight == 0)
		{
			return false; // (minimized: made when the window is back)
		}

		// The present modes this window has, and the one to use (see ChoosePresentMode)
		static constexpr std::pair<PresentMode, VkPresentModeKHR> Modes[] = { { PresentMode::VSync, VK_PRESENT_MODE_FIFO_KHR },
			{ PresentMode::VSyncRelaxed, VK_PRESENT_MODE_FIFO_RELAXED_KHR }, { PresentMode::Mailbox, VK_PRESENT_MODE_MAILBOX_KHR },
			{ PresentMode::Immediate, VK_PRESENT_MODE_IMMEDIATE_KHR } };
		uint32_t modeCount = 0;
		vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, m_Surface, &modeCount, nullptr);
		std::vector<VkPresentModeKHR> modes(modeCount);
		vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, m_Surface, &modeCount, modes.data());
		m_PresentModes.clear();
		for (const auto& [mode, vkMode] : Modes)
		{
			if (std::find(modes.begin(), modes.end(), vkMode) != modes.end())
			{
				m_PresentModes.push_back(mode);
			}
		}
		m_PresentMode = ChoosePresentMode(m_PresentModes, m_Desc.VSyncEnabled, m_AskedPresentMode);
		const VkPresentModeKHR mode = Modes[(size_t)m_PresentMode].second;

		// One more than the system needs, so the GPU always has one to draw into. Android's own minimum (7 on a Redmi Note 13 Pro) has the
		// spare ones in it
		uint32_t imageCount = capabilities.minImageCount + (capabilities.minImageCount < 4 ? 1 : 0);
		if (capabilities.maxImageCount > 0)
		{
			imageCount = std::min(imageCount, capabilities.maxImageCount);
		}
		VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
		for (VkCompositeAlphaFlagBitsKHR flag : { VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
			VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR })
		{
			if (capabilities.supportedCompositeAlpha & flag)
			{
				compositeAlpha = flag;
				break;
			}
		}

		// Turned (a phone on its side): the picture is drawn turned into images of the panel's own shape, where the one who draws
		// can do that. Else the system turns it in every frame
		m_QuarterTurns = m_Desc.PreRotation ? GetTurns(capabilities.currentTransform) : 0;
		m_Transform = m_QuarterTurns > 0 ? capabilities.currentTransform :
			(capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : capabilities.currentTransform;
		VkExtent2D extent = { m_Desc.BackBufferWidth, m_Desc.BackBufferHeight };
		if (m_QuarterTurns % 2 == 1)
		{
			std::swap(extent.width, extent.height);
		}

		VkSwapchainCreateInfoKHR info = {};
		info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
		info.surface = m_Surface;
		info.minImageCount = imageCount;
		info.imageFormat = m_Format;
		info.imageColorSpace = m_ColorSpace;
		info.imageExtent = extent;
		info.imageArrayLayers = 1;
		// Drawn into, and copied to and from where the surface allows (as every RHI texture can be)
		info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
			(capabilities.supportedUsageFlags & (VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT));
		info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
		info.preTransform = m_Transform;
		info.compositeAlpha = compositeAlpha;
		info.presentMode = mode;
		info.clipped = VK_TRUE;
		info.oldSwapchain = m_Swapchain;
		VkSwapchainKHR swapchain = VK_NULL_HANDLE;
		const VkResult result = vkCreateSwapchainKHR(device, &info, nullptr, &swapchain);
		if (m_Swapchain)
		{
			vkDestroySwapchainKHR(device, m_Swapchain, nullptr);
		}
		m_Swapchain = swapchain;
		if (result != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: the swapchain ({0} x {1}) not made: VkResult {2}", m_Desc.BackBufferWidth, m_Desc.BackBufferHeight, (int)result);
			m_Swapchain = VK_NULL_HANDLE;
			return false;
		}

		// The back buffers: RHI textures of its images, in the state the presentation leaves them in between frames
		uint32_t count = 0;
		vkGetSwapchainImagesKHR(device, m_Swapchain, &count, nullptr);
		std::vector<VkImage> images(count);
		vkGetSwapchainImagesKHR(device, m_Swapchain, &count, images.data());
		m_BackBuffers.clear();
		for (uint32_t i = 0; i < count; i++)
		{
			TextureDesc desc;
			desc.Width = extent.width;
			desc.Height = extent.height;
			desc.Format = m_Desc.BackBufferFormat;
			desc.IsRenderTarget = true;
			desc.IsShaderResource = false;
			desc.InitialState = ResourceStates::Present;
			desc.KeepInitialState = true;
			desc.DebugName = "Back buffer " + std::to_string(i);
			VulkanTexture* texture = new VulkanTexture(desc);
			texture->CreateForImage(device, images[i]);
			texture->SetInInitialState(); // (its first use clears it: its contents and layout before don't matter)
			m_BackBuffers.push_back(TextureHandle(texture));
		}
		m_Desc.BackBufferCount = count;

		// A render complete semaphore per image: a presentation may wait on it until the image is acquired again
		VkSemaphoreCreateInfo semaphoreInfo = {};
		semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		while (m_RenderComplete.size() < count)
		{
			vkCreateSemaphore(device, &semaphoreInfo, nullptr, &m_RenderComplete.emplace_back());
		}
		Log::GetLogger()->info("RHI Vulkan: swapchain {0} x {1}, {2} images (at least {5}), {3}{4}", m_Desc.BackBufferWidth, m_Desc.BackBufferHeight, count,
			mode == VK_PRESENT_MODE_FIFO_KHR ? "VSync" : mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR ? "VSync relaxed" : mode == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" : "immediate",
			m_QuarterTurns > 0 ? ", drawn turned by " + std::to_string(m_QuarterTurns * 90) + " degrees" : std::string(), capabilities.minImageCount);
		return true;
	}

	bool VulkanSwapchain::HasOtherShape() const
	{
		VkSurfaceCapabilitiesKHR capabilities = {};
		return vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_Device.GetVkPhysicalDevice(), m_Surface, &capabilities) != VK_SUCCESS ||
			capabilities.currentExtent.width != m_Desc.BackBufferWidth || capabilities.currentExtent.height != m_Desc.BackBufferHeight ||
			(m_Desc.PreRotation && GetTurns(capabilities.currentTransform) != m_QuarterTurns);
	}

	void VulkanSwapchain::DestroyBackBuffers()
	{
		// The GPU is idle: their views and framebuffers go now (before the swapchain's images do); the textures follow
		// their last references
		for (TextureHandle& texture : m_BackBuffers)
		{
			static_cast<VulkanTexture*>(texture.Get())->DestroyNative();
		}
		m_BackBuffers.clear();
	}

	void VulkanSwapchain::ResizeSwapchain(uint32_t width, uint32_t height)
	{
		vkDeviceWaitIdle(m_Device.GetVkDevice());
		m_Device.WaitForIdle(); // (what the submissions held goes)
		DestroyBackBuffers();
		m_Desc.BackBufferWidth = width;
		m_Desc.BackBufferHeight = height;
		CreateSwapchain();
	}

	void VulkanSwapchain::SetVSync(bool enabled)
	{
		if (enabled == m_Desc.VSyncEnabled && !m_AskedPresentMode)
		{
			return;
		}
		m_Desc.VSyncEnabled = enabled;
		m_AskedPresentMode.reset();
		if (m_Swapchain)
		{
			ResizeSwapchain(m_Desc.BackBufferWidth, m_Desc.BackBufferHeight);
		}
	}

	void VulkanSwapchain::SetPresentMode(PresentMode mode)
	{
		if (m_AskedPresentMode == mode)
		{
			return;
		}
		m_AskedPresentMode = mode;
		if (m_Swapchain && mode != m_PresentMode)
		{
			ResizeSwapchain(m_Desc.BackBufferWidth, m_Desc.BackBufferHeight);
		}
	}

	bool VulkanSwapchain::BeginFrame()
	{
		if (!m_Swapchain && !CreateSwapchain())
		{
			m_FrameOpen = false;
			return false;
		}
		// The frame slot's semaphore is free: the slot's last frame was waited for before this frame's slot came round
		VkSemaphore acquire = m_AcquireSemaphores[m_Device.GetFrameIndex() % m_AcquireSemaphores.size()];
		VkResult result = vkAcquireNextImageKHR(m_Device.GetVkDevice(), m_Swapchain, UINT64_MAX, acquire, VK_NULL_HANDLE, &m_Image);
		// The window changed size before its resize event arrived (X11 and Wayland do this while an edge is dragged): made
		// again at the surface's size, and acquired again. Suboptimal still gives an image (Present makes it again after)
		if (result == VK_ERROR_OUT_OF_DATE_KHR)
		{
			ResizeSwapchain(m_Desc.BackBufferWidth, m_Desc.BackBufferHeight);
			if (!m_Swapchain)
			{
				return false;
			}
			result = vkAcquireNextImageKHR(m_Device.GetVkDevice(), m_Swapchain, UINT64_MAX, acquire, VK_NULL_HANDLE, &m_Image);
		}
		if (result == VK_ERROR_SURFACE_LOST_KHR)
		{
			// The window system took the surface away: a new one of the same window, drawn into from the next frame
			Log::GetLogger()->warn("RHI Vulkan: the window's surface was lost");
			SetWindow(m_Window);
			return false;
		}
		if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
		{
			Log::GetLogger()->error("RHI Vulkan: no image acquired: VkResult {0}", (int)result);
			return false;
		}
		m_FrameOpen = true;
		m_AcquirePending = true;
		return true;
	}

	VkSemaphore VulkanSwapchain::TakeAcquireWait(const HeldResources& held)
	{
		if (!m_FrameOpen || !m_AcquirePending || m_Image >= m_BackBuffers.size())
		{
			return VK_NULL_HANDLE;
		}
		Resource* backBuffer = m_BackBuffers[m_Image].Get();
		const bool uses = std::any_of(held.References.begin(), held.References.end(), [&](const ResourceHandle& r) { return r.Get() == backBuffer; });
		if (!uses)
		{
			return VK_NULL_HANDLE;
		}
		m_AcquirePending = false;
		return m_AcquireSemaphores[m_Device.GetFrameIndex() % m_AcquireSemaphores.size()];
	}

	void VulkanSwapchain::Present()
	{
		if (!m_FrameOpen)
		{
			return;
		}
		if (m_AcquirePending)
		{
			// Nothing drew into the back buffer this frame: cleared, so the acquired image goes back in a defined state
			CommandListParameters params;
			params.DebugName = "Swapchain: an empty frame";
			CommandListHandle list = m_Device.CreateCommandList(params);
			list->Open();
			list->ClearTextureFloat(m_BackBuffers[m_Image].Get(), AllSubresources, Color(0.1f, 0.1f, 0.1f, 1.0f));
			list->Close();
			m_Device.ExecuteCommandList(list.Get());
		}
		m_FrameOpen = false;

		// The frame done with the image (after everything submitted so far), then the image to the screen
		VkSemaphore renderComplete = m_RenderComplete[m_Image];
		m_Device.SubmitFrameEnd(renderComplete);
		VkPresentInfoKHR info = {};
		info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		info.waitSemaphoreCount = 1;
		info.pWaitSemaphores = &renderComplete;
		info.swapchainCount = 1;
		info.pSwapchains = &m_Swapchain;
		info.pImageIndices = &m_Image;
		const VkResult result = vkQueuePresentKHR(m_Device.GetQueue(), &info);
		// Suboptimal: made again only for another size, or for a phone turned another way (from one side to the other the size stays).
		// Android says so in every frame in which the system has to turn the picture
		if (result == VK_ERROR_OUT_OF_DATE_KHR || (result == VK_SUBOPTIMAL_KHR && HasOtherShape()))
		{
			ResizeSwapchain(m_Desc.BackBufferWidth, m_Desc.BackBufferHeight);
		}
		else if (result == VK_ERROR_SURFACE_LOST_KHR)
		{
			Log::GetLogger()->warn("RHI Vulkan: the window's surface was lost");
			SetWindow(m_Window);
		}
		else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
		{
			Log::GetLogger()->error("RHI Vulkan: present failed: VkResult {0}", (int)result);
			VulkanDevice::ReportIfLost(result, "Vulkan, a present");
		}
	}
}
