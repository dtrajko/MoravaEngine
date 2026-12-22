#include "RHI/Vulkan/VulkanImGuiRenderer.h"
#include "RHI/Vulkan/VulkanDevice.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include "H2M/Platform/Vulkan/VulkanContextH2M.h"

#include "Core/Log.h"

#if !defined(IMGUI_IMPL_API)
	#define IMGUI_IMPL_API
#endif
#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_vulkan.h"

#include <GLFW/glfw3.h>

#include <algorithm>


namespace RHI::Vulkan
{
	static void CheckResult(VkResult result)
	{
		if (result != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: ImGui's Vulkan backend: VkResult {0}", (int)result);
		}
	}

	VulkanImGuiRenderer::~VulkanImGuiRenderer()
	{
		Shutdown();
	}

	bool VulkanImGuiRenderer::Init(void* window)
	{
		if (m_Initialized)
		{
			return true;
		}
		if (!ImGui::GetCurrentContext() || !window)
		{
			Log::GetLogger()->error("RHI Vulkan: ImGuiRenderer::Init without an ImGui context or a window");
			return false;
		}

		// The descriptor sets of ImGui's textures (its fonts', the images shown: ImGui_ImplVulkan_AddTexture) and of its own
		// samplers, freed one by one
		VkDescriptorPoolSize poolSizes[] = { { VK_DESCRIPTOR_TYPE_SAMPLER, 1000 }, { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1000 },
			{ VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1000 } };
		VkDescriptorPoolCreateInfo poolInfo = {};
		poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
		poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
		poolInfo.maxSets = 3000;
		poolInfo.poolSizeCount = (uint32_t)(sizeof(poolSizes) / sizeof(poolSizes[0]));
		poolInfo.pPoolSizes = poolSizes;
		if (vkCreateDescriptorPool(m_Device.GetVkDevice(), &poolInfo, nullptr, &m_DescriptorPool) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: ImGui's descriptor pool not made");
			return false;
		}

		if (ImGui::GetIO().BackendPlatformUserData == nullptr)
		{
			ImGui_ImplGlfw_InitForVulkan(static_cast<GLFWwindow*>(window), /*install_callbacks=*/true);
			m_PlatformOwned = true;
		}

		ImGui_ImplVulkan_InitInfo info = {};
		info.Instance = H2M::VulkanContextH2M::GetInstance();
		info.PhysicalDevice = m_Device.GetVkPhysicalDevice();
		info.Device = m_Device.GetVkDevice();
		info.QueueFamily = m_Device.GetGraphicsQueueFamily();
		info.Queue = m_Device.GetQueue();
		info.DescriptorPool = m_DescriptorPool;
		// ImGui draws in the window's back buffer, in the renderer's render pass there: its pipeline is made for a render
		// pass compatible with it (the back buffer's format, no depth)
		Swapchain* swapchain = m_Device.GetSwapchain();
		FramebufferInfo backBuffer;
		backBuffer.ColorFormats = { swapchain ? swapchain->GetDesc().BackBufferFormat : Format::RGBA8_UNORM };
		info.MinImageCount = 2;
		info.ImageCount = swapchain ? std::max(swapchain->GetBackBufferCount(), 2u) : 2u;
		info.CheckVkResultFn = CheckResult;
		info.PipelineInfoMain.RenderPass = GetCompatibleRenderPass(backBuffer);
		if (!ImGui_ImplVulkan_Init(&info))
		{
			Log::GetLogger()->error("RHI Vulkan: ImGui's Vulkan backend not initialized");
			return false;
		}

		SamplerDesc sampler;
		sampler.AddressU = sampler.AddressV = sampler.AddressW = SamplerAddressMode::Clamp;
		sampler.DebugName = "ImGui images";
		m_LinearClamp = m_Device.CreateSampler(sampler);
		m_Initialized = true;
		return true;
	}

	void VulkanImGuiRenderer::Shutdown()
	{
		if (!m_Initialized)
		{
			return;
		}
		// (Its descriptor sets and pipelines may be on the GPU: ImGui frees them at once)
		m_Device.WaitForIdle();
		if (ImGui::GetCurrentContext())
		{
			ForgetImages(true);
			ImGui_ImplVulkan_Shutdown();
			if (m_PlatformOwned)
			{
				ImGui_ImplGlfw_Shutdown();
			}
		}
		else
		{
			m_Images.clear(); // (the context went first: its backends with it; the pool frees the sets)
		}
		m_PlatformOwned = false;
		vkDestroyDescriptorPool(m_Device.GetVkDevice(), m_DescriptorPool, nullptr);
		m_DescriptorPool = VK_NULL_HANDLE;
		m_LinearClamp = nullptr;
		m_Initialized = false;
	}

	void VulkanImGuiRenderer::NewFrame()
	{
		if (!m_Initialized)
		{
			return;
		}
		m_Frame++;
		ForgetImages(false);
		ImGui_ImplVulkan_NewFrame();
		ImGui_ImplGlfw_NewFrame();
	}

	void VulkanImGuiRenderer::Render(CommandList* commandList)
	{
		ImDrawData* drawData = ImGui::GetDrawData();
		if (!m_Initialized || !commandList || !drawData)
		{
			return;
		}
		// Into the render pass the command list is in (ImGui sets its own pipeline, viewport, scissor and sets)
		ImGui_ImplVulkan_RenderDrawData(drawData, GetVkCommandBuffer(commandList));
		commandList->ClearState();
	}

	uint64_t VulkanImGuiRenderer::GetTextureId(Texture* texture, Sampler* sampler, uint32_t mipLevel, uint32_t arraySlice, ImGuiImageChannels channels)
	{
		if (!m_Initialized || !texture)
		{
			return 0;
		}
		const Key key = { texture, sampler, mipLevel, arraySlice, channels };
		auto found = m_Images.find(key);
		if (found == m_Images.end())
		{
			// A 2D view of the mip and the slice, in the layout of ShaderResource (a depth texture's: read only; its depth)
			const TextureDesc& desc = texture->GetDesc();
			const bool depth = GetFormatInfo(desc.Format).HasDepth;
			const ViewSwizzle swizzle = channels == ImGuiImageChannels::RedAsGray ? ViewSwizzle::RedAsGray :
				channels == ImGuiImageChannels::RGB ? ViewSwizzle::Opaque : ViewSwizzle::Identity;
			const VkImageView view = static_cast<VulkanTexture*>(texture)->GetView(TextureSubresourceRange(mipLevel, 1, arraySlice, 1), TextureDimension::Texture2D,
				Format::UNKNOWN, depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0, swizzle);
			const VkImageLayout layout = ConvertTextureState(ResourceStates::ShaderResource, desc.Format, desc.IsRenderTarget).Layout;
			Sampler* used = sampler ? sampler : m_LinearClamp.Get();
			const VkDescriptorSet set = view ? ImGui_ImplVulkan_AddTexture(GetVkSampler(used), view, layout) : VK_NULL_HANDLE;
			if (!set)
			{
				return 0;
			}
			Image image;
			image.TextureRef = texture;
			image.SamplerRef = sampler;
			image.Set = set;
			found = m_Images.emplace(key, std::move(image)).first;
		}
		found->second.LastFrame = m_Frame;
		return (uint64_t)(uintptr_t)found->second.Set;
	}

	void VulkanImGuiRenderer::ForgetImages(bool all)
	{
		// One not asked for in more frames than are in flight: no frame on the GPU draws it
		for (auto it = m_Images.begin(); it != m_Images.end();)
		{
			if (all || it->second.LastFrame + MaxFramesInFlight + 1 < m_Frame)
			{
				ImGui_ImplVulkan_RemoveTexture(it->second.Set);
				it = m_Images.erase(it);
			}
			else
			{
				++it;
			}
		}
	}
}

namespace RHI
{
	std::unique_ptr<ImGuiRenderer> CreateImGuiRenderer(Device* device)
	{
		if (!device || device->GetGraphicsAPI() != GraphicsAPI::VULKAN)
		{
			return nullptr;
		}
		return std::make_unique<Vulkan::VulkanImGuiRenderer>(*static_cast<Vulkan::VulkanDevice*>(device));
	}
}
