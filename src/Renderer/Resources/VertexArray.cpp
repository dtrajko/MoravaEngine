#include "VertexArray.h"

#if defined(GRAPHICS_API_OPENGL)
#include "Platform/OpenGL/OpenGLVertexArray.h"
#endif
#include "Renderer/Resources/RendererAPI.h"


namespace H2M
{

	Ref<VertexArray> VertexArray::Create()
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:    MORAVA_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return Ref<VertexArray>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL:  return Ref<OpenGLVertexArray>::Create();
#endif
			// case RendererAPIType::Vulkan:  return Ref<VulkanVertexArray>::Create();
			// case RendererAPIType::DX11:    return Ref<DX11VertexArray>::Create();
			default: break;
		}

		// MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		Log::GetLogger()->error("Unknown RendererAPI");
		return Ref<VertexArray>();
	}

}
