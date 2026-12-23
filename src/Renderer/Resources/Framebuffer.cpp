/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "Framebuffer.h"

#if defined(GRAPHICS_API_OPENGL)
#include "Platform/OpenGL/OpenGLFramebuffer.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "Platform/Vulkan/VulkanFramebuffer.h"
#endif
#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Framebuffer.h"
#endif


namespace H2M
{

	Ref<Framebuffer> Framebuffer::Create(const FramebufferSpecification& spec)
	{
		Ref<Framebuffer> result = Ref<Framebuffer>();

		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   return Ref<Framebuffer>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: result = Ref<OpenGLFramebuffer>::Create(spec); break;
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: result = Ref<VulkanFramebuffer>::Create(spec); break;
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:   result = Ref<DX11Framebuffer>::Create(spec); break;
#endif
			default: break;
		}
		FramebufferPool::GetGlobal()->Add(result);
		return result;
	}

	FramebufferPool* FramebufferPool::s_Instance = new FramebufferPool;

	FramebufferPool::FramebufferPool(uint32_t maxFBs /* = 32 */)
	{
	}

	FramebufferPool::~FramebufferPool()
	{
	}

	std::weak_ptr<Framebuffer> FramebufferPool::AllocateBuffer()
	{
		// m_Pool.push_back();
		return std::weak_ptr<Framebuffer>();
	}

	void FramebufferPool::Add(const Ref<Framebuffer>& framebuffer)
	{
		m_Pool.push_back(framebuffer);
	}

}
