/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "PipelineCompute.h"

#include "Renderer/Resources/RendererAPI.h"

Ref<PipelineCompute> PipelineCompute::Create(Ref<Shader> computeShader)
{
	switch (RendererAPI::Current())
	{
		case RendererAPIType::None: return Ref<PipelineCompute>();
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan:
			// (docs/rendering/RHI_Plan.html, W1.3)
			Log::GetLogger()->error("PipelineCompute: not on the RHI, whose passes make their own pipelines (RHI::Device::CreateComputePipeline)");
			return Ref<PipelineCompute>();
#endif
		default: break;
	}

	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
	return Ref<PipelineCompute>();
}
