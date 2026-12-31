#pragma once

#include "Renderer/RenderSettings.h"
#include "Scene/Scene.h"
#include "Renderer/ViewOptions.h"

#include "Renderer/Resources/Camera.h"


/**
 * The scene editor: the scene being edited and its file (New, Open, Save), the panels (Scene Hierarchy, Inspector,
 * Environment, Material Library and Editor, Renderer Stats), the viewport with picking, gizmos and light icons, the
 * selection, the clipboard, and Play mode (Play, Pause, Step, Stop: the game runs in the viewport).
 *
 * It owns the scene, how it is drawn (RenderSettings, saved with the scene) and the view's options; the renderer
 * draws them (Renderer::SetScene) and asks the editor to build its windows (SetUserInterface). Every frame:
 * OnUpdate (before the frame is drawn: what the panels asked for happens, the scene changes), then the renderer's Draw,
 * which calls OnImGuiRender while it records the window's image.
 *
 * Written against the renderer's interface only, with ImGui: no graphics API code (see Renderer's "What the
 * editor asks the renderer").
 */
class Editor
{
public:
	// In main, right after Log::Init: the log also goes to the Console panel, from the first line on
	static void InstallConsole();
	// In main, before the window: View > Vulkan Validation as saved (imgui.ini; on when never set). Off: the editor starts
	// as --no-validation, frame rates as a built game's
	static bool ReadValidationSetting();
	// After the renderer's Init: the startup scene (an environment, a sun and a camera); hands the renderer the scene
	static void Init();
	// Before the renderer's Shutdown: the scene and everything the editor holds on to are released
	static void Shutdown();

	// Before the renderer draws the frame. camera: the editor's camera (the viewport's); frameTime: the last frame's time,
	// in seconds (the game's frame, while it runs)
	static void OnUpdate(Camera* camera, float frameTime);
	// The editor's windows (ImGui), built while the renderer records the window's image
	static void OnImGuiRender();

	// Scene files (.mscene): New and Open ask about unsaved changes and happen at the start of the next frame; Save writes
	// the scene (and its materials with unsaved changes), Save As asks for the file first
	static void NewScene();
	static void OpenScene();
	static void SaveScene();
	static void SaveSceneAs();
	// The GPU was lost: unsaved work is written beside the scene, and the user told, before the editor closes
	static void OnLostGpu();

	// File > Exit, Alt+F4 and the window's close button: stops the game, asks about unsaved changes, then closes the editor
	static void RequestExit();
};
