#include "Core/Window.h"

#include "H2M/Renderer/RendererAPI.h"

#include "Platform/GLFW/GLFWWindow.h"

#if defined(GRAPHICS_API_DIRECTX11)
	#include "Platform/DX11/DX11Window.h"
#endif


Window* Window::Create(const WindowSpecification& windowSpecification)
{
#if defined(GRAPHICS_API_DIRECTX11)
	if (H2M::RendererAPI::Current() == H2M::RendererAPIType::DX11)
	{
		return new DX11Window(windowSpecification);
	}
#endif
	return new GLFWWindow(windowSpecification);
}
