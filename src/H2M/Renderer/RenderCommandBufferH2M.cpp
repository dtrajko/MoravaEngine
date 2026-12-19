/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "RenderCommandBufferH2M.h"

#if defined(GRAPHICS_API_VULKAN)
#endif

#include "H2M/Renderer/RendererAPI_H2M.h"


namespace H2M
{

	RefH2M<RenderCommandBufferH2M> RenderCommandBufferH2M::Create(uint32_t count, const std::string& debugName)
	{
		switch (RendererAPI_H2M::Current())
		{
			case RendererAPITypeH2M::None:    return RefH2M<RenderCommandBufferH2M>();
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPITypeH2M::Vulkan:
				// (Vulkan records into RHI command lists: docs/rendering/RHI_Plan.html, R2.3a)
				Log::GetLogger()->error("RenderCommandBufferH2M '{0}': not on Vulkan (its command lists are the RHI's)", debugName);
				return RefH2M<RenderCommandBufferH2M>();
#endif
			default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI");
		H2M_CORE_ASSERT(false, "Unknown RendererAPI");
		return RefH2M<RenderCommandBufferH2M>();
	}

	RefH2M<RenderCommandBufferH2M> RenderCommandBufferH2M::CreateFromSwapChain(const std::string& debugName)
	{
		switch (RendererAPI_H2M::Current())
		{
			case RendererAPITypeH2M::None:    return RefH2M<RenderCommandBufferH2M>();
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPITypeH2M::Vulkan:
				Log::GetLogger()->error("RenderCommandBufferH2M '{0}': not on Vulkan (the frame is the RHI's)", debugName);
				return RefH2M<RenderCommandBufferH2M>();
#endif
			default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI");
		H2M_CORE_ASSERT(false, "Unknown RendererAPI");

		return RefH2M<RenderCommandBufferH2M>();
	}

}
