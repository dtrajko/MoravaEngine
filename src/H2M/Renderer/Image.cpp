/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "Image.h"

#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanImageH2M.h"
#endif
#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLImageH2M.h"
#endif
#include "H2M/Renderer/RendererAPI.h"
#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Image.h"
#endif


namespace H2M
{

	Ref<Image2D> Image2D::Create(ImageFormat format, uint32_t width, uint32_t height, ByteBuffer buffer)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:   return Ref<Image2D>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return Ref<OpenGLImage2D_H2M>::Create(format, width, height, buffer);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return Ref<VulkanImage2D_H2M>::Create(format, width, height);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:   return Ref<DX11Image2D>::Create(format, width, height);
#endif
		default: break;
		}
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<Image2D>();
	}

	Ref<Image2D> Image2D::Create(ImageFormat format, uint32_t width, uint32_t height, const void* data)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:   return Ref<Image2D>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return Ref<OpenGLImage2D_H2M>::Create(format, width, height, data);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return Ref<VulkanImage2D_H2M>::Create(format, width, height);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:   return Ref<DX11Image2D>::Create(format, width, height);
#endif
		default: break;
		}
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<Image2D>();
	}

	Ref<Image2D> Image2D::Create(ImageSpecification specification, const void* data)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:   return Ref<Image2D>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return Ref<OpenGLImage2D_H2M>::Create(specification);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return Ref<VulkanImage2D_H2M>::Create(specification);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:   return Ref<DX11Image2D>::Create(specification);
#endif
		default: break;
		}
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<Image2D>();
	}

}
