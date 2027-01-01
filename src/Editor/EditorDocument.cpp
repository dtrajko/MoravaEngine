// The scene as a document: New, Open, Save, Save As, unsaved changes, the File menu's shortcuts and the notifications;
// and the project the scenes belong to: New, Open and Close Project


#include "Renderer/MaterialLibrary.h"
#include "Core/EnginePaths.h"
#include "Renderer/Profiler.h"
#include "Renderer/Renderer.h"
#include "Scene/SceneData.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneSerializer.h"

#include "Core/Application.h"
#include "Core/FileDialogs.h"
#include "Core/Process.h"
#include "Core/Input.h"
#include "Core/MessageDialog.h"
#include "Core/ResourceManager.h"
#include "Core/SafeFile.h"
#include "Core/Util.h"
#include "Core/Math/Ray.h"
#include "ImGui/ImGuiWrapper.h"
#include "Scene/AppScene.h"
#include "Project/Project.h"
#include "Scripting/ScriptProjectFiles.h"

#include "imgui.h"
#include "imgui_internal.h" // BeginDragDropTargetCustom (the Models and Meshes panel as one drop area)
#include "ImGuizmo.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/component_wise.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>


#include "EditorState.h"


using namespace SceneData;

static std::string s_SavedSceneText;          // the scene as last saved, opened or created (unsaved changes: it differs)

// A scene operation requested from the File menu or a shortcut, carried out at the start of the next frame (it replaces
// models and materials the frame may be drawing); each first asks about unsaved changes. The project operations replace
// the scene too.
enum class SceneOperation { None, New, Open, Close, NewProject, OpenProject, CloseProject, Exit };
static SceneOperation s_PendingSceneOperation = SceneOperation::None;
static std::string s_PendingScenePath; // Open: the scene file; NewProject: the folder; OpenProject: the project file
static bool s_SceneOperationConfirmed = false; // the unsaved changes question was answered
static bool s_AskAboutUnsavedChanges = false;  // opens the question (see OnImGuiRenderUnsavedChangesPopup)

// The scene's file: with the editor's view, so it opens as it was seen
static std::string SerializeCurrentScene()
{
	const SceneSerializer::EditorView view = GetEditorView();
	return SceneSerializer::Serialize(s_Scene, s_SceneName, s_RenderSettings, &view);
}

// The scene's text for telling whether it has unsaved changes: without the editor's view, so that looking around isn't
// a change (moving a game camera is)
static std::string SerializeSceneForComparison()
{
	return SceneSerializer::Serialize(s_Scene, s_SceneName, s_RenderSettings);
}

// A short message over the bottom of the window that fades away by itself: what a command did when nothing else on the
// screen shows it (saving a scene that had no changes left looks like nothing happened)
static std::string s_NotificationText;
static bool s_NotificationIsError = false;
static double s_NotificationTime = -1000.0;     // ImGui's time when it appeared
static const double NotificationSeconds = 3.0;  // an error stays twice as long
static const double NotificationFadeSeconds = 0.6;

void ShowNotification(const std::string& text, bool isError)
{
	s_NotificationText = text;
	s_NotificationIsError = isError;
	s_NotificationTime = ImGui::GetTime();
}

void OnImGuiRenderNotification()
{
	const double duration = s_NotificationIsError ? NotificationSeconds * 2.0 : NotificationSeconds;
	const double age = ImGui::GetTime() - s_NotificationTime;
	if (s_NotificationText.empty() || age >= duration)
	{
		return;
	}
	const float alpha = (float)glm::clamp((duration - age) / NotificationFadeSeconds, 0.0, 1.0);
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y - 48.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowBgAlpha(0.9f * alpha);
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 10.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize;
	if (ImGui::Begin("##Notification", nullptr, flags))
	{
		ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
		ImGui::TextColored(s_NotificationIsError ? ImVec4(1.0f, 0.45f, 0.4f, 1.0f) : ImVec4(0.55f, 0.9f, 0.55f, 1.0f), "%s", s_NotificationText.c_str());
	}
	ImGui::End();
	ImGui::PopStyleVar(3);
}

// The current scene's text becomes the "saved" state: no unsaved changes
static void MarkSceneSaved()
{
	s_SavedSceneText = SerializeSceneForComparison();
	s_SceneHasUnsavedChanges = false;
}

// Writes the scene file (its file name made by MakeFileName, with the .mscene extension); its materials with unsaved
// changes are saved first, so the file refers to their saved files
static bool SaveSceneTo(const std::string& requestedPath)
{
	std::filesystem::path path(requestedPath);
	path.replace_filename(MaterialLibrary::MakeFileName(path.stem().string(), "Scene") + SceneSerializer::FileExtension);

	// The parts' materials, and the parents of variants (a variant inherits from its parent's saved file when it is
	// loaded), parents first: a variant's file refers to its parent's file
	std::set<Material*> visited;
	bool materialsOk = true;
	uint32_t savedCount = 0;
	s_Scene.Each<MeshPartComponent>([&](EntityID, MeshPartComponent& part) {
		std::vector<Ref<Material>> chain;
		for (Ref<Material> material = part.Material; material && visited.insert(material.Raw()).second;
			material = MaterialLibrary::GetParent(material))
		{
			chain.push_back(material);
		}
		for (auto it = chain.rbegin(); it != chain.rend(); ++it)
		{
			if ((*it)->HasUnsavedChanges())
			{
				const bool ok = MaterialLibrary::Save(*it);
				materialsOk &= ok;
				savedCount += ok ? 1 : 0;
			}
		}
	});
	if (!materialsOk)
	{
		Log::GetLogger()->warn("Scene: a material could not be saved; the scene refers to it by ID only (see above)");
	}

	const std::string previousName = s_SceneName;
	s_SceneName = path.stem().string();
	const std::string text = SerializeCurrentScene();
	std::error_code error;
	if (!path.parent_path().empty())
	{
		std::filesystem::create_directories(path.parent_path(), error);
	}
	std::string writeError;
	if (!SafeFile::Write(path, text, SafeFile::Format::Text, writeError))
	{
		s_SceneName = previousName;
		Log::GetLogger()->error("Scene could not be saved: {0}", writeError);
		ShowNotification("Scene could not be saved: " + writeError, true);
		return false;
	}

	s_SceneFilePath = ProjectPaths::Normalize(path.string());
	MarkSceneSaved();
	SaveNavMeshWithScene(s_SceneFilePath); // Save As: the navmesh goes along
	const std::string shownPath = ProjectPaths::ToStored(s_SceneFilePath);
	Log::GetLogger()->info("Scene '{0}' saved to '{1}' ({2} entities, {3} material(s) saved with it)", s_SceneName, shownPath,
		s_Scene.GetEntityCount(), savedCount);
	ShowNotification("Scene '" + s_SceneName + "' saved to " + shownPath + (savedCount > 0 ? " (with " + std::to_string(savedCount) +
		(savedCount == 1 ? " material)" : " materials)") : ""), !materialsOk);
	return true;
}

// The open project's scenes folder, else the engine's
static std::string GetScenesFolderForDialog()
{
	const Project* project = Project::GetOpen();
	const std::string folder = project ? project->GetScenesFolder() : std::string(SceneSerializer::ScenesFolder);
	std::error_code error;
	std::filesystem::create_directories(folder, error);
	return std::filesystem::absolute(folder, error).u8string();
}

// Where projects are: Projects in the repository's root (the working directory); none: the dialog's own
static std::string GetProjectsFolderForDialog()
{
	std::error_code error;
	const std::filesystem::path folder = std::filesystem::absolute(PROJECTS_DIR, error).lexically_normal();
	return !error && std::filesystem::is_directory(folder, error) ? folder.u8string() : std::string();
}

std::string GetAssetFolderForDialog()
{
	const Project* project = Project::GetOpen();
	return project ? project->GetAssetFolder() : std::string();
}

void SaveSceneAs()
{
	if (RefusedWhilePlaying("Save"))
	{
		return;
	}
	std::string filepath = FileDialogs::SaveFile({ { "Scene", "mscene" } }, GetScenesFolderForDialog());
	if (!filepath.empty())
	{
		SaveSceneTo(filepath);
	}
}

void SaveSceneOnExit()
{
	if (s_SceneFilePath.empty())
	{
		Log::GetLogger()->warn("--save-scene: the scene was never saved, it has no file to save to");
		return;
	}
	if (SaveSceneTo(s_SceneFilePath))
	{
		Log::GetLogger()->info("--save-scene: '{0}' saved", ProjectPaths::ToStored(s_SceneFilePath));
	}
}

// Nothing can be drawn any more, so nothing can be asked in the editor's windows: the scene's file stays as it is, and what
// isn't in it goes beside it. The same for the materials that have a file of their own
void SaveRecoveredScene()
{
	// A name that no file has yet: <name>_Recovered, _Recovered_2, ...
	const auto findFreePath = [](const std::filesystem::path& folder, const std::string& name, const std::string& extension)
	{
		std::error_code code;
		std::filesystem::path path = folder / (name + "_Recovered" + extension);
		for (int i = 2; std::filesystem::exists(path, code); i++)
		{
			path = folder / (name + "_Recovered_" + std::to_string(i) + extension);
		}
		return path;
	};
	std::string message = "The graphics card stopped responding, so the editor has to close.";
	const std::string text = IsPlaying() ? GetEditedSceneText() : SerializeSceneForComparison();
	if (!text.empty() && text != s_SavedSceneText) // (compared now: s_SceneHasUnsavedChanges follows a change a moment later)
	{
		const Project* project = Project::GetOpen();
		const std::filesystem::path folder = !s_SceneFilePath.empty() ? std::filesystem::path(s_SceneFilePath).parent_path() :
			std::filesystem::path(project ? project->GetScenesFolder() : std::string(SceneSerializer::ScenesFolder));
		const std::filesystem::path path = findFreePath(folder, MaterialLibrary::MakeFileName(s_SceneName, "Scene"), SceneSerializer::FileExtension);
		std::string error;
		message += SafeFile::Write(path, text, SafeFile::Format::Text, error) ?
			"\n\nThe scene's unsaved changes are in a new file; the scene itself is as you last saved it:\n" + path.generic_string() :
			"\n\nThe scene's unsaved changes could not be saved: " + error;
	}
	uint32_t materials = 0;
	const std::vector<Ref<Material>> library = MaterialLibrary::GetMaterials(); // (a copy: Save may change the list)
	for (const Ref<Material>& material : library)
	{
		const std::filesystem::path file(material->GetFilePath());
		if (!file.empty() && material->HasUnsavedChanges())
		{
			materials += MaterialLibrary::Save(material, findFreePath(file.parent_path(), file.stem().string(), file.extension().string()).string()) ? 1 : 0;
		}
	}
	if (materials > 0)
	{
		message += "\n\nChanged materials saved in new files beside their own (..._Recovered): " + std::to_string(materials) + ".";
	}
	message += "\n\nThis can happen when the card gets too hot or too little power, or when its driver has a fault. The log has what is known.";
	Log::GetLogger()->critical("{0}", message);
	const ApplicationCommandLine& commandLine = Application::Get()->GetCommandLine();
	if (!commandLine.Background && commandLine.ExitAfterSeconds <= 0.0f)
	{
		MessageDialog::ShowError("Morava Editor", message);
	}
}

void SaveScene()
{
	if (RefusedWhilePlaying("Save"))
	{
		return;
	}
	if (s_SceneFilePath.empty())
	{
		SaveSceneAs();
	}
	else
	{
		SaveSceneTo(s_SceneFilePath);
	}
}

// What refers to the scene's entities, after its content was cleared or replaced
void ForgetSceneEntities()
{
	CloseAnimationPreview();
	s_EditorSelection.SetPrimary(NoEntity);
	s_PendingRemoveEntities.clear();
	s_RenamingEntity = NoEntity;
	Renderer::OnSceneReplaced(); // what the probes captured belongs to the scene that went
	s_SunRotationSynced = false; // the next scene's rotation is where its sun follows the environment from
}

// Everything of the current scene goes (the GPU idle first: its models may be in flight)
static void ClearScene()
{
	Renderer::WaitIdle();
	s_Scene.Clear();
	ForgetSceneEntities();
}

static void NewSceneNow()
{
	ClearScene();
	// The environment's settings back to their defaults (the map stays: loading it again would take a while)
	CreateEnvironmentEntity();
	CreateSunEntity();
	CreateCameraAtView(); // a game camera where the editor looks from
	s_PendingSunAlign = true; // the sun on the map's sun, as at startup
	s_SceneFilePath.clear();
	SetNavMeshSceneFile(std::string());
	s_SceneName = "Untitled";
	ExtractLights();
	ExtractWater();
	if (Renderer::HasEnvironmentMap())
	{
		// The sun first, then the scene counts as saved: a new scene has no unsaved changes
		AlignSunToEnvironment();
		s_PendingSunAlign = false;
	}
	MarkSceneSaved();
	Log::GetLogger()->info("New scene");
}

// Without a scene the editor would have nothing to show: the empty one takes its place, as when the editor starts
static void CloseSceneNow()
{
	Log::GetLogger()->info("Scene '{0}' closed", s_SceneName);
	NewSceneNow();
}

static bool OpenSceneNow(const std::string& filepath)
{
	const auto openStart = std::chrono::steady_clock::now();
	// The open scene's models may still be drawn by frames in flight
	Renderer::WaitIdle();
	std::string name, error;
	RenderSettings settings;
	std::optional<SceneSerializer::EditorView> savedView;
	if (!SceneLoader::Open(filepath, s_Scene, name, settings, error, &savedView))
	{
		Log::GetLogger()->error("Scene '{0}' could not be opened: {1}", filepath, error);
		return false;
	}
	ForgetSceneEntities();

	// A scene always has an environment and a sun
	if (s_Scene.FindFirst<EnvironmentComponent>() == NoEntity)
	{
		CreateEnvironmentEntity();
	}
	if (s_Scene.FindFirst<SunComponent>() == NoEntity)
	{
		CreateSunEntity();
	}
	// The editor's view as the scene was saved with it; a scene saved before 6.3 is seen from its game camera (which was
	// the editor's view then). A scene without a game camera keeps none: Play shows the editor's view
	if (savedView)
	{
		SetEditorView(*savedView);
	}
	else if (const EntityID camera = FindPrimaryCamera(s_Scene); camera != NoEntity)
	{
		SceneSerializer::EditorView view;
		const TransformComponent& transform = s_Scene.Get<TransformComponent>(camera);
		view.Translation = transform.Translation;
		view.Rotation = transform.Rotation;
		view.FieldOfView = s_Scene.Get<CameraComponent>(camera).FieldOfView;
		SetEditorView(view);
	}
	// The saved sun stays as it is: a map loaded for the scene doesn't turn it to the map's sun
	const EnvironmentComponent& environment = s_Scene.Get<EnvironmentComponent>(s_Scene.FindFirst<EnvironmentComponent>());
	s_PendingSunAlign = false;
	s_KeepSunOnNextEnvironmentLoad = !environment.FilePath.empty() && environment.FilePath != Renderer::GetEnvironmentMapFile();

	s_RenderSettings = settings;
	s_SceneName = name;
	s_SceneFilePath = ProjectPaths::Normalize(filepath);
	SetNavMeshSceneFile(s_SceneFilePath);
	ExtractEnvironment();
	ExtractLights();
	ExtractWater();
	CompletePrefabLinksOfOpenedScene();
	MarkSceneSaved();
	const auto prefabsStart = std::chrono::steady_clock::now();
	// After it counts as saved: instances brought up to date are a change of the scene (its file has the old ones)
	UpdatePrefabInstancesOfOpenedScene();
	const auto openEnd = std::chrono::steady_clock::now();
	Log::GetLogger()->info("Scene '{0}' opened from '{1}': {2} entities, {3:.0f} ms (prefab instances {4:.0f} ms)", s_SceneName,
		ProjectPaths::ToStored(s_SceneFilePath), s_Scene.GetEntityCount(),
		std::chrono::duration<double, std::milli>(openEnd - openStart).count(), std::chrono::duration<double, std::milli>(openEnd - prefabsStart).count());
	return true;
}

// The editor window's title, with the open project's name after it
static void ShowProjectInWindowTitle()
{
	static std::string s_TitleWithoutProject;
	Window* window = Application::Get()->GetWindow();
	if (s_TitleWithoutProject.empty())
	{
		s_TitleWithoutProject = window->GetTitle();
	}
	const Project* project = Project::GetOpen();
	window->SetTitle(project ? s_TitleWithoutProject + " - " + project->Name : s_TitleWithoutProject);
}

static bool OpenProjectNow(const std::string& filepath)
{
	Project project;
	std::string error;
	if (!Project::Load(filepath, project, error))
	{
		Log::GetLogger()->error("Project '{0}' could not be opened: {1}", filepath, error);
		ShowNotification("Project could not be opened: " + error, true);
		return false;
	}
	Project::SetOpen(project);
	ShowProjectInWindowTitle();
	GameSystems::LoadScripts();
	return true;
}

// The open project's start scene (a new scene when it has none, or it can't be opened)
static void OpenStartSceneNow()
{
	const Project* project = Project::GetOpen();
	const std::string startScene = project ? ProjectPaths::Resolve(project->StartScene) : std::string();
	if (startScene.empty() || !OpenSceneNow(startScene))
	{
		NewSceneNow();
	}
}

// A project in the folder, with a new scene saved as its start scene (Scenes/Main.mscene)
static void NewProjectNow(const std::string& folder)
{
	Project project;
	std::string error;
	if (!Project::Create(folder, project, error))
	{
		Log::GetLogger()->error("Project could not be made in '{0}': {1}", folder, error);
		ShowNotification("Project could not be made: " + error, true);
		return;
	}
	// Its C# scripts' .NET project (4.7), next to the engine's Morava.ScriptCore.dll: the first script is made with New Script.
	// The editor's working directory is the one the engine starts in (IsWorkingDirectoryValid)
	std::error_code folderError;
	if (ScriptProjectFiles::CreateScriptProject(project, Process::GetExecutablePath().parent_path(),
		std::filesystem::current_path(folderError), error))
	{
		project.Save(error);
	}
	else
	{
		Log::GetLogger()->warn("Project: its scripts' .NET project could not be made ({0})", error);
	}
	Project::SetOpen(project);
	ShowProjectInWindowTitle();
	GameSystems::LoadScripts();
	NewSceneNow();
	if (SaveSceneTo(project.GetScenesFolder() + "/Main" + SceneSerializer::FileExtension))
	{
		Project::GetOpen()->StartScene = ProjectPaths::ToStored(s_SceneFilePath);
		SaveProject();
	}
	s_ShowProjectPanel = true;
	Log::GetLogger()->info("Project '{0}' made in '{1}'", project.Name, project.GetDirectory());
	ShowNotification("Project '" + project.Name + "' made in " + project.GetDirectory());
}

static void CloseProjectNow()
{
	Project::Close();
	ShowProjectInWindowTitle();
	GameSystems::LoadScripts(); // none: the project's are unloaded
	NewSceneNow();
}

void SaveProject()
{
	std::string error;
	const Project* project = Project::GetOpen();
	if (project && !project->Save(error))
	{
		Log::GetLogger()->error("Project '{0}' could not be saved: {1}", project->Name, error);
		ShowNotification("Project could not be saved: " + error, true);
	}
	ShowProjectInWindowTitle(); // its name may have changed
}

// An operation that replaces the scene: carried out once the unsaved changes question is answered (or there are none)
static void RequestSceneOperation(SceneOperation operation, const std::string& path)
{
	s_PendingSceneOperation = operation;
	s_PendingScenePath = path;
	s_SceneOperationConfirmed = !s_SceneHasUnsavedChanges;
	s_AskAboutUnsavedChanges = s_SceneHasUnsavedChanges;
}

void RequestNewProject()
{
	if (RefusedWhilePlaying("New Project"))
	{
		return;
	}
	const std::string folder = FileDialogs::PickFolder("New Project: a folder for it (the project is named after it)",
		GetProjectsFolderForDialog());
	if (!folder.empty())
	{
		RequestSceneOperation(SceneOperation::NewProject, folder);
	}
}

void RequestOpenProject(const std::string& filepath)
{
	if (RefusedWhilePlaying("Open Project"))
	{
		return;
	}
	const std::string path = filepath.empty() ? FileDialogs::OpenFile({ { "Project", "mproject" } }, GetProjectsFolderForDialog()) : filepath;
	if (!path.empty())
	{
		RequestSceneOperation(SceneOperation::OpenProject, path);
	}
}

void RequestCloseProject()
{
	if (!RefusedWhilePlaying("Close Project") && Project::GetOpen())
	{
		RequestSceneOperation(SceneOperation::CloseProject, "");
	}
}

// File > Exit and the window's close button: the game stops first (its scene is a copy), then the unsaved changes question
void RequestExit()
{
	if (IsPlaying())
	{
		RequestStop();
	}
	if (s_PendingSceneOperation != SceneOperation::Exit)
	{
		RequestSceneOperation(SceneOperation::Exit, "");
	}
}

// New and Open, from the File menu or a shortcut (asks about unsaved changes first)
void RequestNewScene()
{
	if (RefusedWhilePlaying("New Scene"))
	{
		return;
	}
	RequestSceneOperation(SceneOperation::New, "");
}

bool CanCloseScene()
{
	return !s_SceneFilePath.empty() || s_SceneHasUnsavedChanges;
}

void RequestCloseScene()
{
	if (!RefusedWhilePlaying("Close Scene") && CanCloseScene())
	{
		RequestSceneOperation(SceneOperation::Close, "");
	}
}

void RequestOpenScene(const std::string& filepath)
{
	if (RefusedWhilePlaying("Open Scene"))
	{
		return;
	}
	std::string path = filepath;
	if (path.empty())
	{
		path = FileDialogs::OpenFile({ { "Scene", "mscene" } }, GetScenesFolderForDialog());
	}
	if (!path.empty())
	{
		RequestSceneOperation(SceneOperation::Open, path);
	}
}

// The question before New or Open drops unsaved changes: Save (then go on), Don't Save, Cancel
void OnImGuiRenderUnsavedChangesPopup()
{
	if (s_AskAboutUnsavedChanges)
	{
		ImGui::OpenPopup("Unsaved Changes##Scene");
		s_AskAboutUnsavedChanges = false;
	}
	if (ImGui::BeginPopupModal("Unsaved Changes##Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("Save the changes to the scene '%s'?", s_SceneName.c_str());
		ImGui::TextDisabled("They are lost otherwise.");
		ImGui::Separator();
		if (ImGui::Button("Save", ImVec2(110.0f, 0.0f)))
		{
			SaveScene();
			s_SceneOperationConfirmed = !s_SceneHasUnsavedChanges; // a cancelled Save As keeps the scene
			if (!s_SceneOperationConfirmed)
			{
				s_PendingSceneOperation = SceneOperation::None;
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Don't Save", ImVec2(110.0f, 0.0f)))
		{
			s_SceneOperationConfirmed = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(110.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			s_PendingSceneOperation = SceneOperation::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

// The File menu's shortcuts: Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S, and the Scripts menu's Build Scripts: Ctrl+B. Not while typing in a field, and not while a question
// is open (a popup)
void HandleSceneShortcutKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (!io.KeyCtrl || io.KeyAlt || io.WantTextInput || s_RenamingEntity != NoEntity ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
	{
		return;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_S, false))
	{
		if (io.KeyShift)
		{
			SaveSceneAs();
		}
		else
		{
			SaveScene();
		}
	}
	else if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_N, false))
	{
		RequestNewScene();
	}
	else if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_O, false))
	{
		RequestOpenScene();
	}
	else if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_B, false))
	{
		RequestScriptBuild();
	}
}

// The first entity of this name, in the Scene Hierarchy's order (NoEntity: none)
static EntityID FindEntityByName(const std::vector<EntityID>& entities, const std::string& name)
{
	for (EntityID entity : entities)
	{
		if (s_Scene.Get<NameComponent>(entity).Name == name)
		{
			return entity;
		}
		const EntityID found = FindEntityByName(s_Scene.GetChildren(entity), name);
		if (found != NoEntity)
		{
			return found;
		}
	}
	return NoEntity;
}

// At the start of a frame (EditorPreFrame): New / Open once confirmed
void ProcessSceneOperations()
{
	static bool s_StartupDone = false;
	if (!s_StartupDone)
	{
		s_StartupDone = true;
		MarkSceneSaved(); // the startup scene (environment and sun) has nothing to save yet
		// --debug-view on the command line: the Environment panel's Debug View
		s_ViewOptions.DebugView = glm::clamp(Application::Get()->GetCommandLine().DebugView, 0, (int)DebugViewCount - 1);
		// --wireframe: the Environment panel's Wireframe
		if (Application::Get()->GetCommandLine().Wireframe)
		{
			s_ViewOptions.Overlays.Wireframe = OverlayScopeAll;
		}
		// --render-scale: the Environment panel's Render Scale
		s_ViewOptions.RenderScale = Application::Get()->GetCommandLine().RenderScale;
		// --texture-detail reduced: the textures of the Low quality level
		Renderer::SetReducedTextures(Application::Get()->GetCommandLine().TextureDetail == "reduced");
		// --model-lod, --show-model-lod: the Renderer Stats panel's Model LOD and Show Model LOD
		s_ViewOptions.ModelLod = Application::Get()->GetCommandLine().ModelLod;
		s_ViewOptions.ShowModelLod = Application::Get()->GetCommandLine().ShowModelLod;
		if (DebugViewNeedsRayTracing(s_ViewOptions.DebugView) && !Renderer::IsRayTracingSupported())
		{
			Log::GetLogger()->warn("--debug-view {0} is a ray-traced view: not available without ray tracing", s_ViewOptions.DebugView);
			s_ViewOptions.DebugView = DebugViewOff;
		}
		// --project on the command line: opened like File > Open Project
		const std::string& startupProject = Application::Get()->GetCommandLine().ProjectPath;
		if (!startupProject.empty())
		{
			OpenProjectNow(startupProject);
		}
		// --scene on the command line: opened like File > Open, else the project's start scene (without either the
		// engine starts empty)
		std::string startupScene = Application::Get()->GetCommandLine().ScenePath;
		if (startupScene.empty() && Project::GetOpen())
		{
			startupScene = ProjectPaths::Resolve(Project::GetOpen()->StartScene);
		}
		if (!startupScene.empty())
		{
			RequestOpenScene(startupScene);
		}
		// --play, --simulate: the game starts at the start of the next frame, after the scene opened below
		s_PlayOnPhone |= Application::Get()->GetCommandLine().OnPhone;
		if (Application::Get()->GetCommandLine().Play)
		{
			RequestPlay();
		}
		else if (Application::Get()->GetCommandLine().Simulate)
		{
			RequestSimulate();
		}
	}
	// --texture-detail swap: the loaded maps read again in the other size, over and over
	if (Application::Get()->GetCommandLine().TextureDetail == "swap")
	{
		static const auto s_Start = std::chrono::steady_clock::now();
		const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - s_Start).count();
		Renderer::SetReducedTextures(seconds / 2 % 2 == 1);
	}
	if (s_PendingSceneOperation == SceneOperation::None || !s_SceneOperationConfirmed)
	{
		return;
	}
	const SceneOperation operation = s_PendingSceneOperation;
	s_PendingSceneOperation = SceneOperation::None;
	s_SceneOperationConfirmed = false;
	if (operation == SceneOperation::New)
	{
		NewSceneNow();
	}
	else if (operation == SceneOperation::Close)
	{
		CloseSceneNow();
	}
	else if (operation == SceneOperation::NewProject)
	{
		NewProjectNow(s_PendingScenePath);
	}
	else if (operation == SceneOperation::OpenProject)
	{
		if (OpenProjectNow(s_PendingScenePath))
		{
			OpenStartSceneNow();
		}
	}
	else if (operation == SceneOperation::CloseProject)
	{
		CloseProjectNow();
	}
	else if (operation == SceneOperation::Exit)
	{
		Application::Get()->Close(0); // this frame is the last
	}
	else
	{
		OpenSceneNow(s_PendingScenePath);
		// --bake-navmesh on the command line: the startup scene's navmesh, as its Bake button does
		static bool s_StartupBakeDone = false;
		if (!s_StartupBakeDone && Application::Get()->GetCommandLine().BakeNavMesh)
		{
			s_StartupBakeDone = true;
			StartNavMeshBake();
		}
		// --nav-path: the Nav Mesh's two-click path between the points given, the Nav Mesh selected (its Inspector shows it)
		static bool s_StartupNavPathDone = false;
		const ApplicationCommandLine& commandLine = Application::Get()->GetCommandLine();
		if (!s_StartupNavPathDone && commandLine.NavPath)
		{
			s_StartupNavPathDone = true;
			const float* p = commandLine.NavPathPoints;
			const EntityID navMesh = s_Scene.FindFirst<NavMeshComponent>();
			if (navMesh != NoEntity)
			{
				s_EditorSelection.SelectOnly(navMesh);
			}
			SetNavMeshTestPath(glm::vec3(p[0], p[1], p[2]), glm::vec3(p[3], p[4], p[5]));
		}
		// --clean-view on the command line: the viewport without the editor's overlays (none of these is saved)
		static bool s_StartupCleanDone = false;
		if (!s_StartupCleanDone && Application::Get()->GetCommandLine().CleanView)
		{
			s_StartupCleanDone = true;
			s_ShowNavMesh = false;
			s_ShowScriptDrawings = false;
			s_ShowLightGizmos = false;
			s_ShowAudioGizmos = false;
			s_ShowPhysicsColliders = false;
			s_ShowPhysicsContacts = false;
		}
		// --camera on the command line: the editor's view of the startup scene
		static bool s_StartupCameraDone = false;
		if (!s_StartupCameraDone && Application::Get()->GetCommandLine().Camera)
		{
			s_StartupCameraDone = true;
			const float* c = Application::Get()->GetCommandLine().CameraView;
			SceneSerializer::EditorView view;
			view.Translation = glm::vec3(c[0], c[1], c[2]);
			view.Rotation = glm::vec3(c[3], c[4], 0.0f);
			view.FieldOfView = s_EditorFieldOfView;
			SetEditorView(view);
		}
		// --select on the command line: an entity of the startup scene
		static bool s_StartupSelectionDone = false;
		const std::string& selectName = Application::Get()->GetCommandLine().SelectName;
		if (!s_StartupSelectionDone && !selectName.empty())
		{
			s_StartupSelectionDone = true;
			const EntityID entity = FindEntityByName(s_Scene.GetRoots(), selectName);
			if (entity != NoEntity)
			{
				s_EditorSelection.SelectOnly(entity);
			}
			else
			{
				Log::GetLogger()->warn("--select: the scene has no entity named '{0}'", selectName);
			}
		}
	}
}

// Unsaved changes: the scene's text compared with the saved one. Writing the text takes a while (32 ms for the sample's
// Erika scene in a Debug build: a slow frame), so it is compared only when the scene may have changed: after the user's
// input (a click, a key, the mouse wheel; a drop ends with a release) once it has settled (no mouse button held, no
// field being typed in or dragged), and once more a second later, for what that input queued for the next frames (a
// model loading, a prefab applied); also when the game stops. At most every 0.3 s. Watching the scene costs nothing.
void UpdateSceneUnsavedChanges()
{
	static bool s_WasPlaying = false;
	static bool s_InputSeen = true;   // the first frame compares
	static double s_FollowUpAt = -1.0;
	static double s_LastCheck = -1.0;
	if (IsPlaying())
	{
		s_WasPlaying = true;
		return; // what the game changes isn't a change of the scene: it stays as it was at Play
	}

	// This frame's input: a press or release of any key or mouse button (ImGui's named keys include the mouse buttons),
	// the wheel, typed characters
	const ImGuiIO& io = ImGui::GetIO();
	bool input = s_WasPlaying || io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f || io.InputQueueCharacters.Size > 0;
	s_WasPlaying = false;
	for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END && !input; key++)
	{
		input = ImGui::IsKeyPressed((ImGuiKey)key, false) || ImGui::IsKeyReleased((ImGuiKey)key);
	}
	s_InputSeen = s_InputSeen || input;

	bool mouseHeld = false;
	for (int button = 0; button < ImGuiMouseButton_COUNT; button++)
	{
		mouseHeld = mouseHeld || ImGui::IsMouseDown(button);
	}
	const bool settled = !mouseHeld && !ImGui::IsAnyItemActive();
	const double now = ImGui::GetTime();
	const bool followUp = s_FollowUpAt >= 0.0 && now >= s_FollowUpAt;
	if (!((s_InputSeen && settled) || followUp) || now - s_LastCheck < 0.3)
	{
		return;
	}
	s_FollowUpAt = s_InputSeen ? now + 1.0 : -1.0;
	s_InputSeen = false;
	s_LastCheck = now;
	s_SceneHasUnsavedChanges = SerializeSceneForComparison() != s_SavedSceneText;
}

void Editor::NewScene()
{
	RequestNewScene();
}

void Editor::OpenScene()
{
	RequestOpenScene();
}

void Editor::SaveScene()
{
	::SaveScene();
}

void Editor::SaveSceneAs()
{
	::SaveSceneAs();
}

void Editor::OnLostGpu()
{
	SaveRecoveredScene();
}

void Editor::RequestExit()
{
	::RequestExit();
}
