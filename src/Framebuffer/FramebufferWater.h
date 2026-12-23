#pragma once

#include "Framebuffer/FramebufferTexture.h"
#include "Framebuffer/Renderbuffer.h"

#include <vector>
#include <string>
#include <map>


/**
GL_COLOR_ATTACHMENT0
GL_DEPTH_ATTACHMENT
GL_STENCIL_ATTACHMENT
GL_DEPTH_STENCIL_ATTACHMENT

Each attachment is either a Texture or Renderbuffer Object
*/

class FramebufferWater
{

public:
	FramebufferWater();
	FramebufferWater(unsigned int width, unsigned int height);
	~FramebufferWater();

	void AddColorAttachment(Ref<FramebufferTexture> colorAttachment);
	void AddDepthAttachment(Ref<FramebufferTexture> depthAttachment);
	void AddDepthBuffer(Ref<Renderbuffer> depthBuffer);
	inline Ref<FramebufferTexture> GetColorAttachment() const { return m_ColorAttachment; };
	inline Ref<FramebufferTexture> GetDepthAttachment() const { return m_DepthAttachment; };
	inline Ref<Renderbuffer> GetDepthBuffer() const { return m_DepthBuffer; };
	inline unsigned int GetID() const { return m_FBO; };
	void Bind();
	void Unbind();

private:
	unsigned int m_FBO = -1;
	unsigned int m_Width = -1;
	unsigned int m_Height = -1;

	Ref<FramebufferTexture> m_ColorAttachment = Ref<FramebufferTexture>();
	Ref<FramebufferTexture> m_DepthAttachment = Ref<FramebufferTexture>();

	Ref<Renderbuffer> m_DepthBuffer = Ref<Renderbuffer>();
	Ref<FramebufferTexture> m_StencilAttachment = Ref<FramebufferTexture>(); // still not in use

};

