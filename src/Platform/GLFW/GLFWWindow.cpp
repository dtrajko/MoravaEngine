#include "Platform/GLFW/GLFWWindow.h"

#include "Core/Events/KeyEvent.h"
#include "Core/Events/MouseEvent.h"
#include "Core/Events/ApplicationEvent.h"
#if defined(GRAPHICS_API_VULKAN)
#include "RHI/RHIDevice.h"
#include <vulkan/vulkan.h> // (before GLFW: glfwInitVulkanLoader)
#endif

#include "Core/Application.h"
#include "Core/Log.h"

#include "Input/InputSystem.h"

#include "Renderer/Resources/RendererAPI.h"
#include "Legacy/Renderer/RendererBasic.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

// --background (test runs): the window stays behind the others and is never activated
static bool IsInBackground()
{
	return Application::Get()->GetCommandLine().Background;
}

GLFWWindow::GLFWWindow(const WindowSpecification& windowSpecification)
	: m_Specification(windowSpecification)
{
	m_EventLoggingEnabled = false;

	Init();
}

GLFWWindow::~GLFWWindow()
{
	Shutdown();
}

static void GLFWErrorCallback(int error, const char* description)
{
	Log::GetLogger()->error("GLFW Error ({0}) : {1}", error, description);
}

static bool s_GLFWInitialized = false;

// Linux in WSL (WSLg): windows and the mouse reach Windows through Remote Desktop, which changes what works best
static bool RunningInWSL()
{
#if defined(__linux__)
	return std::getenv("WSL_DISTRO_NAME") != nullptr;
#else
	return false;
#endif
}

void GLFWWindow::Init()
{
	m_Data.Title = m_Specification.Title;
	m_Data.Width = m_Specification.Width;
	m_Data.Height = m_Specification.Height;

	xChange = 0.0f;
	yChange = 0.0f;
	xChangeReset = 0.0f;
	yChangeReset = 0.0f;
	m_CursorIgnoreLimit = 0.0f; // no dead zone: small movements count, they are summed per frame

	for (size_t i = 0; i < 1024; i++) {
		keys[i] = false;
		keys_prev[i] = false;
	}

	for (size_t i = 0; i < 32; i++) {
		buttons[i] = false;
		buttons_prev[i] = false;
	}

	mouseFirstMoved = true;
	mouseCursorAboveWindow = false;

	Log::GetLogger()->info("[Window] Application working directory: {}", std::filesystem::current_path().string());
	Log::GetLogger()->info("[Window] Creating window - title: '{0}', size: [{1}x{2}]", m_Specification.Title, m_Specification.Width, m_Specification.Height);

	InitGLFW(m_Specification);

	m_Data.VSync = m_Specification.VSync; // (the RHI's swapchain is made with it)
	m_RendererContext = RendererContext::Create(this);
	m_RendererContext->Init();

	RendererBasic::SetRendererContext(m_RendererContext);

	SetVSync(m_Specification.VSync);

	RendererBasic::EnableDepthTest();
	RendererBasic::SetViewportSize(m_Data.Width, m_Data.Height);

	// The old MoravaEngine method of handling events
	// not working with the new Hazel GLFW callbacks

	// SetCallbacks();
}

void GLFWWindow::InitGLFW(const WindowSpecification& props)
{
	// Initialize GLFW
	if (!s_GLFWInitialized)
	{
		// TODO: glfwTerminate on system shutdown

#if defined(__linux__)
		// In WSL (WSLg) a Wayland window gets libdecor's frame: only a close button, edges that don't resize, and a
		// shadow that stays behind when Windows maximizes the window. An X11 window gets Weston's full frame
		// (minimize, maximize, close, resizable). Native Linux stays on GLFW's choice (Wayland on a Wayland desktop).
		if (RunningInWSL() && std::getenv("DISPLAY") && glfwPlatformSupported(GLFW_PLATFORM_X11))
		{
			glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
		}
#endif

#if defined(GRAPHICS_API_VULKAN)
		// GLFW's Vulkan functions (surface, instance extensions) through the loader the engine is linked with. On its own GLFW
		// opens libvulkan by name, only from the system's library folders: on macOS the loader is in Homebrew's or the SDK's
		glfwInitVulkanLoader(vkGetInstanceProcAddr);
#endif

		// Initialize GLFW
		if (!glfwInit())
		{
			glfwTerminate();
			std::string msg = "GLFWWindow: GLFW initialization failed!";
			Log::GetCoreLogger()->error(msg);
			throw std::runtime_error(msg);
		}

		glfwSetErrorCallback(GLFWErrorCallback);
		s_GLFWInitialized = true;

		const int platform = glfwGetPlatform();
		Log::GetLogger()->info("GLFW initialized (platform: {0}).",
			platform == GLFW_PLATFORM_WIN32 ? "Win32" : platform == GLFW_PLATFORM_COCOA ? "Cocoa" :
			platform == GLFW_PLATFORM_WAYLAND ? "Wayland" : platform == GLFW_PLATFORM_X11 ? "X11" : "other");
	}

	// Setup GLFW window properties
	glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

	// OpenGL version
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);

	// Core profile = No backwards compatibility
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	// Allow forward compatibility
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);

	if (RendererAPI::Current() == RendererAPIType::Vulkan)
	{
		glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	}

	// Enable MSAA (multisample anti-aliasing). OpenGL has multisampling on from the start of a context.
	glfwWindowHint(GLFW_SAMPLES, 4);

	const bool background = IsInBackground();
	if (background)
	{
		glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
		glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
#if defined(_WIN32)
		glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE); // shown below, at the bottom of the others
#endif
	}
	if (m_Specification.Hidden)
	{
		glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	}

	if (m_Specification.Fullscreen && !background)
	{
		GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor();
		const GLFWvidmode* mode = glfwGetVideoMode(primaryMonitor);
		// A size asked for: the monitor's mode of that size with the highest refresh rate
		int count = 0;
		const GLFWvidmode* modes = props.FullscreenWidth > 0 ? glfwGetVideoModes(primaryMonitor, &count) : nullptr;
		for (int i = 0; i < count; i++)
		{
			const bool size = (uint32_t)modes[i].width == props.FullscreenWidth && (uint32_t)modes[i].height == props.FullscreenHeight;
			const bool better = (uint32_t)mode->width != props.FullscreenWidth || (uint32_t)mode->height != props.FullscreenHeight ||
				modes[i].refreshRate > mode->refreshRate;
			if (size && better)
			{
				mode = &modes[i];
			}
		}
		m_Data.Width = (uint32_t)mode->width;
		m_Data.Height = (uint32_t)mode->height;
		glfwWindowHint(GLFW_REFRESH_RATE, mode->refreshRate);
		m_GLFW_Window = glfwCreateWindow(mode->width, mode->height, m_Data.Title.c_str(), primaryMonitor, nullptr);
	}
	else
	{
		m_GLFW_Window = glfwCreateWindow((int)m_Data.Width, (int)m_Data.Height, m_Data.Title.c_str(), nullptr, nullptr);
	}

	if (!m_GLFW_Window)
	{
		glfwTerminate();
		throw std::runtime_error("GLFW Window creation failed!");
	}

#if defined(_WIN32)
	if (background)
	{
		SetWindowPos(glfwGetWin32Window(m_GLFW_Window), HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}
#endif

	// Set context for GLEW to use
	glfwSetWindowUserPointer(m_GLFW_Window, &m_Data);

	// GLFW event callbacks
	SetCallbacksHazelDev();
}

inline std::pair<int, int> GLFWWindow::GetWindowPos() const
{
	int x, y;
	glfwGetWindowPos(m_GLFW_Window, &x, &y);
	return { x, y };
}

// GLFW keeps a fullscreen window above all others. Paused in a debugger it can't react any more: the debugger, the Task
// Manager and everything else on that monitor would stay hidden behind it. So under a debugger it is an ordinary window
// of the monitor's size (checked each frame: GLFW puts it on top again when it comes back from being minimized)
void GLFWWindow::KeepBelowDebugger()
{
#if defined(_WIN32)
	if (IsDebuggerPresent() && IsFullscreen())
	{
		const HWND window = glfwGetWin32Window(m_GLFW_Window);
		if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
		{
			SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		}
	}
#endif
}

void GLFWWindow::ProcessEvents()
{
	// Mouse movement is summed per frame: start from zero, then the cursor callbacks add this frame's movement
	xChange = 0.0f;
	yChange = 0.0f;

	InputBackend::Get().BeginEvents();
	glfwPollEvents();
	KeepBelowDebugger();

	//ImGuiMouseCursor imgui_cursor = ImGui::GetMouseCursor();
	//glfwSetCursor(m_GLFW_Window, m_ImGuiMouseCursors[imgui_cursor] ? m_ImGuiMouseCursors[imgui_cursor] : m_ImGuiMouseCursors[ImGuiMouseCursor_Arrow]);
	if (!m_CursorCaptured && !InputSystem::IsMouseCapturedIn(m_GLFW_Window)) // the camera's drag or the game holds it
	{
		glfwSetInputMode(m_GLFW_Window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
	}
}

void GLFWWindow::SwapBuffers()
{
	m_RendererContext->SwapBuffers();

	// m_SwapChain.Present();
}

void GLFWWindow::SetVSync(bool enabled)
{
	if (RendererAPI::Current() == RendererAPIType::OpenGL)
	{
		if (enabled) {
			glfwSwapInterval(1);
		}
		else {
			glfwSwapInterval(0);
		}
	}
#if defined(GRAPHICS_API_VULKAN)
	else if (RendererAPI::Current() == RendererAPIType::Vulkan && m_Data.VSync != enabled)
	{
		if (RHI::Swapchain* swapchain = RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr)
		{
			swapchain->SetVSync(enabled); // the present mode is the swapchain's: it is made again
		}
	}
#endif

	m_Data.VSync = enabled;
}

bool GLFWWindow::IsVSync() const
{
	return m_Data.VSync;
}

void GLFWWindow::Maximize()
{
	if (!IsInBackground()) // (it would activate the window)
	{
		glfwMaximizeWindow(m_GLFW_Window);
	}
}

void GLFWWindow::SetTitle(std::string title)
{
	m_Data.Title = title;
	glfwSetWindowTitle(m_GLFW_Window, m_Data.Title.c_str());
}

void GLFWWindow::SetEventCallback(const EventCallbackFn& callback)
{
	m_Data.EventCallback = callback;
}

void GLFWWindow::Shutdown()
{
	glfwDestroyWindow(m_GLFW_Window);
	glfwTerminate();
	s_GLFWInitialized = false;
}

int GLFWWindow::m_ActionPrev;

void GLFWWindow::OnUpdate()
{
	// Get and handle user input events
	// glfwPollEvents(); // TODO: move to GLFWWindow::ProcessEvents()
	ProcessEvents();

	// Swap buffers
	// glfwSwapBuffers(m_GLFW_Window); // TODO: move to GLFWWindow::SwapBuffers() / OpenGLContext::SwapBuffers()

	SwapBuffers();
}

bool GLFWWindow::IsInFocus()
{
	return glfwGetWindowAttrib(m_GLFW_Window, GLFW_FOCUSED) == GLFW_TRUE;
}

GLfloat GLFWWindow::getXChange()
{
	float theChange = 0.0f;
	if (std::abs(xChange) > m_CursorIgnoreLimit) {
		theChange = xChange;
	}
	return theChange;
}

GLfloat GLFWWindow::getYChange()
{
	float theChange = 0.0f;
	if (std::abs(yChange) > m_CursorIgnoreLimit) {
		theChange = yChange;
	}
	return theChange;
}

float GLFWWindow::getXMouseScrollOffset()
{
	float theOffset = xMouseScrollOffset;
	xMouseScrollOffset = 0.0f;
	return theOffset;
}

float GLFWWindow::getYMouseScrollOffset()
{
	float theOffset = yMouseScrollOffset;
	yMouseScrollOffset = 0.0f;
	return theOffset;
}

void GLFWWindow::SetCursorDisabled()
{
	glfwSetInputMode(m_GLFW_Window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
}

void GLFWWindow::SetCursorNormal()
{
	glfwSetInputMode(m_GLFW_Window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
}

void GLFWWindow::SetCursorCaptured(bool captured)
{
	if (captured == m_CursorCaptured || IsInBackground()) return;
	m_CursorCaptured = captured;

	// In WSL the pointer can't be locked and its raw motion arrives distorted (too large, with vertical motion
	// that didn't happen): hide the cursor only and take the motion from its positions. The rotation then stops
	// where the hidden cursor reaches the screen edge.
	if (RunningInWSL())
	{
		glfwSetInputMode(m_GLFW_Window, GLFW_CURSOR, captured ? GLFW_CURSOR_HIDDEN : GLFW_CURSOR_NORMAL);
		mouseFirstMoved = true;
		return;
	}

	// Disabled cursor: hidden and locked, movement keeps being reported without screen edges.
	// When it is re-enabled, GLFW puts the cursor back where it was when the capture started.
	glfwSetInputMode(m_GLFW_Window, GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);

	// Raw motion bypasses the OS pointer acceleration (only used while the cursor is disabled)
	if (glfwRawMouseMotionSupported())
	{
		glfwSetInputMode(m_GLFW_Window, GLFW_RAW_MOUSE_MOTION, captured ? GLFW_TRUE : GLFW_FALSE);
	}

	// The cursor position jumps when the mode changes; start measuring movement again from the next position
	mouseFirstMoved = true;
}

void GLFWWindow::SetFullscreen(bool fullscreen)
{
	if (fullscreen == IsFullscreen() || IsInBackground())
	{
		return;
	}
	if (fullscreen)
	{
		// On the monitor the window is on, at the monitor's own resolution
		m_RestoreMaximized = glfwGetWindowAttrib(m_GLFW_Window, GLFW_MAXIMIZED) == GLFW_TRUE;
		if (m_RestoreMaximized)
		{
			glfwRestoreWindow(m_GLFW_Window); // its place and size before it was maximized
		}
		glfwGetWindowPos(m_GLFW_Window, &m_RestoreX, &m_RestoreY);
		glfwGetWindowSize(m_GLFW_Window, &m_RestoreWidth, &m_RestoreHeight);
		GLFWmonitor* target = FindMonitor();
		const GLFWvidmode* mode = glfwGetVideoMode(target);
		if (!mode)
		{
			return;
		}
		glfwSetWindowMonitor(m_GLFW_Window, target, 0, 0, mode->width, mode->height, mode->refreshRate);
		Log::GetLogger()->info("Window: fullscreen, {0}x{1}", mode->width, mode->height);
	}
	else
	{
		glfwSetWindowMonitor(m_GLFW_Window, nullptr, m_RestoreX, m_RestoreY, m_RestoreWidth, m_RestoreHeight, 0);
		if (m_RestoreMaximized)
		{
			glfwMaximizeWindow(m_GLFW_Window);
		}
		Log::GetLogger()->info("Window: back from fullscreen");
	}
}

bool GLFWWindow::IsFullscreen()
{
	return glfwGetWindowMonitor(m_GLFW_Window) != nullptr;
}

GLFWmonitor* GLFWWindow::FindMonitor()
{
	if (GLFWmonitor* monitor = glfwGetWindowMonitor(m_GLFW_Window))
	{
		return monitor;
	}
	int x = 0, y = 0, width = 0, height = 0;
	glfwGetWindowPos(m_GLFW_Window, &x, &y);
	glfwGetWindowSize(m_GLFW_Window, &width, &height);
	int count = 0;
	GLFWmonitor** monitors = glfwGetMonitors(&count);
	GLFWmonitor* best = glfwGetPrimaryMonitor();
	long long bestArea = 0;
	for (int i = 0; i < count; i++)
	{
		const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
		if (!mode)
		{
			continue;
		}
		int mx = 0, my = 0;
		glfwGetMonitorPos(monitors[i], &mx, &my);
		const long long overlapX = std::max(0, std::min(x + width, mx + mode->width) - std::max(x, mx));
		const long long overlapY = std::max(0, std::min(y + height, my + mode->height) - std::max(y, my));
		if (overlapX * overlapY > bestArea)
		{
			bestArea = overlapX * overlapY;
			best = monitors[i];
		}
	}
	return best;
}

const void* GLFWWindow::GetDisplay()
{
	return FindMonitor();
}

static DisplayMode ToDisplayMode(const GLFWvidmode* mode)
{
	return mode ? DisplayMode{ (uint32_t)mode->width, (uint32_t)mode->height, mode->refreshRate } : DisplayMode();
}

DisplayMode GLFWWindow::GetDisplayMode()
{
	GLFWmonitor* monitor = FindMonitor();
	return ToDisplayMode(monitor ? glfwGetVideoMode(monitor) : nullptr);
}

std::vector<DisplayMode> GLFWWindow::GetDisplayModes()
{
	GLFWmonitor* monitor = FindMonitor();
	int count = 0;
	const GLFWvidmode* modes = monitor ? glfwGetVideoModes(monitor, &count) : nullptr;
	std::vector<DisplayMode> result;
	for (int i = 0; i < count; i++)
	{
		result.push_back(ToDisplayMode(&modes[i]));
	}
	return result;
}

WindowRect GLFWWindow::GetDisplayWorkArea()
{
	WindowRect area;
	if (GLFWmonitor* monitor = FindMonitor())
	{
		glfwGetMonitorWorkarea(monitor, &area.X, &area.Y, &area.Width, &area.Height);
	}
	return area;
}

void GLFWWindow::SetFullscreenMode(const DisplayMode& mode)
{
	GLFWmonitor* monitor = FindMonitor();
	if (monitor && !IsInBackground())
	{
		glfwSetWindowMonitor(m_GLFW_Window, monitor, 0, 0, (int)mode.Width, (int)mode.Height, mode.RefreshRate);
	}
}

void GLFWWindow::SetWindowed(const WindowRect& rect)
{
	if (glfwGetWindowAttrib(m_GLFW_Window, GLFW_MAXIMIZED) == GLFW_TRUE)
	{
		glfwRestoreWindow(m_GLFW_Window);
	}
	glfwSetWindowMonitor(m_GLFW_Window, nullptr, rect.X, rect.Y, rect.Width, rect.Height, GLFW_DONT_CARE);
}

glm::ivec4 GLFWWindow::GetFrameSize()
{
	glm::ivec4 frame(0);
	glfwGetWindowFrameSize(m_GLFW_Window, &frame.x, &frame.y, &frame.z, &frame.w);
	return frame;
}

std::pair<uint32_t, uint32_t> GLFWWindow::GetFramebufferSize()
{
	int width = 0, height = 0;
	glfwGetFramebufferSize(m_GLFW_Window, &width, &height);
	return { (uint32_t)std::max(width, 0), (uint32_t)std::max(height, 0) };
}

float GLFWWindow::GetContentScale()
{
	float x = 1.0f, y = 1.0f;
	glfwGetWindowContentScale(m_GLFW_Window, &x, &y);
	return y;
}

bool GLFWWindow::GetShouldClose()
{
	return glfwWindowShouldClose(m_GLFW_Window);
}

bool GLFWWindow::IsMouseButtonClicked(int mouseButton)
{
	bool result = buttons[mouseButton] && !buttons_prev[mouseButton];
	buttons_prev[mouseButton] = buttons[mouseButton];
	return result;
}

bool GLFWWindow::IsMouseButtonReleased(int mouseButton)
{
	bool result = !buttons[mouseButton] && buttons_prev[mouseButton];
	buttons_prev[mouseButton] = buttons[mouseButton];
	return result;
}

void GLFWWindow::SetShouldClose(bool shouldClose)
{
	glfwSetWindowShouldClose(m_GLFW_Window, shouldClose);
}


void GLFWWindow::SetInputMode(bool cursorEnabled)
{
	if (cursorEnabled)
		glfwSetInputMode(m_GLFW_Window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
	else
		glfwSetInputMode(m_GLFW_Window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
}

/****
 * Obsolete after adding GLFW callbacks to Init() method
 *
void GLFWWindow::SetCallbacks()
{
	glfwSetKeyCallback(m_GLFW_Window, KeyCallback);
	glfwSetCharCallback(m_GLFW_Window, CharCallback);
	glfwSetCursorPosCallback(m_GLFW_Window, CursorPosCallback);
	glfwSetMouseButtonCallback(m_GLFW_Window, MouseButtonCallback);
	glfwSetCursorEnterCallback(m_GLFW_Window, CursorEnterCallback);
	glfwSetWindowSizeCallback(m_GLFW_Window, WindowSizeCallback);
	glfwSetWindowCloseCallback(m_GLFW_Window, WindowCloseCallback);
	glfwSetScrollCallback(m_GLFW_Window, ScrollCallback);
}
****/

void GLFWWindow::SetCallbacksHazelDev()
{
	// Set GLFW callbacks (Handle Key and Mouse input)
	glfwSetWindowSizeCallback(m_GLFW_Window, [](GLFWwindow* window, int width, int height)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			data.Width = width;
			data.Height = height;
			WindowResizeEvent event(width, height);
			data.EventCallback(event);

			// Support for the old way of handling events
			WindowSizeCallback(window, width, height);
		});

	glfwSetWindowCloseCallback(m_GLFW_Window, [](GLFWwindow* window)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			WindowCloseEvent event;
			data.EventCallback(event);

			// Support for the old way of handling events
			WindowCloseCallback(window);
		});

	glfwSetKeyCallback(m_GLFW_Window, [](GLFWwindow* window, int key, int scancode, int action, int mods)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			switch (action)
			{
			case GLFW_PRESS:
			{
				InputBackend::Get().NoteKeyPress(window, key); // the game's keys
				KeyPressedEvent event(key, 0);
				data.EventCallback(event);
				break;
			}
			case GLFW_RELEASE:
			{
				KeyReleasedEvent event(key);
				data.EventCallback(event);
				break;
			}
			case GLFW_REPEAT:
			{
				KeyPressedEvent event(key, 1);
				data.EventCallback(event);
				break;
			}
			}

			// Support for the old way of handling events
			KeyCallback(window, key, scancode, action, mods);
		});

	glfwSetCharCallback(m_GLFW_Window, [](GLFWwindow* window, unsigned int codepoint)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			KeyTypedEvent event(codepoint);
			data.EventCallback(event);

			// Support for the old way of handling events
			CharCallback(window, codepoint);
		});

	glfwSetMouseButtonCallback(m_GLFW_Window, [](GLFWwindow* window, int button, int action, int mods)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			switch (action)
			{
			case GLFW_PRESS:
			{
				InputBackend::Get().NoteMousePress(window, button); // the game's buttons
				MouseButtonPressedEvent event(button);
				data.EventCallback(event);
				break;
			}
			case GLFW_RELEASE:
			{
				MouseButtonReleasedEvent event(button);
				data.EventCallback(event);
				break;
			}
			}

			// Support for the old way of handling events
			MouseButtonCallback(window, button, action, mods);
		});

	glfwSetScrollCallback(m_GLFW_Window, [](GLFWwindow* window, double xoffset, double yoffset)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			MouseScrolledEvent event((float)xoffset, (float)yoffset);
			data.EventCallback(event);
			InputBackend::Get().NoteMouseWheel((float)yoffset); // the game's MouseWheel bindings

			// Support for the old way of handling events
			ScrollCallback(window, xoffset, yoffset);
		});

	glfwSetCursorPosCallback(m_GLFW_Window, [](GLFWwindow* window, double xpos, double ypos)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			MouseMovedEvent event((float)xpos, (float)ypos);
			data.EventCallback(event);

			// Support for the old way of handling events
			CursorPosCallback(window, xpos, ypos);
		});

	glfwSetCursorEnterCallback(m_GLFW_Window, [](GLFWwindow* window, int entered)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			// TODO

			// Support for the old way of handling events
			CursorEnterCallback(window, entered);
		});
}

void GLFWWindow::KeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods)
{
	GLFWWindow* theWindow = static_cast<GLFWWindow*>(Application::Get()->GetWindow());

	if (theWindow->m_EventLoggingEnabled) {
		Log::GetLogger()->debug("GLFWWindow::KeyCallback(key {0}, scancode {1}, action {2}, mods {3})", key, scancode, action, mods);
	}

	if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
	{
		// glfwSetWindowShouldClose(window, GL_TRUE);
		theWindow->SetCursorNormal();
	}

	if (key >= 0 && key < 1024)
	{
		if (action == GLFW_PRESS)
		{
			theWindow->keys_prev[key] = theWindow->keys[key];
			theWindow->keys[key] = true;
			// printf("Key pressed: %d\n", key);
		}
		else if (action == GLFW_RELEASE)
		{
			theWindow->keys_prev[key] = theWindow->keys[key];
			theWindow->keys[key] = false;
		}
	}
}

void GLFWWindow::CharCallback(GLFWwindow* window, unsigned int codepoint)
{
	// not implemented/used in old MoravaEngine method of handling events
}

void GLFWWindow::CursorPosCallback(GLFWwindow* window, double xpos, double ypos)
{
	GLFWWindow* theWindow = static_cast<GLFWWindow*>(Application::Get()->GetWindow());

	if (theWindow->m_EventLoggingEnabled) {
		Log::GetLogger()->debug("GLFWWindow::CursorPosCallback(xpos {0}, ypos {1})", xpos, ypos);
	}

	theWindow->m_MouseX = (float)xpos;
	theWindow->m_MouseY = (float)ypos;

	if (theWindow->mouseFirstMoved)
	{
		theWindow->lastX = (GLfloat)xpos;
		theWindow->lastY = (GLfloat)ypos;
		theWindow->mouseFirstMoved = false;
	}

	// Add to this frame's movement (several cursor events can arrive within one frame)
	theWindow->xChange += (GLfloat)xpos - theWindow->lastX;
	theWindow->yChange += theWindow->lastY - (GLfloat)ypos;

	theWindow->xChangeReset = theWindow->xChange;
	theWindow->yChangeReset = theWindow->yChange;

	// printf("theWindow->xChange [%.2f] theWindow->yChange [%.2f]\n", theWindow->xChange, theWindow->yChange);

	theWindow->lastX = (GLfloat)xpos;
	theWindow->lastY = (GLfloat)ypos;

	// printf("x:%.2f, y:%.2f\n", theWindow->xChange, theWindow->yChange);
}

void GLFWWindow::MouseButtonCallback(GLFWwindow* window, int button, int action, int mods)
{
	GLFWWindow* theWindow = static_cast<GLFWWindow*>(Application::Get()->GetWindow());

	if (theWindow->m_EventLoggingEnabled) {
		Log::GetLogger()->debug("GLFWWindow::MouseButtonCallback(button {0}, action {1}, mods {2})", button, action, mods);
	}

	if (button >= 0 && button < 32)
	{
		if (action == GLFW_PRESS)
		{
			if (action != m_ActionPrev) {
				theWindow->buttons_prev[button] = theWindow->buttons[button];
				m_ActionPrev = action;
			}

			theWindow->buttons[button] = true;
			// printf("Mouse button pressed: %d\n", button);
		}
		else if (action == GLFW_RELEASE)
		{
			if (action != m_ActionPrev) {
				theWindow->buttons_prev[button] = theWindow->buttons[button];
				m_ActionPrev = action;
			}

			theWindow->buttons[button] = false;
			// printf("Mouse button released: %d\n", button);
		}
	}

	if (theWindow->buttons[GLFW_MOUSE_BUTTON_MIDDLE] && theWindow->mouseCursorAboveWindow)
	{
		theWindow->SetCursorDisabled();
	}
}

void GLFWWindow::CursorEnterCallback(GLFWwindow* window, int entered)
{
	GLFWWindow* theWindow = static_cast<GLFWWindow*>(Application::Get()->GetWindow());

	if (theWindow->m_EventLoggingEnabled) {
		Log::GetLogger()->debug("GLFWWindow::CursorEnterCallback(entered {0})", entered);
	}

	if (entered)
		theWindow->mouseCursorAboveWindow = true;
	else
		theWindow->mouseCursorAboveWindow = false;
}

void GLFWWindow::WindowSizeCallback(GLFWwindow* window, int width, int height)
{
	GLFWWindow* theWindow = static_cast<GLFWWindow*>(Application::Get()->GetWindow());

	if (theWindow->m_EventLoggingEnabled) {
		Log::GetLogger()->debug("GLFWWindow::WindowSizeCallback(width {0}, height {1})", width, height);
	}

	theWindow->m_Data.Width = width;
	theWindow->m_Data.Height = height;
	glViewport(0, 0, width, height);
}

void GLFWWindow::WindowCloseCallback(GLFWwindow* window)
{
	GLFWWindow* theWindow = static_cast<GLFWWindow*>(Application::Get()->GetWindow());

	// not implemented/used in old MoravaEngine method of handling events
}

void GLFWWindow::ScrollCallback(GLFWwindow* window, double xoffset, double yoffset)
{
	GLFWWindow* theWindow = static_cast<GLFWWindow*>(Application::Get()->GetWindow());

	theWindow->xMouseScrollOffset = (float)xoffset;
	theWindow->yMouseScrollOffset = (float)yoffset;
}
