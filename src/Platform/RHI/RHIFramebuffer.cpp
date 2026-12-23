#include "RHIFramebuffer.h"

#include "Core/Application.h"
#include "Core/Log.h"
#include "Platform/RHI/RHIImage2D.h"
#include "RHI/RHIDevice.h"


static bool Supports(RHI::Format format, RHI::FormatSupport support)
{
	return (RHI::GetDevice()->QueryFormatSupport(format) & support) == support;
}

// The color image's format from the specification (first non-depth attachment). Scene framebuffers use a float format so HDR
// values above 1.0 survive until exposure and tonemapping; specifications without a color format stay 8-bit
static ImageFormat GetColorFormat(const FramebufferSpecification& specification)
{
	for (const FramebufferTextureSpecification& attachment : specification.Attachments.Attachments)
	{
		if (attachment.Format != ImageFormat::None && !Utils::IsDepthFormat(attachment.Format))
		{
			return attachment.Format;
		}
	}
	return ImageFormat::RGBA;
}

static RHI::Format GetRHIColorFormat(ImageFormat format)
{
	switch (format)
	{
		case ImageFormat::RGBA16F:
			return RHI::Format::RGBA16_FLOAT;
		case ImageFormat::RGBA32F:
			// The pipelines blend into the color image and the composite pass samples it with linear filtering: guaranteed for
			// 16-bit floats, optional for 32-bit floats
			return Supports(RHI::Format::RGBA32_FLOAT, RHI::FormatSupport::Blendable | RHI::FormatSupport::ShaderSample) ? RHI::Format::RGBA32_FLOAT : RHI::Format::RGBA16_FLOAT;
		default:
			return RHI::Format::RGBA8_UNORM;
	}
}

static RHI::Format GetRHIDepthFormat()
{
	for (RHI::Format format : { RHI::Format::D32S8, RHI::Format::D32, RHI::Format::D24S8 })
	{
		if (Supports(format, RHI::FormatSupport::DepthStencil))
		{
			return format;
		}
	}
	return RHI::Format::D16;
}

RHIFramebuffer::RHIFramebuffer(const FramebufferSpecification& specification)
	: m_Specification(specification)
{
	uint32_t width = specification.Width, height = specification.Height;
	if (width == 0 || height == 0)
	{
		width = Application::Get()->GetWindow()->GetWidth();
		height = Application::Get()->GetWindow()->GetHeight();
	}
	Resize((uint32_t)(width * specification.Scale), (uint32_t)(height * specification.Scale), true);
}

void RHIFramebuffer::Resize(uint32_t width, uint32_t height, bool forceRecreate)
{
	// A zero-sized image is invalid, e.g. when the viewport panel is collapsed
	if (width == 0 || height == 0 || (!forceRecreate && m_ColorTexture && width == m_Width && height == m_Height))
	{
		return;
	}
	if (m_Specification.SwapChainTarget)
	{
		Log::GetLogger()->error("RHIFramebuffer '{0}': the window's back buffers are the swapchain's (RHI::Swapchain)", m_Specification.DebugName);
		return;
	}
	m_Width = width;
	m_Height = height;

	// Sampled (the composite pass reads it) and copied from
	RHI::TextureDesc color;
	color.Width = width;
	color.Height = height;
	color.Format = GetRHIColorFormat(GetColorFormat(m_Specification));
	color.IsRenderTarget = true;
	color.DebugName = "Framebuffer color";
	m_ColorTexture = RHI::GetDevice()->CreateTexture(color);

	// Sampled after a pass, and copied from, only when asked for (CopySource: the G-buffer, the ambient occlusion...)
	RHI::TextureDesc depth;
	depth.Width = width;
	depth.Height = height;
	depth.Format = GetRHIDepthFormat();
	depth.IsRenderTarget = true;
	depth.IsShaderResource = m_Specification.CopySource;
	depth.DebugName = "Framebuffer depth";
	m_DepthTexture = RHI::GetDevice()->CreateTexture(depth);

	Ref<RHIImage2D> images[2] = { Ref<RHIImage2D>::Create(GetColorFormat(m_Specification), width, height), Ref<RHIImage2D>::Create(ImageFormat::Depth, width, height) };
	images[0]->SetTexture(m_ColorTexture);
	images[1]->SetTexture(m_DepthTexture);
	m_Images[0] = images[0];
	m_Images[1] = images[1];

	for (const auto& callback : m_ResizeCallbacks)
	{
		callback(this);
	}
}

Ref<Image2D> RHIFramebuffer::GetImage(uint32_t attachmentIndex) const
{
	MORAVA_CORE_ASSERT(attachmentIndex < 2);
	return m_Images[attachmentIndex < 2 ? attachmentIndex : 0];
}
