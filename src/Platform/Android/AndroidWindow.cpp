#include "AndroidWindow.h"

#include "AndroidApp.h"

#include "Core/Application.h"
#include "Core/Events/ApplicationEvent.h"
#include "Core/Log.h"
#include "Core/SystemEvents.h"

#include "Input/InputBackend.h"

#include "Legacy/Renderer/RendererBasic.h"

#include "RHI/RHIDevice.h"

#include <android/configuration.h>
#include <android/native_window.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>


AndroidWindow::AndroidWindow(const WindowSpecification& specification)
	: m_App(AndroidApp::Get()), m_Title(specification.Title), m_VSync(specification.VSync)
{
	m_App->userData = this;
	m_App->onAppCmd = OnCommand;
	// Nothing reads the input yet (AndroidInputBackend): refused here, it isn't collected, and the system does what it does with Back
	android_app_set_key_event_filter(m_App, [](const GameActivityKeyEvent*) { return false; });
	android_app_set_motion_event_filter(m_App, [](const GameActivityMotionEvent*) { return false; });
	while ((!m_App->window || m_Width == 0) && !m_App->destroyRequested) // (the surface comes a moment after the start)
	{
		Poll(10);
		UpdateSize();
	}
	m_HasWindow = m_App->window != nullptr;
	Hold(m_App->window);
	Log::GetLogger()->info("[Window] Android: {0} x {1}, {2} dpi", m_Width, m_Height, AConfiguration_getDensity(m_App->config));

	m_RendererContext = RendererContext::Create(this);
	m_RendererContext->Init();
	RendererBasic::SetRendererContext(m_RendererContext);
	RendererBasic::SetViewportSize(m_Width, m_Height);
	SystemEvents::SetAnswer([this]()
	{
		m_Telling = false;
		Poll(0);
	});
}

AndroidWindow::~AndroidWindow()
{
	SystemEvents::SetAnswer(nullptr);
	m_App->onAppCmd = nullptr;
	m_App->userData = nullptr;
	Hold(nullptr);
}

void AndroidWindow::Hold(ANativeWindow* window)
{
	if (window)
	{
		ANativeWindow_acquire(window);
	}
	if (m_Window)
	{
		ANativeWindow_release(m_Window);
	}
	m_Window = window;
}

void AndroidWindow::OnCommand(android_app* app, int32_t command)
{
	if (app->userData)
	{
		static_cast<AndroidWindow*>(app->userData)->HandleCommand(command);
	}
}

// The system's thread waits while this runs: a surface is given back before the system takes it
void AndroidWindow::HandleCommand(int32_t command)
{
	const auto tell = [this](AppLifecycle event)
	{
		if (m_Telling)
		{
			Application::Get()->OnLifecycle(event);
		}
	};
	switch (command)
	{
		case APP_CMD_INIT_WINDOW:
			m_HasWindow = m_App->window != nullptr;
			if (m_Telling)
			{
				Hold(m_App->window);
			}
			tell(AppLifecycle::SurfaceCreated);
			break;
		case APP_CMD_TERM_WINDOW: // (the window is still there, for the last time)
			tell(AppLifecycle::SurfaceLost);
			if (m_Telling)
			{
				Hold(nullptr);
			}
			m_SurfaceTaken = m_Window != nullptr;
			m_HasWindow = false;
			break;
		case APP_CMD_PAUSE:
			m_Paused = true;
			m_PausedTold |= m_Telling;
			tell(AppLifecycle::Pause);
			break;
		case APP_CMD_RESUME:
			m_Paused = false;
			m_PausedTold &= !m_Telling;
			tell(AppLifecycle::Resume);
			break;
		case APP_CMD_GAINED_FOCUS:
			m_Focused = true;
			break;
		case APP_CMD_LOST_FOCUS:
			m_Focused = false;
			break;
		case APP_CMD_LOW_MEMORY:
			tell(AppLifecycle::LowMemory);
			break;
		default:
			break;
	}
}

void AndroidWindow::Poll(int timeout)
{
	while (true)
	{
		android_poll_source* source = nullptr;
		const int result = ALooper_pollOnce(timeout, nullptr, nullptr, reinterpret_cast<void**>(&source));
		if (result < 0 && result != ALOOPER_POLL_CALLBACK)
		{
			return; // nothing more
		}
		if (source)
		{
			source->process(m_App, source);
		}
		if (m_App->destroyRequested)
		{
			m_ShouldClose = true;
			return;
		}
		timeout = 0;
	}
}

void AndroidWindow::UpdateSize()
{
	int width = 0, height = 0;
	AndroidApp::GetSurfaceSize(width, height);
	if (width <= 0 || height <= 0 || ((uint32_t)width == m_Width && (uint32_t)height == m_Height))
	{
		return;
	}
	m_Width = (uint32_t)width;
	m_Height = (uint32_t)height;
	if (m_Telling && m_EventCallback)
	{
		WindowResizeEvent event(m_Width, m_Height); // the phone was turned, or the app shares the screen
		m_EventCallback(event);
	}
}

void AndroidWindow::TellLate()
{
	if (m_SurfaceTaken)
	{
		m_SurfaceTaken = false;
		Application::Get()->OnLifecycle(AppLifecycle::SurfaceLost);
		Hold(nullptr);
	}
	if (m_HasWindow && !m_Window) // (another one came meanwhile)
	{
		Hold(m_App->window);
		Application::Get()->OnLifecycle(AppLifecycle::SurfaceCreated);
	}
	if (m_Paused != m_PausedTold)
	{
		m_PausedTold = m_Paused;
		Application::Get()->OnLifecycle(m_Paused ? AppLifecycle::Pause : AppLifecycle::Resume);
	}
}

void AndroidWindow::ProcessEvents()
{
	m_Telling = true;
	TellLate();
	InputBackend::Get().BeginEvents();
	// Off the screen the app waits for the system and uses no processor
	Poll(m_HasWindow ? 0 : -1);
	if (m_HasWindow)
	{
		UpdateSize();
	}
}

void AndroidWindow::SwapBuffers()
{
	m_RendererContext->SwapBuffers();
	if (!m_HasPicture && m_HasWindow)
	{
		m_HasPicture = true;
		AndroidApp::HideLoading();
	}
}

void AndroidWindow::OnUpdate()
{
	ProcessEvents();
	SwapBuffers();
}

void AndroidWindow::SetVSync(bool enabled)
{
	if (m_VSync != enabled)
	{
		if (RHI::Swapchain* swapchain = RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr)
		{
			swapchain->SetVSync(enabled);
		}
	}
	m_VSync = enabled;
}

float AndroidWindow::GetContentScale()
{
	const int32_t density = AConfiguration_getDensity(m_App->config);
	return density > 0 ? (float)density / (float)ACONFIGURATION_DENSITY_MEDIUM : 1.0f;
}

GLFWwindow* AndroidWindow::GetHandle()
{
	return reinterpret_cast<GLFWwindow*>(m_Window);
}
