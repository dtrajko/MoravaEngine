// The Project panel: the open project's settings, saved as they are edited, and its scenes to open


#include "Project/Project.h"
#include "Scripting/ScriptHost.h"

#include "imgui.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>


#include "EditorState.h"


// A text field for a project's setting: the setting follows each change, true when an edit ended (save it then)
static bool InputSetting(const char* label, std::string& value, const char* hint = nullptr)
{
	char buffer[256];
	strncpy(buffer, value.c_str(), sizeof(buffer) - 1);
	buffer[sizeof(buffer) - 1] = '\0';
	if (hint ? ImGui::InputTextWithHint(label, hint, buffer, sizeof(buffer)) : ImGui::InputText(label, buffer, sizeof(buffer)))
	{
		value = buffer;
	}
	return ImGui::IsItemDeactivatedAfterEdit();
}

// A size of the game's window, in pixels
static bool InputWindowSize(const char* label, uint32_t& value)
{
	int size = (int)value;
	if (ImGui::InputInt(label, &size, 10, 100))
	{
		value = (uint32_t)glm::clamp(size, 320, 7680);
	}
	return ImGui::IsItemDeactivatedAfterEdit();
}

// The project's scenes (in its Scenes folder and below), sorted, as kept paths: looked for again once a second
const std::vector<std::string>& GetProjectScenes(const Project& project)
{
	static std::vector<std::string> scenes;
	static std::string folder;
	static double lastScan = -1.0;
	const double now = ImGui::GetTime();
	if (folder != project.GetScenesFolder() || lastScan < 0.0 || now - lastScan > 1.0)
	{
		folder = project.GetScenesFolder();
		lastScan = now;
		scenes.clear();
		std::error_code error;
		for (std::filesystem::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
		{
			if (it->is_regular_file(error) && it->path().extension() == SceneSerializer::FileExtension)
			{
				scenes.push_back(ProjectPaths::Normalize(it->path().generic_string()));
			}
		}
		std::sort(scenes.begin(), scenes.end());
	}
	return scenes;
}

// Close Scene, as File > Close Scene (an open project stays open)
void CloseSceneButton()
{
	const bool canClose = CanCloseScene();
	ImGui::BeginDisabled(!canClose || IsPlaying());
	if (ImGui::Button("Close Scene"))
	{
		RequestCloseScene();
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s", IsPlaying() ? "Not while the game runs: Stop first" :
			canClose ? "Closes the scene (unsaved changes are asked about first): an empty one takes its place" : "No scene is open");
	}
}

// The Scenes section: the project's scenes, opened with a double-click or Open (as File > Open Scene)
static void OnImGuiRenderProjectScenes(const Project& project)
{
	static std::string selected;
	const std::vector<std::string>& scenes = GetProjectScenes(project);
	const std::string startScene = project.StartScene.empty() ? std::string() : ProjectPaths::Normalize(ProjectPaths::Resolve(project.StartScene));
	const std::filesystem::path folder = project.GetScenesFolder();

	ImGui::SeparatorText("Scenes");
	if (scenes.empty())
	{
		ImGui::TextDisabled("No scenes in %s yet (File > Save Scene As)", Project::ScenesFolder);
	}
	else
	{
		const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
		const float height = rowHeight * (float)std::min<size_t>(scenes.size(), 6) + ImGui::GetStyle().WindowPadding.y * 2.0f;
		if (ImGui::BeginChild("##Scenes", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
		{
			for (const std::string& scene : scenes)
			{
				std::string label = std::filesystem::path(scene).lexically_relative(folder).replace_extension().generic_string();
				const bool open = scene == s_SceneFilePath;
				const bool start = scene == startScene;
				if (open || start)
				{
					label += std::string("  (") + (open ? "open" : "") + (open && start ? ", " : "") + (start ? "start" : "") + ")";
				}
				if (ImGui::Selectable((label + "##" + scene).c_str(), selected == scene, ImGuiSelectableFlags_AllowDoubleClick))
				{
					selected = scene;
					if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					{
						RequestOpenScene(scene);
					}
				}
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("%s\nDouble-click to open it", ProjectPaths::ToStored(scene).c_str());
				}
			}
		}
		ImGui::EndChild();
	}

	const bool known = std::find(scenes.begin(), scenes.end(), selected) != scenes.end();
	ImGui::BeginDisabled(!known || IsPlaying());
	if (ImGui::Button("Open"))
	{
		RequestOpenScene(selected);
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip(IsPlaying() ? "Not while the game runs: Stop first" : known ? "Opens the selected scene (unsaved changes of the open scene are asked about first)" :
			"Select a scene in the list first");
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(IsPlaying());
	if (ImGui::Button("Open Scene..."))
	{
		RequestOpenScene();
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip(IsPlaying() ? "Not while the game runs: Stop first" : "Picks a scene file (File > Open Scene, Ctrl+O)");
	}
	ImGui::SameLine();
	CloseSceneButton();
}

void OnImGuiRenderProjectPanel()
{
	if (!s_ShowProjectPanel)
	{
		return;
	}
	ImGui::SetNextWindowSize(ImVec2(440.0f, 520.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Project", &s_ShowProjectPanel))
	{
		ImGui::End();
		return;
	}

	Project* project = Project::GetOpen();
	if (!project)
	{
		ImGui::TextWrapped("No project is open: scenes, materials and models are the engine's own.");
		ImGui::Spacing();
		if (ImGui::Button("New Project..."))
		{
			RequestNewProject();
		}
		ImGui::SameLine();
		if (ImGui::Button("Open Project..."))
		{
			RequestOpenProject();
		}

		// A scene of its own, as the File menu does it (Ctrl+N, Ctrl+O): it asks about unsaved changes, not while playing
		ImGui::Spacing();
		ImGui::TextDisabled("Or work on a scene without a project:");
		if (ImGui::Button("New Scene"))
		{
			RequestNewScene();
		}
		ImGui::SameLine();
		if (ImGui::Button("Open Scene..."))
		{
			RequestOpenScene();
		}
		ImGui::SameLine();
		CloseSceneButton();
		ImGui::End();
		return;
	}

	bool save = false;
	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
	save |= InputSetting("Name", project->Name);
	ImGui::TextDisabled("%s", project->FilePath.c_str());
	// Another project, or none (as the File menu's: they ask about unsaved changes first, not while playing, and happen
	// after this frame, so the panel's project stays valid below)
	if (ImGui::Button("New Project..."))
	{
		RequestNewProject();
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Makes a project in a folder you pick (named after it) and opens it, closing this one");
	}
	ImGui::SameLine();
	if (ImGui::Button("Open Project..."))
	{
		RequestOpenProject();
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Opens another project (.mproject), closing this one");
	}
	ImGui::SameLine();
	if (ImGui::Button("Close Project"))
	{
		RequestCloseProject();
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Closes '%s': the editor works on scenes of its own again", project->Name.c_str());
	}

	// The scene the game starts with
	ImGui::SeparatorText("Start Scene");
	ImGui::TextUnformatted(project->StartScene.empty() ? "(none: the player has nothing to play)" : project->StartScene.c_str());
	ImGui::BeginDisabled(s_SceneFilePath.empty());
	if (ImGui::Button("Use the Open Scene"))
	{
		project->StartScene = ProjectPaths::ToStored(s_SceneFilePath);
		save = true;
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip(s_SceneFilePath.empty() ? "The open scene was never saved: save it first" : "The game starts with the open scene ('%s')",
			s_SceneName.c_str());
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(project->StartScene.empty());
	if (ImGui::Button("Open Start Scene"))
	{
		RequestOpenScene(ProjectPaths::Resolve(project->StartScene));
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		if (project->StartScene.empty())
		{
			ImGui::SetTooltip("The project has no start scene: Use the Open Scene makes the one you edit it");
		}
		else
		{
			ImGui::SetTooltip("Opens %s in the editor (as File > Open Scene: unsaved changes of the open scene are asked about first)",
				project->StartScene.c_str());
		}
	}

	OnImGuiRenderProjectScenes(*project);

	ImGui::SeparatorText("Assets");
	ImGui::Text("Asset folder: %s", project->AssetDirectory.c_str());
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("%s\nThe file dialogs for models, maps and materials start here; new materials are saved in its %s folder.\n"
			"The project's files are found first, then the engine's (its models and environment maps).",
			project->GetAssetFolder().c_str(), Project::MaterialsFolder);
	}

	// The game's C# scripts: loaded again when the path changes (not while the game runs: its scripts hold them)
	ImGui::SeparatorText("Scripts");
	ImGui::BeginDisabled(IsPlaying());
	if (InputSetting("Script Assembly", project->ScriptAssembly, "Scripts/bin/Game.dll"))
	{
		save = true;
		GameSystems::LoadScripts();
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("The built DLL of the project's C# scripts, relative to the project folder.\n"
			"Loaded when the project opens and when this path changes, and again after each build\n"
			"(a build during Play: at Stop).");
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(IsPlaying() || project->ScriptAssembly.empty() || !ScriptHost::IsAvailable());
	if (ImGui::SmallButton("Reload"))
	{
		RequestScriptReload();
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("Loads the scripts again now. A new build is loaded by itself; this is for anything else");
	}
	// The scripts' .NET project: built by the editor, opened in the code editor (4.7)
	if (InputSetting("Script Project", project->ScriptProject, "Scripts/Game.csproj"))
	{
		save = true;
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The .csproj of the project's C# scripts, relative to the project folder: the editor builds it\n"
			"(dotnet build) when a script is saved and with Build Scripts, and opens it in the code editor.\n"
			"New projects get one in Scripts/.");
	}
	ImGui::BeginDisabled(project->ScriptProject.empty() || !ScriptHost::IsAvailable());
	ImGui::BeginDisabled(IsScriptBuildRunning());
	if (ImGui::Button(IsScriptBuildRunning() ? "Building..." : "Build Scripts"))
	{
		RequestScriptBuild();
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("dotnet build (Ctrl+B): errors and warnings in the Console, double-click one to open it.\n"
			"A build that succeeds is loaded by itself (during Play: at Stop)");
	}
	ImGui::SameLine();
	if (ImGui::Checkbox("Build on Save", &s_BuildScriptsOnSave))
	{
		SaveEditorSettings();
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("The scripts are built when one is saved (any .cs in the script project's folder).\n"
			"An editor setting on this computer, not the project's");
	}
	ImGui::SameLine();
	if (ImGui::Button("New Script..."))
	{
		OpenNewScriptDialog();
	}
	if (ImGui::Button("Open in Code Editor"))
	{
		OpenScriptProjectInCodeEditor();
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
	const std::string editorPreview = s_CodeEditor == CodeEditorKind::Automatic ?
		std::string("Automatic: ") + GetResolvedCodeEditorName() : GetCodeEditorName(s_CodeEditor);
	if (ImGui::BeginCombo("##CodeEditor", editorPreview.c_str()))
	{
		for (int kind = 0; kind < (int)CodeEditorKind::Count; kind++)
		{
			const bool available = IsCodeEditorAvailable((CodeEditorKind)kind);
			ImGui::BeginDisabled(!available);
			const std::string label = std::string(GetCodeEditorName((CodeEditorKind)kind)) + (available ? "" : " (not found)");
			if (ImGui::Selectable(label.c_str(), s_CodeEditor == (CodeEditorKind)kind))
			{
				s_CodeEditor = (CodeEditorKind)kind;
				SaveEditorSettings();
			}
			ImGui::EndDisabled();
		}
		ImGui::EndCombo();
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("Where scripts open: the project, an error's line (Console), a class (Inspector: Edit Script).\n"
			"Automatic: the first one found of Visual Studio, VS Code and Rider. An editor setting on this computer");
	}
	ImGui::EndDisabled();
	const ScriptBuildResult build = GetLastScriptBuild();
	if (build.Finished && !build.Succeeded && !IsScriptBuildRunning())
	{
		ImGui::TextColored(ImVec4(1.0f, 0.42f, 0.38f, 1.0f), "The last build failed: %d error(s) (Console)", build.Errors);
	}

	if (!ScriptHost::IsAvailable())
	{
		ImGui::TextDisabled("C# scripting isn't available (the log says why)");
	}
	else if (ScriptHost::IsGameAssemblyLoaded())
	{
		ImGui::TextDisabled("Loaded: %zu script class(es)", ScriptHost::GetClasses().size());
		if (ImGui::IsItemHovered() && !ScriptHost::GetClasses().empty())
		{
			std::string names;
			for (const ScriptClass& scriptClass : ScriptHost::GetClasses())
			{
				names += (names.empty() ? "" : "\n") + scriptClass.Name;
			}
			ImGui::SetTooltip("%s", names.c_str());
		}
	}
	else if (!project->ScriptAssembly.empty())
	{
		ImGui::TextDisabled("Not loaded (built yet? the log says why)");
	}

	// The player's window
	ImGui::SeparatorText("Game Window");
	save |= InputSetting("Title", project->Window.Title, project->Name.c_str());
	save |= InputWindowSize("Width", project->Window.Width);
	save |= InputWindowSize("Height", project->Window.Height);
	save |= ImGui::Checkbox("Fullscreen", &project->Window.Fullscreen);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The primary monitor, at its resolution (the width and height are the windowed size).\n"
			"Until the player chooses: the game keeps the player's choice (Application.Fullscreen, F11, Alt+Enter)");
	}
	save |= ImGui::Checkbox("VSync (player)", &project->Window.VSync);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Frames wait for the display's refresh: no tearing, and no more frames than the display shows.\n"
			"Used by MoravaPlayer when it starts, until the player chooses (Application.VSync); the editor always runs\n"
			"without VSync, so its frame times are what a frame really costs");
	}
	const auto inputLimit = [](const char* label, int& value)
	{
		int limit = value;
		if (ImGui::InputInt(label, &limit, 10, 30) && std::clamp(limit, 0, 1000) != value)
		{
			value = std::clamp(limit, 0, 1000);
			return true;
		}
		return false;
	};
	save |= inputLimit("Frame Rate Limit (player)", project->Window.FrameRateLimit);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Frames a second at most (0: no limit): the game waits instead of drawing frames nobody needs.\n"
			"Until the player chooses (Application.FrameRateLimit); the editor runs without a limit");
	}
	save |= inputLimit("On Battery (player)", project->Window.BatteryFrameRateLimit);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Frames a second at most while a laptop runs on its battery (0: as plugged in): less power drawn, and a\n"
			"battery or charger that can't give the GPU's full power doesn't turn the computer off.\n"
			"Until the player chooses (Application.BatteryFrameRateLimit)");
	}
	save |= inputLimit("On a Phone (player)", project->Window.PhoneFrameRateLimit);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Frames a second at most on a phone, in place of Frame Rate Limit (0: no limit): a steady rate it can hold\n"
			"without getting hot and slow. The automatic quality and render scale aim at it too.\n"
			"Until the player chooses (Application.FrameRateLimit)");
	}
	ImGui::PopItemWidth();

	ImGui::Spacing();
	ImGui::TextDisabled("The player runs it: MoravaPlayer --project <file>");

	// The next step from here: the game built for another computer (its settings are in that window)
	ImGui::SeparatorText("Build");
	if (ImGui::Button("Build Game..."))
	{
		s_ShowBuildGamePanel = true;
		ImGui::SetWindowFocus("Build Game");
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Opens the Build Game window (as File > Build Game...): the game's pack, the player and its\n"
			"scripts in a folder to copy to another computer");
	}

	if (save)
	{
		SaveProject();
	}
	ImGui::End();
}
