/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "UniformBufferH2M.h"

#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLUniformBufferH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanUniformBufferH2M.h"
#endif
#include "H2M/Renderer/RendererAPI_H2M.h"


namespace H2M
{

	Ref<UniformBufferH2M> UniformBufferH2M::Create(uint32_t size, uint32_t binding)
	{
		switch (RendererAPI_H2M::Current())
		{
			case RendererAPITypeH2M::None:   MORAVA_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return Ref<UniformBufferH2M>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPITypeH2M::OpenGL: return Ref<OpenGLUniformBufferH2M>::Create(size, binding);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPITypeH2M::Vulkan: return Ref<VulkanUniformBufferH2M>::Create(size, binding);
#endif
			default: break;
		}

		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI!");
		return Ref<UniformBufferH2M>();
	}

}
