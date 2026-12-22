/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "Pipeline.h"

#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLPipelineH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanPipelineH2M.h"
#endif
#include "H2M/Renderer/RendererAPI.h"

#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Pipeline.h"
#endif


namespace H2M
{

	Ref<Pipeline> Pipeline::Create(const PipelineSpecification& spec)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   return Ref<Pipeline>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: return Ref<OpenGLPipelineH2M>::Create(spec);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanPipelineH2M>::Create(spec);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:   return Ref<DX11Pipeline>::Create(spec);
#endif
			default: break;
		}

		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<Pipeline>();
	}
}
