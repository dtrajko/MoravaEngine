/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "RenderCommandBuffer.h"

#if defined(GRAPHICS_API_VULKAN)
#endif

#include "Renderer/Resources/RendererAPI.h"


namespace H2M
{

	Ref<RenderCommandBuffer> RenderCommandBuffer::Create(uint32_t count, const std::string& debugName)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:    return Ref<RenderCommandBuffer>();
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan:
				// (Vulkan records into RHI command lists: docs/rendering/RHI_Plan.html, R2.3a)
				Log::GetLogger()->error("RenderCommandBuffer '{0}': not on Vulkan (its command lists are the RHI's)", debugName);
				return Ref<RenderCommandBuffer>();
#endif
			default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<RenderCommandBuffer>();
	}

	Ref<RenderCommandBuffer> RenderCommandBuffer::CreateFromSwapChain(const std::string& debugName)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:    return Ref<RenderCommandBuffer>();
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan:
				Log::GetLogger()->error("RenderCommandBuffer '{0}': not on Vulkan (the frame is the RHI's)", debugName);
				return Ref<RenderCommandBuffer>();
#endif
			default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");

		return Ref<RenderCommandBuffer>();
	}

}
