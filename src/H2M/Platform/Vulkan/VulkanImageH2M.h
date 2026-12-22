/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Renderer/Image.h"

#include "RHI/RHIResources.h"

#include "vulkan/vulkan.h"



namespace H2M
{

	// An image's description (format, size); the RHI texture that holds its pixels is its owner's (a framebuffer's
	// attachment, a texture's image), given with SetTexture
	class VulkanImage2D_H2M : public Image2D
	{
	public:
		VulkanImage2D_H2M(ImageSpecification specification);
		VulkanImage2D_H2M(ImageFormat format, uint32_t width, uint32_t height);
		virtual ~VulkanImage2D_H2M();

		virtual void Invalidate() override;
		virtual void Release() override;

		virtual uint32_t GetWidth() const override { return m_Width; }
		virtual uint32_t GetHeight() const override { return m_Height; }

		virtual ImageFormat GetFormat() const override { return m_Format; }
		virtual float GetAspectRatio() const override { return (float)m_Specification.Width / (float)m_Specification.Height; }

		virtual ByteBuffer GetBuffer() const override { return m_ImageData; }
		virtual ByteBuffer& GetBuffer() override { return m_ImageData; }

		virtual uint64_t GetHash() const override { return (uint64_t)m_Texture.Get(); }

		void SetTexture(RHI::TextureHandle texture) { m_Texture = texture; }
		RHI::Texture* GetTexture() const { return m_Texture.Get(); }

		VkImage GetVulkanImage() const;
		VkImageView GetLayerImageView(uint32_t layer) const;
		VkImageView GetMipImageView(uint32_t mip) const;

	private:
		ImageSpecification m_Specification;

		ImageFormat m_Format;
		uint32_t m_Width = 0, m_Height = 0;

		ByteBuffer m_ImageData;

		RHI::TextureHandle m_Texture;
	};

	namespace Utils {

		inline VkFormat VulkanImageFormat(ImageFormat format)
		{
			switch (format)
			{
			case ImageFormat::RGBA:    return VK_FORMAT_R8G8B8A8_UNORM;
			case ImageFormat::RGBA16F: return VK_FORMAT_R32G32B32A32_SFLOAT;
			case ImageFormat::RGBA32F: return VK_FORMAT_R32G32B32A32_SFLOAT;
			default: break;
			}
			Log::GetLogger()->error("VulkanImageFormat: HazelImageFormat not supported: '{0}'!", static_cast<int>(format));
			// HZ_CORE_ASSERT(false);
			return VK_FORMAT_UNDEFINED;
		}
	}
}
