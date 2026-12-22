/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "IndexBuffer.h"

#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLIndexBufferH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanIndexBufferH2M.h"
#endif
#include "H2M/Renderer/ModelH2M.h"
#include "H2M/Renderer/RendererAPI.h"

#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11IndexBuffer.h"
#endif


namespace H2M
{

	Ref<IndexBuffer> IndexBuffer::Create(uint32_t size)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:    return Ref<IndexBuffer>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL:  return Ref<OpenGLIndexBufferH2M>::Create(size);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan:  return Ref<VulkanIndexBufferH2M>::Create(size);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:    return Ref<DX11IndexBuffer>::Create(size);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<IndexBuffer>();
	}

	Ref<IndexBuffer> IndexBuffer::Create(void* data, uint32_t size)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:    return Ref<IndexBuffer>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL:  return Ref<OpenGLIndexBufferH2M>::Create(data, size);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan:  return Ref<VulkanIndexBufferH2M>::Create(data, size);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:    return Ref<DX11IndexBuffer>::Create(data, size);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<IndexBuffer>();
	}

}
