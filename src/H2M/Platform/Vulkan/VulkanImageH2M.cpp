/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "VulkanImageH2M.h"

#include "RHI/Vulkan/VulkanRHI.h"


namespace H2M
{
	VulkanImage2D_H2M::VulkanImage2D_H2M(ImageSpecificationH2M specification)
		: m_Specification(specification)
	{
		MORAVA_CORE_VERIFY(m_Specification.Width > 0 && m_Specification.Height > 0);
	}

	VulkanImage2D_H2M::VulkanImage2D_H2M(ImageFormatH2M format, uint32_t width, uint32_t height)
		: m_Format(format), m_Width(width), m_Height(height)
	{
	}

	VulkanImage2D_H2M::~VulkanImage2D_H2M()
	{
	}

	void VulkanImage2D_H2M::Invalidate()
	{
	}

	void VulkanImage2D_H2M::Release()
	{
		m_Texture = nullptr; // (freed after the frames in flight)
	}

	VkImage VulkanImage2D_H2M::GetVulkanImage() const
	{
		return RHI::Vulkan::GetVkImage(m_Texture.Get());
	}

	VkImageView VulkanImage2D_H2M::GetLayerImageView(uint32_t layer) const
	{
		return RHI::Vulkan::GetVkImageView(m_Texture.Get(), RHI::TextureSubresourceRange(0, RHI::TextureSubresourceRange::AllMipLevels, layer, 1),
			RHI::TextureDimension::Texture2D);
	}

	VkImageView VulkanImage2D_H2M::GetMipImageView(uint32_t mip) const
	{
		return RHI::Vulkan::GetVkImageView(m_Texture.Get(), RHI::TextureSubresourceRange(mip, 1, 0, 1), RHI::TextureDimension::Texture2D);
	}

}
