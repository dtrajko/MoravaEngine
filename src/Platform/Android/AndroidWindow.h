#pragma once

#include "Core/Window.h"

#include "Renderer/Resources/RendererContext.h"

struct android_app;
struct ANativeWindow;


/**
 * The application's window on Android: the app's one surface, which always fills the display. The system takes it away when the app
 * leaves the screen and gives another one when it is back; the app's life reaches the application as AppLifecycle events, in
 * ProcessEvents. Its display is Window's default: one, with one mode.
 *
 * VSync is always on: a phone's system shows whole pictures only, at the display's rate, so more of them would only warm it up
 * (--no-vsync: off for a measurement).
 */
class AndroidWindow final : public Window
{
public:
	explicit AndroidWindow(const WindowSpecification& specification);
	~AndroidWindow() override;

	void ProcessEvents() override;
	void SwapBuffers() override;
	void OnUpdate() override;

	uint32_t GetWidth() const override { return m_Width; }
	uint32_t GetHeight() const override { return m_Height; }
	std::pair<uint32_t, uint32_t> GetSize() const override { return { m_Width, m_Height }; }
	std::pair<int, int> GetWindowPos() const override { return { 0, 0 }; }

	void SetEventCallback(const EventCallbackFn& callback) override { m_EventCallback = callback; }
	void SetVSync(bool) override {}
	bool IsVSync() const override { return m_VSync; }

	const std::string& GetTitle() const override { return m_Title; }
	void SetTitle(std::string title) override { m_Title = std::move(title); }

	bool IsInFocus() override { return m_Focused; }
	void SetInFocus(bool) override {}
	void SetShouldClose(bool shouldClose) override { m_ShouldClose = shouldClose; }
	bool GetShouldClose() override { return m_ShouldClose; }
	void SetFullscreen(bool) override {}
	bool IsFullscreen() override { return true; }
	void Minimize() override;
	float GetContentScale() override;
	DisplayMode GetDisplayMode() override { return { m_Width, m_Height, m_RefreshRate }; }

	Ref<RendererContext> GetRenderContext() override { return m_RendererContext; }

	// The ANativeWindow the application draws into (nullptr: the app isn't on the screen), in the type the shared code passes on
	// without looking at it
	GLFWwindow* GetHandle() override;
	GLFWwindow* GetNativeWindow() override { return GetHandle(); }

	// The mouse and keyboard the older scenes ask for: a phone has none
	void Maximize() override {}
	void SetInputMode(bool) override {}
	void SetCursorDisabled() override {}
	void SetCursorNormal() override {}
	void SetCursorCaptured(bool) override {}
	bool* getKeys() override { return m_Keys; }
	bool* getMouseButtons() override { return m_Keys; }
	bool IsMouseButtonClicked(int) override { return false; }
	float GetMouseX() const override { return 0.0f; }
	float GetMouseY() const override { return 0.0f; }
	float getXChange() override { return 0.0f; }
	float getYChange() override { return 0.0f; }
	float getXMouseScrollOffset() override { return 0.0f; }
	float getYMouseScrollOffset() override { return 0.0f; }
	void SetEventLogging(bool enabled) override { m_EventLogging = enabled; }
	const bool GetEventLogging() const override { return m_EventLogging; }

private:
	static void OnCommand(android_app* app, int32_t command);
	void HandleCommand(int32_t command);
	void Poll(int timeout); // milliseconds (-1: until something happens); then all there is
	void TellLate();        // the application hears of what happened during long work
	void Hold(ANativeWindow* window); // m_Window
	void UpdateSize();

	android_app* m_App = nullptr;
	// The application's: kept alive until it was told that the surface is gone. The system lets go of its own before, when that happens
	// during long work
	ANativeWindow* m_Window = nullptr;
	EventCallbackFn m_EventCallback;
	Ref<RendererContext> m_RendererContext;
	std::string m_Title;
	uint32_t m_Width = 0, m_Height = 0;
	int m_RefreshRate = 0; // Hz, when the surface came
	bool m_HasWindow = false;
	// The application is told of the events (else the window only keeps what they say: while the application starts, and when the
	// system is answered in the middle of long work, SystemEvents.h)
	bool m_Telling = false;
	bool m_SurfaceTaken = false; // not told yet: the surface the application knows is gone
	bool m_Paused = false, m_PausedTold = false;
	bool m_HasPicture = false; // a frame was shown
	bool m_Focused = true; // (the system says when it is lost)
	bool m_VSync = true;
	bool m_ShouldClose = false;
	bool m_EventLogging = false;
	bool m_Keys[1024] = {}; // never pressed
};
