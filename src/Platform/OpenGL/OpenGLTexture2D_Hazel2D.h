/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Renderer/Resources/Texture.h"


namespace H2M
{

	class OpenGLTexture2D_Hazel2D : public Texture2D
	{
	public:
		OpenGLTexture2D_Hazel2D(uint32_t width, uint32_t height);
		OpenGLTexture2D_Hazel2D(const std::string& path);
		virtual ~OpenGLTexture2D_Hazel2D();

		virtual uint32_t GetWidth() const override { return m_Width;  }
		virtual uint32_t GetHeight() const override { return m_Height; }
		virtual uint32_t GetRendererID() const { return m_RendererID; }
		
		virtual void SetData(void* data, uint32_t size) override;

		virtual void Bind(uint32_t slot = 0) const override;

		virtual ImageFormat GetFormat() const override { return ImageFormat::None; }
		virtual uint32_t GetMipLevelCount() const override { return uint32_t(); }
		virtual std::pair<uint32_t, uint32_t> GetMipSize(uint32_t mip) const override { return std::pair<uint32_t, uint32_t>(); }
		virtual uint64_t GetHash() const { return uint64_t(); }
		virtual uint32_t GetID() const override { return m_RendererID; }
		virtual Ref<Image2D> GetImage() const override { return Ref<Image2D>(); }
		virtual void Lock() override {};
		virtual void Unlock() override {};
		virtual ByteBuffer GetWriteableBuffer() override { return ByteBuffer(); }
		virtual std::string GetPath() const override { return m_Path; }

		virtual bool Loaded() const override { return m_IsLoaded; }

		virtual bool operator==(const Texture& other) const override
		{
			return m_RendererID == ((OpenGLTexture2D_Hazel2D&)other).m_RendererID;
		}

	private:
		std::string m_Path;
		bool m_IsLoaded = false;
		uint32_t m_Width, m_Height;
		uint32_t m_RendererID;
		GLenum m_InternalFormat, m_DataFormat;
	};

}
