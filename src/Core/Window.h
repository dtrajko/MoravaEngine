#pragma once

#include "Core/Events/Event.h"
#include "Renderer/Resources/RendererContext.h"
#if defined(GRAPHICS_API_VULKAN)
#endif

#include "Core/CommonValues.h"

#include <glm/glm.hpp>

#include <stdio.h>
#include <functional>
#include <string>
#include <utility>
#include <vector>


struct WindowSpecification
{
	std::string Title = "Untitled";
	uint32_t Width = 1280;
	uint32_t Height = 720;
	bool Decorated = true;
	bool Fullscreen = false;
	// Fullscreen at this size, when the primary monitor has a video mode of it (0: at the monitor's own)
	uint32_t FullscreenWidth = 0, FullscreenHeight = 0;
	bool VSync = true;
	bool Hidden = false; // never shown: a device needs a window (--measure-this-gpu)

	WindowSpecification(std::string title = "Untitled", uint32_t width = 1280, uint32_t height = 720)
	: Title(title), Width(width), Height(height) {}

};

// What a display shows: its size in pixels and its refresh rate in Hz (0: not known)
struct DisplayMode
{
	uint32_t Width = 0, Height = 0;
	int RefreshRate = 0;
};

// A place on the desktop, in the window system's units
struct WindowRect
{
	int X = 0, Y = 0, Width = 0, Height = 0;
};

class Window
{
	/**** BEGIN Window Hazel version - a platform independent Window interface ****/
public:
	using EventCallbackFn = std::function<void(Event&)>;

	virtual ~Window() {};

	virtual void ProcessEvents() = 0;
	virtual void SwapBuffers() = 0;

	virtual uint32_t GetWidth() const = 0;
	virtual uint32_t GetHeight() const = 0;

	virtual std::pair<uint32_t, uint32_t> GetSize() const = 0;
	virtual std::pair<int, int> GetWindowPos() const = 0;

	// Window attributes
	virtual void SetEventCallback(const EventCallbackFn& callback) = 0;
	virtual void SetVSync(bool enabled) = 0;
	virtual bool IsVSync() const = 0;

	virtual void Maximize() = 0;

	virtual const std::string& GetTitle() const = 0;
	virtual void SetTitle(std::string title) = 0;

	virtual void SetInputMode(bool cursorEnabled) = 0;

	// The window of the current renderer API: a GLFWWindow (OpenGL, Vulkan; every desktop), an AndroidWindow or a DX11Window (Windows)
	static Window* Create(const WindowSpecification& windowSpecification = WindowSpecification());

	/**** END Window Hazel version - a platform independent Window interface ****/

	// The window has the keyboard's input
	virtual bool IsInFocus() = 0;
	virtual void SetInFocus(bool inFocus) = 0;

	virtual void OnUpdate() = 0;

	// Methods used by MoravaEngine classes
	// The GLFW window (nullptr: the window isn't a GLFW one, as DirectX 11's; Android: its ANativeWindow in this type, to pass on only)
	virtual GLFWwindow* GetHandle() = 0;
	virtual GLFWwindow* GetNativeWindow() = 0; // an alias/synonim of GetHandle
	virtual bool* getKeys() = 0;
	virtual bool* getMouseButtons() = 0;
	virtual bool IsMouseButtonClicked(int mouseButton) = 0;
	virtual float GetMouseX() const = 0;
	virtual float GetMouseY() const = 0;
	virtual float getXChange() = 0;
	virtual float getYChange() = 0;
	virtual float getXMouseScrollOffset() = 0;
	virtual float getYMouseScrollOffset() = 0;
	virtual void SetShouldClose(bool shouldClose) = 0;
	virtual void SetCursorDisabled() = 0;
	virtual void SetCursorNormal() = 0;
	virtual void SetCursorCaptured(bool captured) = 0; // hide and lock the cursor, read raw mouse motion (e.g. while rotating the camera)
	virtual bool GetShouldClose() = 0;

	// The window covers the monitor it is on (at the monitor's resolution, no title bar); false: back to its place and
	// size before (maximized again if it was)
	virtual void SetFullscreen(bool fullscreen) = 0;
	virtual bool IsFullscreen() = 0;
	virtual void Minimize() {} // (a phone's: the home screen comes, the app stays in the background)

	// The display the window is on: its fullscreen one, else the one most of the window covers. What a window that always
	// fills its display (a phone's) has are these defaults: one display with one mode, and no other place to be
	virtual const void* GetDisplay() { return nullptr; } // which one, to notice when it changes
	virtual DisplayMode GetDisplayMode() { return { GetWidth(), GetHeight(), 0 }; } // the one in use
	virtual std::vector<DisplayMode> GetDisplayModes() { return { GetDisplayMode() }; } // (asks the system: not each frame)
	virtual WindowRect GetDisplayWorkArea() { return { 0, 0, (int)GetWidth(), (int)GetHeight() }; } // the display without its taskbar
	// Fullscreen on that display in one of its modes; out of fullscreen (or moved) to a place, not maximized
	virtual void SetFullscreenMode(const DisplayMode& mode) {}
	virtual void SetWindowed(const WindowRect& rect) {}
	// The window's title bar and edges: left, top, right, bottom
	virtual glm::ivec4 GetFrameSize() { return glm::ivec4(0); }
	// Its size in pixels: more than GetSize's units on a Retina display
	virtual std::pair<uint32_t, uint32_t> GetFramebufferSize() { return GetSize(); }
	virtual float GetContentScale() { return 1.0f; } // pixels per point: 1.5 at Windows' 150%

	virtual void SetEventLogging(bool enabled) = 0;
	virtual const bool GetEventLogging() const = 0;

	virtual Ref<RendererContext> GetRenderContext() = 0;

};
