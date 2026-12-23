#pragma once

#include "Framebuffer/MoravaFramebuffer.h"

#include "Core/Ref.h"
#include "Renderer/Resources/Framebuffer.h"

#include "Framebuffer/FramebufferTexture.h"
#include "Framebuffer/Renderbuffer.h"

#include <vector>


class VulkanMoravaFramebuffer : public MoravaFramebuffer
{
public:
	VulkanMoravaFramebuffer();
	VulkanMoravaFramebuffer(unsigned int width, unsigned int height);
	VulkanMoravaFramebuffer(FramebufferSpecificationLegacy spec);
	~VulkanMoravaFramebuffer();

	// virtual/abstract methods from HazelFramebuffer
	virtual void Unbind() const override;
	virtual void Bind() const override;
	virtual void Resize(uint32_t width, uint32_t height, bool forceRecreate) override;
	virtual int ReadPixel(uint32_t attachmentIndex, int x, int y) override { return 0; }
	virtual void AddResizeCallback(const std::function<void(H2M::Ref<H2M::Framebuffer>)>& func) override {}
	virtual void BindTexture(uint32_t attachmentIndex = 0, uint32_t slot = 0) const override;
	virtual uint32_t GetRendererID() const override;
	virtual H2M::Ref<H2M::Image2D> GetImage(uint32_t attachmentIndex = 0) const override;
	virtual H2M::Ref<H2M::Image2D> GetDepthImage() const override;
	virtual const H2M::FramebufferSpecification& GetSpecification() const override;
	// virtual uint32_t GetColorAttachmentRendererID() const override;
	// virtual uint32_t GetDepthAttachmentRendererID() const override;

	// virtual/abstract methods from MoravaFramebuffer
	virtual void Generate(unsigned int width, unsigned int height) override; // Invalidate() in Hazel
	virtual void AddColorAttachmentSpecification(unsigned int width, unsigned int height, AttachmentType attachmentType, AttachmentFormat attachmentFormat) override;
	virtual void AddDepthAttachmentSpecification(unsigned int width, unsigned int height, AttachmentType attachmentType, AttachmentFormat attachmentFormat) override;
	virtual void AddColorAttachment(FramebufferSpecificationLegacy specs) override; // the generic one based on FramebufferSpecification
	virtual void AddDepthAttachment(FramebufferSpecificationLegacy specs) override; // the generic one based on FramebufferSpecification
	virtual H2M::Ref<FramebufferTexture> GetTextureAttachmentColor(unsigned int orderID = 0) override;
	virtual H2M::Ref<Attachment> GetAttachmentDepth() override;
	virtual H2M::Ref<Attachment> GetAttachmentStencil() override;
	virtual H2M::Ref<Attachment> GetAttachmentDepthAndStencil() override;
	virtual void Bind(unsigned int width, unsigned int height) override;
	virtual void Unbind(unsigned int width, unsigned int height) override;
	virtual bool CheckStatus() override;
	virtual void Clear() override;

	void CreateTextureAttachmentColor(unsigned int width, unsigned int height, bool isMultisample,
		AttachmentFormat attachmentFormat = AttachmentFormat::Color);
	void CreateAttachmentDepth(unsigned int width, unsigned int height, bool isMultisample,
		AttachmentType attachmentType, AttachmentFormat attachmentFormat = AttachmentFormat::Depth);
	void CreateAttachmentStencil(unsigned int width, unsigned int height, bool isMultisample,
		AttachmentType attachmentType, AttachmentFormat attachmentFormat = AttachmentFormat::Stencil);
	void CreateAttachmentDepthAndStencil(unsigned int width, unsigned int height, bool isMultisample,
		AttachmentType attachmentType, AttachmentFormat attachmentFormat = AttachmentFormat::Depth_24_Stencil_8);

	FramebufferSpecificationLegacy& GetSpecification() { return m_FramebufferSpecs; };

	static H2M::Ref<MoravaFramebuffer> Create(const FramebufferSpecificationLegacy& spec);

	inline uint32_t GetWidth() const override { return m_FramebufferSpecs.Width; };
	inline uint32_t GetHeight() const override { return m_FramebufferSpecs.Height; };
	inline const uint32_t GetID() const { return m_FBO; };

	void Release();
	void Resize(uint32_t width, uint32_t height);

	// virtual methods from OpenGLFramebufferHazel2D
	virtual void ClearAttachment(uint32_t attachmentIndex, int value) override { Log::GetLogger()->error("Method not yet implemented!"); }
	virtual uint32_t GetColorAttachmentRendererID(uint32_t index = 0) const override;

private:
	unsigned int m_FBO;
	FramebufferSpecificationLegacy m_FramebufferSpecs;

	std::vector<FramebufferSpecificationLegacy> m_ColorAttachmentSpecs;
	std::vector<FramebufferSpecificationLegacy> m_RenderbufferAttachmentSpec;

	std::vector<H2M::Ref<FramebufferTexture>> m_TextureAttachmentsColor;
	H2M::Ref<Attachment> m_AttachmentDepth;
	H2M::Ref<Attachment> m_AttachmentStencil;
	H2M::Ref<Attachment> m_AttachmentDepthAndStencil;

	// Hazel/Platform/OpenGL/OpenGLFramebuffer
	bool m_Multisample;

	H2M::FramebufferSpecification m_HazelFramebufferSpecs; // not in use, only for compatibility with H2M::Framebuffer

};
