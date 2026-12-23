#pragma once

#include "DX11.h"

#include "DX11Texture2D.h"

#include "Renderer/Resources/Framebuffer.h"


class DX11Framebuffer : public H2M::Framebuffer
{
public:
	DX11Framebuffer(const H2M::FramebufferSpecification& spec);
	virtual ~DX11Framebuffer();

	virtual void Resize(uint32_t width, uint32_t height, bool forceRecreate = false) override;
	virtual int ReadPixel(uint32_t attachmentIndex, int x, int y) override;

	virtual void AddResizeCallback(const std::function<void(H2M::Ref<H2M::Framebuffer>)>& func) override;

	virtual void Bind() const override {}
	virtual void Unbind() const override {}

	virtual void BindTexture(uint32_t attachmentIndex = 0, uint32_t slot = 0) const override {}

	virtual uint32_t GetWidth() const override { return m_Width; }
	virtual uint32_t GetHeight() const override { return m_Height; }

	virtual uint32_t GetRendererID() const { return m_RendererID; }

	virtual H2M::Ref<H2M::Image2D> GetImage(uint32_t attachmentIndex = 0) const override { MORAVA_CORE_ASSERT(attachmentIndex < m_Attachments.size()); return m_Attachments[attachmentIndex]; }
	virtual H2M::Ref<H2M::Image2D> GetDepthImage() const override { return H2M::Ref<H2M::Image2D>(); /* m_DepthAttachment; */ }

	virtual uint32_t GetColorAttachmentRendererID(uint32_t index = 0) const { return 0; }
	virtual uint32_t GetDepthAttachmentRendererID() const { return 0; }

	size_t GetColorAttachmentCount() const { return m_Attachments.size(); }
	virtual const H2M::FramebufferSpecification& GetSpecification() const override { return m_Specification; }

	// virtual methods from OpenGLFramebufferHazel2D
	virtual void ClearAttachment(uint32_t attachmentIndex, int value) override { Log::GetLogger()->error("Method not yet implemented!"); }

private:
	H2M::FramebufferSpecification m_Specification;
	uint32_t m_RendererID = 0;
	uint32_t m_Width = 0, m_Height = 0;

	std::vector<H2M::Ref<H2M::Image2D>> m_Attachments;

	std::vector<std::function<void(H2M::Ref<Framebuffer>)>> m_ResizeCallbacks;

	// DirectX 11 framebuffer resources (added here as a reminder, not used yet)
	H2M::Ref<DX11Texture2D> m_RenderTarget;
	H2M::Ref<DX11Texture2D> m_DepthStencil;

};
