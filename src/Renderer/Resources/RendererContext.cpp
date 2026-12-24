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
#include "Platform/RHI/RHIContext.h"
#endif
#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Context.h"
#endif

#if defined(GRAPHICS_API_VULKAN)
Ref<RendererContext> CreateVulkanContext(Window* window); // (Platform/Vulkan/VulkanContext.cpp)
#endif

Ref<RendererContext> RendererContext::Create(Window* window)
{
	switch (RendererAPI::Current())
	{
		case RendererAPIType::None:    MORAVA_CORE_ASSERT(false, "RendererAPIType:None is currently not supported!"); return Ref<RendererContext>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL:  return Ref<OpenGLContext>::Create(window);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: // (the RHI's: on the API chosen with --rhi)
			return RHIContext::GetGraphicsAPI() == RHI::GraphicsAPI::VULKAN ? CreateVulkanContext(window) : Ref<RendererContext>(Ref<RHIContext>::Create(window));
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
