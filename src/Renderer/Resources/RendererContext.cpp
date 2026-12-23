/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "RendererContext.h"

#include "Core/Assertions.h"
#include "Renderer/Resources/RendererAPI.h"

#if defined(GRAPHICS_API_OPENGL)
#include "Platform/OpenGL/OpenGLContext.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "Platform/Vulkan/VulkanContext.h"
#endif
#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Context.h"
#endif

namespace H2M
{

	Ref<RendererContext> RendererContext::Create(Window* window)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:    MORAVA_CORE_ASSERT(false, "RendererAPIType:None is currently not supported!"); return Ref<RendererContext>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL:  return Ref<OpenGLContext>::Create(window);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan:  return Ref<VulkanContext>::Create(window);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:    return Ref<DX11Context>::Create(window);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<RendererContext>();
	}

}
