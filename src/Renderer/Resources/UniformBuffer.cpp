/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "UniformBuffer.h"

#if defined(GRAPHICS_API_OPENGL)
#include "Platform/OpenGL/OpenGLUniformBuffer.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "Platform/Vulkan/VulkanUniformBuffer.h"
#endif
#include "Renderer/Resources/RendererAPI.h"


namespace H2M
{

	Ref<UniformBuffer> UniformBuffer::Create(uint32_t size, uint32_t binding)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   MORAVA_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return Ref<UniformBuffer>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: return Ref<OpenGLUniformBuffer>::Create(size, binding);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanUniformBuffer>::Create(size, binding);
#endif
			default: break;
		}

		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI!");
		return Ref<UniformBuffer>();
	}

}
