#include "VertexBuffer.h"

#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLVertexBufferH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanVertexBufferH2M.h"
#endif
#include "H2M/Renderer/RendererAPI.h"

#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11VertexBuffer.h"
#endif


namespace H2M
{

	Ref<VertexBuffer> VertexBuffer::Create(void* data, uint32_t size, VertexBufferUsage usage)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:    return Ref<VertexBuffer>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL:  return Ref<OpenGLVertexBufferH2M>::Create(data, size, usage);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan:  return Ref<VulkanVertexBufferH2M>::Create(data, size, usage);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:    return Ref<DX11VertexBuffer>::Create(data, size, usage);
#endif
		default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<VertexBuffer>();
	}

	Ref<VertexBuffer> VertexBuffer::Create(uint32_t size, VertexBufferUsage usage)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:    return Ref<VertexBuffer>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL:  return Ref<OpenGLVertexBufferH2M>::Create(size, usage);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan:  return Ref<VulkanVertexBufferH2M>::Create(size, usage);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:    return Ref<DX11VertexBuffer>::Create(size, usage);
#endif
		default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<VertexBuffer>();
	}

	Ref<VertexBuffer> VertexBuffer::Create(void* data, uint32_t stride, uint32_t count, VertexBufferUsage usage)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:    return Ref<VertexBuffer>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL:  return Ref<OpenGLVertexBufferH2M>::Create(data, stride * count, usage);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan:  return Ref<VulkanVertexBufferH2M>::Create(data, stride * count, usage);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:    return Ref<DX11VertexBuffer>::Create(data, stride, count);
#endif
		default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<VertexBuffer>();
	}

}
