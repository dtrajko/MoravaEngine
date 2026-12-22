/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Renderer/Framebuffer.h"


namespace H2M
{

	class OpenGLFramebufferH2M : public Framebuffer
	{
	public:
		OpenGLFramebufferH2M(const FramebufferSpecification& spec);
		virtual ~OpenGLFramebufferH2M();

		void Invalidate();

		virtual void Bind() const override;
		virtual void Unbind() const override;

		virtual void BindTexture(uint32_t attachmentIndex = 0, uint32_t slot = 0) const override;

		virtual void Resize(uint32_t width, uint32_t height, bool forceRecreate = false) override;
		virtual int ReadPixel(uint32_t attachmentIndex, int x, int y) override;

		virtual void ClearAttachment(uint32_t attachmentIndex, int value) override;

		virtual uint32_t GetColorAttachmentRendererID(uint32_t index = 0) const override { MORAVA_CORE_ASSERT(index < m_ColorAttachmentIDs.size()); return m_ColorAttachmentIDs[index]; }
		virtual uint32_t GetDepthAttachmentRendererID() const { return m_DepthAttachmentID; }

		virtual const FramebufferSpecification& GetSpecification() const override { return m_Specification; }

		virtual void AddResizeCallback(const std::function<void(Ref<Framebuffer>)>& func) override {}

		virtual uint32_t GetWidth() const override { return m_Specification.Width; }
		virtual uint32_t GetHeight() const override { return m_Specification.Height; }

		virtual uint32_t GetRendererID() const override { return m_RendererID; }

		virtual Ref<Image2D> GetImage(uint32_t attachmentIndex = 0) const override { return Ref<Image2D>(); }
		virtual Ref<Image2D> GetDepthImage() const override { return Ref<Image2D>(); }

	private:
		FramebufferSpecification m_Specification;
		uint32_t m_RendererID = 0;

		std::vector<uint32_t> m_ColorAttachmentIDs;
		uint32_t m_DepthAttachmentID = 0;

		std::vector<FramebufferTextureSpecification> m_ColorAttachmentSpecifications;
		FramebufferTextureSpecification m_DepthAttachmentSpecification = ImageFormat::None;

	};

}
