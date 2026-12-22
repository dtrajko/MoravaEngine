/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "RenderPassH2M.h"

#include "H2M/Core/Base.h"
#include "H2M/Core/Assertions.h"
#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLRenderPassH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanRenderPassH2M.h"
#endif
#include "H2M/Renderer/RendererAPI_H2M.h"

#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11RenderPass.h"
#endif

#include "Core/Log.h"


namespace H2M
{

	Ref<RenderPassH2M> RenderPassH2M::Create(const RenderPassSpecificationH2M& spec)
	{
		switch (RendererAPI_H2M::Current())
		{
		case RendererAPITypeH2M::None:    MORAVA_CORE_ASSERT(false, "RendererAPI_H2M::None is currently not supported!"); return Ref<RenderPassH2M>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPITypeH2M::OpenGL:  return Ref<OpenGLRenderPassH2M>::Create(spec);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPITypeH2M::Vulkan:  return Ref<VulkanRenderPassH2M>::Create(spec);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPITypeH2M::DX11:    return Ref<DX11RenderPass>::Create(spec);
#endif
		default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI!");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI!");
		return Ref<RenderPassH2M>();
	}

}
