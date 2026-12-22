/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "PipelineComputeH2M.h"

#include "H2M/Renderer/RendererAPI_H2M.h"
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanComputePipelineH2M.h"
#endif

namespace H2M
{

	Ref<PipelineComputeH2M> PipelineComputeH2M::Create(Ref<ShaderH2M> computeShader)
	{
		switch (RendererAPI_H2M::Current())
		{
			case RendererAPITypeH2M::None: return Ref<PipelineComputeH2M>();
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPITypeH2M::Vulkan: return Ref<VulkanComputePipelineH2M>::Create(computeShader);
#endif
			default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<PipelineComputeH2M>();
	}

}
