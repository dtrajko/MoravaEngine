#include "Framebuffer/MoravaFramebuffer.h"

#if defined(GRAPHICS_API_OPENGL)
#include "Platform/OpenGL/OpenGLMoravaFramebuffer.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "Platform/Vulkan/VulkanMoravaFramebuffer.h"
#endif
#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11MoravaFramebuffer.h"
#endif


Ref<MoravaFramebuffer> MoravaFramebuffer::Create(uint32_t width, uint32_t height)
{
	switch (RendererAPI::Current())
	{
		case RendererAPIType::None: return Ref<MoravaFramebuffer>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return Ref<OpenGLMoravaFramebuffer>::Create(width, height);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return Ref<VulkanMoravaFramebuffer>::Create(width, height);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11: return Ref<DX11MoravaFramebuffer>::Create(width, height);
#endif
		default: break;
	}

	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
	return Ref<MoravaFramebuffer>();
}

Ref<MoravaFramebuffer> MoravaFramebuffer::Create(FramebufferSpecificationLegacy spec)
{
	switch (RendererAPI::Current())
	{
		case RendererAPIType::None: return Ref<MoravaFramebuffer>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return Ref<OpenGLMoravaFramebuffer>::Create(spec);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return Ref<VulkanMoravaFramebuffer>::Create(spec);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11: return Ref<DX11MoravaFramebuffer>::Create(spec);
#endif
		default: break;
	}

	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
	return Ref<MoravaFramebuffer>();
}
