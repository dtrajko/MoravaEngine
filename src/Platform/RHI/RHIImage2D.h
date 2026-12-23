#pragma once

#include "Renderer/Resources/Image.h"
#include "RHI/RHIResources.h"


// An image's description (format, size); the texture that holds its pixels is its owner's (a framebuffer's attachment, a
// texture's image), given with SetTexture
class RHIImage2D : public Image2D
{
public:
	RHIImage2D(const ImageSpecification& specification);
	RHIImage2D(ImageFormat format, uint32_t width, uint32_t height);

	void Invalidate() override {}
	void Release() override { m_Texture = nullptr; } // (freed after the frames in flight)

	uint32_t GetWidth() const override { return m_Specification.Width; }
	uint32_t GetHeight() const override { return m_Specification.Height; }
	ImageFormat GetFormat() const override { return m_Specification.Format; }
	float GetAspectRatio() const override { return (float)m_Specification.Width / (float)m_Specification.Height; }

	ByteBuffer GetBuffer() const override { return m_Buffer; }
	ByteBuffer& GetBuffer() override { return m_Buffer; }

	uint64_t GetHash() const override { return (uint64_t)m_Texture.Get(); }

	void SetTexture(RHI::TextureHandle texture) { m_Texture = texture; }
	RHI::Texture* GetTexture() const { return m_Texture.Get(); }

private:
	ImageSpecification m_Specification;
	ByteBuffer m_Buffer; // (always empty: the pixels are the texture's)
	RHI::TextureHandle m_Texture;
};
