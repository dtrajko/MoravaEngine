#pragma once

#include "Renderer/Resources/Framebuffer.h"
#include "RHI/RHIResources.h"

#include <functional>
#include <vector>


/**
 * A color and a depth image of one size, which the renderer's passes draw into (RHI::RenderPassDesc names them) and sample
 * (docs/rendering/RHI_Plan.html, W1.3). It has no render pass of its own: how an attachment is loaded and stored is the pass's.
 */
class RHIFramebuffer : public Framebuffer
{
public:
	explicit RHIFramebuffer(const FramebufferSpecification& specification);

	RHI::Texture* GetRHIColorTexture() const override { return m_ColorTexture.Get(); }
	RHI::Texture* GetRHIDepthTexture() const override { return m_DepthTexture.Get(); }

	// New images; the old ones are freed after the frames in flight that use them. A size of zero is ignored
	void Resize(uint32_t width, uint32_t height, bool forceRecreate = false) override;
	void AddResizeCallback(const std::function<void(Ref<Framebuffer>)>& callback) override { m_ResizeCallbacks.push_back(callback); }

	uint32_t GetWidth() const override { return m_Width; }
	uint32_t GetHeight() const override { return m_Height; }
	const FramebufferSpecification& GetSpecification() const override { return m_Specification; }

	// 0: the color image, 1: the depth image
	Ref<Image2D> GetImage(uint32_t attachmentIndex = 0) const override;
	Ref<Image2D> GetDepthImage() const override { return GetImage(1); }

	// The old graphics APIs'
	void Bind() const override {}
	void Unbind() const override {}
	void BindTexture(uint32_t attachmentIndex = 0, uint32_t slot = 0) const override { (void)attachmentIndex; (void)slot; }
	int ReadPixel(uint32_t attachmentIndex, int x, int y) override { (void)attachmentIndex; (void)x; (void)y; return 0; }
	void ClearAttachment(uint32_t attachmentIndex, int value) override { (void)attachmentIndex; (void)value; }
	uint32_t GetRendererID() const override { return 0; }
	uint32_t GetColorAttachmentRendererID(uint32_t index = 0) const override { (void)index; return 0; }

private:
	FramebufferSpecification m_Specification;
	uint32_t m_Width = 0;
	uint32_t m_Height = 0;
	RHI::TextureHandle m_ColorTexture;
	RHI::TextureHandle m_DepthTexture;
	Ref<Image2D> m_Images[2];
	std::vector<std::function<void(Ref<Framebuffer>)>> m_ResizeCallbacks;
};
