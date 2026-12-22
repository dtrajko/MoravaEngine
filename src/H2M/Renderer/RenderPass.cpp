/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "RenderPass.h"

#include "H2M/Core/Base.h"
#include "H2M/Core/Assertions.h"
#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLRenderPassH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanRenderPassH2M.h"
#endif
#include "H2M/Renderer/RendererAPI.h"

#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11RenderPass.h"
#endif

#include "Core/Log.h"


namespace H2M
{

	Ref<RenderPass> RenderPass::Create(const RenderPassSpecification& spec)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:    MORAVA_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return Ref<RenderPass>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL:  return Ref<OpenGLRenderPassH2M>::Create(spec);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan:  return Ref<VulkanRenderPassH2M>::Create(spec);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:    return Ref<DX11RenderPass>::Create(spec);
#endif
		default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI!");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI!");
		return Ref<RenderPass>();
	}

}
