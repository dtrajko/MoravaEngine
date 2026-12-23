/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Renderer/Resources/RendererContext.h"

#include "Core/Window.h"


struct GLFWwindow;

namespace H2M
{

	class OpenGLContext : public RendererContext
	{
	public:
		OpenGLContext(Window* window);
		virtual ~OpenGLContext();

		virtual void Init() override;

		// virtual void Create() override;                                 // TODO: remove the method
		virtual void SwapBuffers() override;                               // TODO: remove the method
		virtual void OnResize(uint32_t width, uint32_t height) override {} // TODO: remove the method
		virtual void BeginFrame() override {}                              // TODO: remove the method

	private:
		Window* m_Window;

	};

}
