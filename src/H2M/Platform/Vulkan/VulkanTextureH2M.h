/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Renderer/TextureH2M.h"
#include "VulkanH2M.h"
#include "VulkanImageH2M.h"

#include "RHI/RHIResources.h"


namespace TextureCook { struct CookedTexture; }

namespace H2M
{

	class VulkanTexture2D_H2M : public Texture2D_H2M
	{
	public:
		VulkanTexture2D_H2M(const std::string& path, bool srgb = false, TextureWrapH2M wrap = TextureWrapH2M::Clamp);
		VulkanTexture2D_H2M(ImageFormatH2M format, uint32_t width, uint32_t height, const void* data, TextureWrapH2M wrap = TextureWrapH2M::Clamp);
		VulkanTexture2D_H2M(ImageFormatH2M format, uint32_t width, uint32_t height, TextureWrapH2M wrap = TextureWrapH2M::Clamp);
		VulkanTexture2D_H2M(const std::string& path, TexturePropertiesH2M properties = TexturePropertiesH2M());
		// A cooked texture: compressed blocks with all their mips (Assets/TextureCook); path is its source file
		VulkanTexture2D_H2M(const std::string& path, const TextureCook::CookedTexture& cooked);
		virtual ~VulkanTexture2D_H2M();

		void Invalidate();

		// m_Image is only created by the TexturePropertiesH2M constructor; the other constructors only set m_Format
		ImageFormatH2M GetFormat() const override { return m_Image ? m_Image->GetFormat() : m_Format; };
		virtual uint32_t GetWidth() const override { return m_Width; }
		virtual uint32_t GetHeight() const override { return m_Height; }

		virtual void Bind(uint32_t slot = 0) const override;

		virtual RefH2M<Image2D_H2M> GetImage() const override { return m_Image; }

		void Lock() override;
		void Unlock() override;

		// void Resize(uint32_t width, uint32_t height) override; // method removed in Hazel Live 18.03.2021 #2

		BufferH2M GetWriteableBuffer() override;
		bool Loaded() const override;
		std::string GetPath() const override;
		void SetPath(const std::string& path) override { m_Path = path; }
		uint32_t GetMipLevelCount() const override;

		void GenerateMips();

		bool GetCookedAverageColor(glm::vec4& average) const override;

		virtual uint64_t GetHash() const override { return (uint64_t)m_Image; }

		const VkDescriptorImageInfo& GetVulkanDescriptorInfo() const { return m_DescriptorImageInfo; }
		// The texture made from a file or from pixels (between command lists all its mip levels are sampled:
		// SHADER_READ_ONLY_OPTIMAL)
		RHI::Texture* GetTexture() const { return m_Texture.Get(); }
		RHI::Texture* GetRHITexture() const override { return m_Texture.Get(); }
		VkImage GetVulkanImage() const;

		// virtual RendererID GetRendererID() const override { return 0; } // Removed in Hazel Live 18.03.2021 #2

		bool operator ==(const TextureH2M& other) const override
		{
			throw std::logic_error("The method or operation is not implemented.");
		}

		virtual uint32_t GetID() const override { return uint32_t(0); /* Not implemented */ }
		// For ImGui::Image/ImageButton: the texture's image in the user interface (RHI::ImGuiRenderer), asked for every frame it is shown
		virtual uint64_t GetImTextureID() override;

		virtual std::pair<uint32_t, uint32_t> GetMipSize(uint32_t mip) const override;

	private:
		bool LoadImageH2M(const std::string& path);
		void CreateSamplerAndView(VkFormat format, uint32_t mipCount);

	private:
		std::string m_Path;
		uint32_t m_Width;
		uint32_t m_Height;
		uint32_t m_Channels;

		TexturePropertiesH2M m_Properties;

		BufferH2M m_ImageData;

		RHI::TextureHandle m_Texture;

		RefH2M<Image2D_H2M> m_Image;

		ImageFormatH2M m_Format = ImageFormatH2M::None;
		// A cooked texture: its own number of levels (a full chain; made from pixels, a chain by the shorter side), and no pixels
		uint32_t m_CookedMipCount = 0;
		glm::vec4 m_CookedAverage = glm::vec4(1.0f);

		VkDescriptorImageInfo m_DescriptorImageInfo = {};

		bool m_MipsGenerated = false;
	};

	class VulkanTextureCubeH2M : public TextureCubeH2M
	{
	public:
		VulkanTextureCubeH2M(ImageFormatH2M format, uint32_t width, uint32_t height, const void* data = nullptr);
		VulkanTextureCubeH2M(const std::string& path);
		virtual ~VulkanTextureCubeH2M();

		virtual std::string GetPath() const override {
			static const std::string empty;
			return empty;
		}

		virtual void Bind(uint32_t slot = 0) const override {}

		virtual ImageFormatH2M GetFormat() const override { return m_Format; }

		virtual uint32_t GetWidth() const override { return m_Width; }
		virtual uint32_t GetHeight() const override { return m_Height; }
		virtual uint32_t GetMipLevelCount() const override;
		virtual std::pair<uint32_t, uint32_t> GetMipSize(uint32_t mip) const override;

		virtual bool operator==(const TextureH2M& other) const override { return false; }

		virtual uint64_t GetHash() const override { return (uint64_t)m_Image; }

		const VkDescriptorImageInfo& GetVulkanDescriptorInfo() const { return m_DescriptorImageInfo; }
		RHI::Texture* GetTexture() const { return m_Texture.Get(); }
		RHI::Texture* GetRHITexture() const override { return m_Texture.Get(); }

		// A view of one mip level of all six faces (kept with the texture)
		VkImageView CreateImageViewSingleMip(uint32_t mip);

		void GenerateMips(bool readonly = false);
		// Moves all mip levels back to GENERAL (e.g. after GenerateMips(true)) so compute shaders can write the cubemap again
		void TransitionToGeneralLayout();
		// Into SHADER_READ_ONLY_OPTIMAL (the RHI's ShaderResource), after compute shaders wrote it: the layout the per-frame
		// set reads it in (EnvMapVulkanBindings)
		void TransitionToShaderReadOnlyLayout();

		// abstract methods in TextureH2M
		virtual uint32_t GetID() const override { return uint32_t(); /* Not implemented */ }

		// virtual RendererID GetRendererID() const override { return uint32_t(); // Removed in Hazel Live 18.03.2021 #2
		// virtual void Resize(uint32_t width, uint32_t height) override { /* Not implemented */ };

	private:
		void Invalidate();
	private:
		ImageFormatH2M m_Format = ImageFormatH2M::None;
		uint32_t m_Width = 0;
		uint32_t m_Height = 0;

		bool m_MipsGenerated = false;

		BufferH2M m_LocalStorage;
		RHI::TextureHandle m_Texture;
		VkImage m_Image = VK_NULL_HANDLE; // (the texture's)
		VkDescriptorImageInfo m_DescriptorImageInfo = {};

	};

}
