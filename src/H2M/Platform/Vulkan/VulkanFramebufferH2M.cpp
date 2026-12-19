/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "VulkanFramebufferH2M.h"

#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Platform/Vulkan/VulkanSwapChainH2M.h"
#include "H2M/Platform/Vulkan/VulkanImageH2M.h"
#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#include "RHI/RHIDevice.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include "Core/Application.h"


namespace H2M
{

	VulkanFramebufferH2M::VulkanFramebufferH2M(const FramebufferSpecificationH2M& spec)
		: m_Specification(spec)
	{
		if (spec.Width == 0 || spec.Height == 0)
		{
			m_Width = Application::Get()->GetWindow()->GetWidth();
			m_Height = Application::Get()->GetWindow()->GetHeight();
		}
		else
		{
			m_Width = spec.Width;
			m_Height = spec.Height;
		}

		// Create attachment descriptors immediately
		m_Attachments.emplace_back(Image2D_H2M::Create(ImageFormatH2M::RGBA32F, m_Width, m_Height));
		m_Attachments.emplace_back(Image2D_H2M::Create(ImageFormatH2M::Depth, m_Width, m_Height));

		Resize((uint32_t)(m_Width * spec.Scale), (uint32_t)(m_Height * spec.Scale), true);
		// ResizeEnvMapVulkan((uint32_t)(m_Width * spec.Scale), (uint32_t)(m_Height * spec.Scale), true);
	}

	void VulkanFramebufferH2M::ResizeEnvMapVulkan(uint32_t width, uint32_t height, bool forceRecreate)
	{
		if (!forceRecreate && (m_Width == width && m_Height == height))
			return;

		m_Width = width * m_Specification.Scale;
		m_Height = height * m_Specification.Scale;
		if (!m_Specification.SwapChainTarget)
		{
			Invalidate();
		}
		else
		{
			VulkanSwapChainH2M& swapChain = Application::Get()->GetWindow()->GetSwapChain();
			m_RenderPass = swapChain.GetRenderPass();

			m_ClearValues.clear();
			m_ClearValues.emplace_back().color = { 0.0f, 0.0f, 0.0f, 1.0f };
		}

		for (auto& callback : m_ResizeCallbacks)
		{
			callback(this);
		}
	}

	// Color attachment format from the specification (first non-depth attachment). Scene framebuffers use a float
	// format so HDR values above 1.0 survive until exposure/tonemapping; specs without a color format stay 8-bit.
	static VkFormat GetColorAttachmentFormat(const FramebufferSpecificationH2M& spec)
	{
		ImageFormatH2M format = ImageFormatH2M::RGBA;
		for (const auto& attachment : spec.Attachments.Attachments)
		{
			if (attachment.Format != ImageFormatH2M::None && !Utils::IsDepthFormat(attachment.Format))
			{
				format = attachment.Format;
				break;
			}
		}

		switch (format)
		{
			case ImageFormatH2M::RGBA16F:
				return VK_FORMAT_R16G16B16A16_SFLOAT;
			case ImageFormatH2M::RGBA32F:
			{
				// The pipelines blend into the color attachment and the composite pass samples it with linear filtering:
				// guaranteed for 16-bit float, optional for 32-bit float
				VkFormatProperties properties;
				vkGetPhysicalDeviceFormatProperties(VulkanContextH2M::GetCurrentDevice()->GetPhysicalDevice()->GetVulkanPhysicalDevice(),
					VK_FORMAT_R32G32B32A32_SFLOAT, &properties);
				const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
				return (properties.optimalTilingFeatures & required) == required ? VK_FORMAT_R32G32B32A32_SFLOAT : VK_FORMAT_R16G16B16A16_SFLOAT;
			}
			default:
				return VK_FORMAT_R8G8B8A8_UNORM;
		}
	}

	void VulkanFramebufferH2M::Resize(uint32_t width, uint32_t height, bool forceRecreate)
	{
		// A zero-sized image is invalid (and allocating 0 bytes fails), e.g. when the viewport panel is collapsed
		if (width == 0 || height == 0)
		{
			return;
		}
		if (!forceRecreate && m_Framebuffer && width == m_Width && height == m_Height)
		{
			return;
		}

		m_Width = width;
		m_Height = height;

		if (!m_Specification.SwapChainTarget)
		{
			// RefH2M<VulkanFramebuffer> instance = this;
			// RendererH2M::Submit([instance, width, height]() mutable
			// {
			// });
			{
				auto device = VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();

				// Release everything the previous size created (previously only the VkFramebuffer was destroyed, so every
				// resize leaked the images, their memory, views, sampler and render pass until the GPU ran out of memory)
				if (m_Framebuffer) {
					// Frames in flight may still use the old attachments
					vkDeviceWaitIdle(device);

					vkDestroyFramebuffer(device, m_Framebuffer, nullptr);
					m_Framebuffer = nullptr;

					// (the attachments' RHI textures, and their views, are freed after the frames in flight)
					m_ColorTexture = nullptr;
					m_DepthTexture = nullptr;

					vkDestroyRenderPass(device, m_RenderPass, nullptr);
					m_RenderPass = nullptr;

					if (m_ContinueFramebuffer)
					{
						vkDestroyFramebuffer(device, m_ContinueFramebuffer, nullptr);
						m_ContinueFramebuffer = nullptr;
					}
					if (m_ContinueRenderPass)
					{
						vkDestroyRenderPass(device, m_ContinueRenderPass, nullptr);
						m_ContinueRenderPass = nullptr;
					}
				}

				std::array<VkAttachmentDescription, 2> attachmentDescriptions;

				// COLOR ATTACHMENT
				{
					// Previously always VK_FORMAT_R8G8B8A8_UNORM, whatever the specification asked for
					const VkFormat COLOR_BUFFER_FORMAT = GetColorAttachmentFormat(m_Specification);
					m_ColorFormat = COLOR_BUFFER_FORMAT;

					// Sampled (the composite pass reads it), and copied from (every RHI texture can be)
					RHI::TextureDesc colorDesc;
					colorDesc.Width = width;
					colorDesc.Height = height;
					colorDesc.Format = RHI::Vulkan::ConvertFormat(COLOR_BUFFER_FORMAT);
					colorDesc.IsRenderTarget = true;
					colorDesc.DebugName = "Framebuffer color";
					m_ColorTexture = RHI::GetDevice()->CreateTexture(colorDesc);
					m_Attachments[0].As<VulkanImage2D_H2M>()->SetTexture(m_ColorTexture);

					// Create sampler to sample from the attachment in the fragment shader
					RHI::SamplerDesc samplerDesc;
					samplerDesc.MaxLod = 1.0f;
					samplerDesc.BorderColor = RHI::Color(1.0f, 1.0f, 1.0f, 1.0f);
					samplerDesc.DebugName = "Framebuffer color";
					m_ColorAttachmentSampler = VulkanShaderH2M::GetSampler(samplerDesc); // shared: not destroyed here

					attachmentDescriptions[0].flags = 0;
					attachmentDescriptions[0].format = COLOR_BUFFER_FORMAT;
					attachmentDescriptions[0].samples = VK_SAMPLE_COUNT_1_BIT;
					attachmentDescriptions[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
					attachmentDescriptions[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
					attachmentDescriptions[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
					attachmentDescriptions[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
					attachmentDescriptions[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
					attachmentDescriptions[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				}

				// DEPTH ATTACHMENT
				{
					VkFormat depthFormat = VulkanContextH2M::GetCurrentDevice()->GetPhysicalDevice()->GetDepthFormat();
					m_DepthFormat = depthFormat;

					// Copied between render passes and sampled after them (Specification.CopySource:
					// EnvMapVulkanGBuffer::MakeDepthReadable); the view of an attachment covers depth and stencil
					RHI::TextureDesc depthDesc;
					depthDesc.Width = width;
					depthDesc.Height = height;
					depthDesc.Format = RHI::Vulkan::ConvertFormat(depthFormat);
					depthDesc.IsRenderTarget = true;
					depthDesc.IsShaderResource = m_Specification.CopySource;
					depthDesc.DebugName = "Framebuffer depth";
					m_DepthTexture = RHI::GetDevice()->CreateTexture(depthDesc);
					m_Attachments[1].As<VulkanImage2D_H2M>()->SetTexture(m_DepthTexture);

					// Depth attachment
					attachmentDescriptions[1].flags = 0;
					attachmentDescriptions[1].format = depthFormat;
					attachmentDescriptions[1].samples = VK_SAMPLE_COUNT_1_BIT;
					// Specification.LoadDepth: written by a prepass earlier in the frame, which leaves it in the attachment layout
					attachmentDescriptions[1].loadOp = m_Specification.LoadDepth ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
					// Kept when it is copied from (or drawn into again by the continue render pass)
					attachmentDescriptions[1].storeOp = m_Specification.CopySource ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
					attachmentDescriptions[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
					attachmentDescriptions[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
					attachmentDescriptions[1].initialLayout = m_Specification.LoadDepth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
					attachmentDescriptions[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
				}

				VkAttachmentReference colorReference = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
				VkAttachmentReference depthReference = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };

				VkSubpassDescription subpassDescription = {};
				subpassDescription.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
				subpassDescription.colorAttachmentCount = 1;
				subpassDescription.pColorAttachments = &colorReference;
				subpassDescription.pDepthStencilAttachment = &depthReference;

				// Use subpass dependencies for layout transitions
				std::array<VkSubpassDependency, 2> dependencies;

				dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
				dependencies[0].dstSubpass = 0;
				dependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
				dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
				dependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
				dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
				dependencies[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

				dependencies[1].srcSubpass = 0;
				dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
				dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
				dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
				dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
				dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
				dependencies[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

				// Create the actual renderpass
				VkRenderPassCreateInfo renderPassInfo = {};
				renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
				renderPassInfo.attachmentCount = static_cast<uint32_t>(attachmentDescriptions.size());
				renderPassInfo.pAttachments = attachmentDescriptions.data();
				renderPassInfo.subpassCount = 1;
				renderPassInfo.pSubpasses = &subpassDescription;
				renderPassInfo.dependencyCount = static_cast<uint32_t>(dependencies.size());
				renderPassInfo.pDependencies = dependencies.data();

				VK_CHECK_RESULT_H2M(vkCreateRenderPass(device, &renderPassInfo, nullptr, &m_RenderPass));

				VkImageView attachments[2];
				attachments[0] = RHI::Vulkan::GetVkImageView(m_ColorTexture.Get());
				attachments[1] = RHI::Vulkan::GetVkImageView(m_DepthTexture.Get());

				VkFramebufferCreateInfo framebufferCreateInfo = {};
				framebufferCreateInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
				framebufferCreateInfo.renderPass = m_RenderPass;
				framebufferCreateInfo.attachmentCount = 2;
				framebufferCreateInfo.pAttachments = attachments;
				framebufferCreateInfo.width = width;
				framebufferCreateInfo.height = height;
				framebufferCreateInfo.layers = 1;

				VK_CHECK_RESULT_H2M(vkCreateFramebuffer(device, &framebufferCreateInfo, nullptr, &m_Framebuffer));

				// The continue render pass: the same attachments, loaded instead of cleared (compatible with m_RenderPass)
				if (m_Specification.CopySource)
				{
					std::array<VkAttachmentDescription, 2> continueAttachments = attachmentDescriptions;
					continueAttachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
					continueAttachments[0].initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
					continueAttachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
					continueAttachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

					VkRenderPassCreateInfo continueRenderPassInfo = renderPassInfo;
					continueRenderPassInfo.pAttachments = continueAttachments.data();
					VK_CHECK_RESULT_H2M(vkCreateRenderPass(device, &continueRenderPassInfo, nullptr, &m_ContinueRenderPass));

					VkFramebufferCreateInfo continueFramebufferInfo = framebufferCreateInfo;
					continueFramebufferInfo.renderPass = m_ContinueRenderPass;
					VK_CHECK_RESULT_H2M(vkCreateFramebuffer(device, &continueFramebufferInfo, nullptr, &m_ContinueFramebuffer));
				}

				// Fill a descriptor for later use in a descriptor set
				m_DescriptorImageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				m_DescriptorImageInfo.imageView = attachments[0];
				m_DescriptorImageInfo.sampler = m_ColorAttachmentSampler;
			}
		}
		else
		{
			VulkanSwapChainH2M& swapChain = Application::Get()->GetWindow()->GetSwapChain();
			m_RenderPass = swapChain.GetRenderPass();
		}

		for (auto& callback : m_ResizeCallbacks)
		{
			callback(this);
		}
	}

	VkImage VulkanFramebufferH2M::GetColorVulkanImage() const
	{
		return RHI::Vulkan::GetVkImage(m_ColorTexture.Get());
	}

	VkImage VulkanFramebufferH2M::GetDepthVulkanImage() const
	{
		return RHI::Vulkan::GetVkImage(m_DepthTexture.Get());
	}

	int VulkanFramebufferH2M::ReadPixel(uint32_t attachmentIndex, int x, int y)
	{
		return 0;
	}

	void VulkanFramebufferH2M::AddResizeCallback(const std::function<void(RefH2M<FramebufferH2M>)>& func)
	{
		m_ResizeCallbacks.push_back(func);
	}

	void VulkanFramebufferH2M::Invalidate()
	{
	}

	void VulkanFramebufferH2M::RT_Invalidate()
	{
	}
}
