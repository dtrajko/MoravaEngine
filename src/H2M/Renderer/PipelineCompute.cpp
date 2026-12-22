/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "PipelineCompute.h"

#include "H2M/Renderer/RendererAPI.h"
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanComputePipelineH2M.h"
#endif

namespace H2M
{

	Ref<PipelineCompute> PipelineCompute::Create(Ref<Shader> computeShader)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None: return Ref<PipelineCompute>();
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanComputePipelineH2M>::Create(computeShader);
#endif
			default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<PipelineCompute>();
	}

}
