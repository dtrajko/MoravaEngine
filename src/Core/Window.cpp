#include "Core/Window.h"

#include "Renderer/Resources/RendererAPI.h"

#if defined(__ANDROID__)
	#include "Platform/Android/AndroidWindow.h"
#else
	#include "Platform/GLFW/GLFWWindow.h"
#endif

#if defined(GRAPHICS_API_DIRECTX11)
	#include "Platform/DX11/DX11Window.h"
#endif


Window* Window::Create(const WindowSpecification& windowSpecification)
{
#if defined(GRAPHICS_API_DIRECTX11)
	if (RendererAPI::Current() == RendererAPIType::DX11)
	{
		return new DX11Window(windowSpecification);
	}
#endif
#if defined(__ANDROID__)
	return new AndroidWindow(windowSpecification);
#else
	return new GLFWWindow(windowSpecification);
#endif
}
