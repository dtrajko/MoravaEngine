/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */
#include "UniformBufferSet.h"

#include "RendererAPI.h"
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanUniformBufferSetH2M.h"
#endif


namespace H2M
{

	Ref<UniformBufferSet> UniformBufferSet::Create(uint32_t frames)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:   return Ref<UniformBufferSet>();
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return Ref<VulkanUniformBufferSetH2M>::Create(frames);
#endif
		default: break;
		}

		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI!");
		return Ref<UniformBufferSet>();
	}

}
