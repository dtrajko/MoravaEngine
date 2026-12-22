/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "UniformBuffer.h"

#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLUniformBufferH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanUniformBufferH2M.h"
#endif
#include "H2M/Renderer/RendererAPI.h"


namespace H2M
{

	Ref<UniformBuffer> UniformBuffer::Create(uint32_t size, uint32_t binding)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   MORAVA_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return Ref<UniformBuffer>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: return Ref<OpenGLUniformBufferH2M>::Create(size, binding);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanUniformBufferH2M>::Create(size, binding);
#endif
			default: break;
		}

		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI!");
		return Ref<UniformBuffer>();
	}

}
