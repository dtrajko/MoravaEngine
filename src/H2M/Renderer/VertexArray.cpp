#include "VertexArray.h"

#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLVertexArrayH2M.h"
#endif
#include "H2M/Renderer/RendererAPI.h"


namespace H2M
{

	Ref<VertexArray> VertexArray::Create()
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:    MORAVA_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return Ref<VertexArray>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL:  return Ref<OpenGLVertexArrayH2M>::Create();
#endif
			// case RendererAPIType::Vulkan:  return Ref<VulkanVertexArrayH2M>::Create();
			// case RendererAPIType::DX11:    return Ref<DX11VertexArrayH2M>::Create();
			default: break;
		}

		// MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		Log::GetLogger()->error("Unknown RendererAPI");
		return Ref<VertexArray>();
	}

}
