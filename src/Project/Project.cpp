#include "Project.h"
#include "Assets/AssetFiles.h"

#include "AssetRegistry.h"

#include "Core/Log.h"
#include "Core/SafeFile.h"

#include "Input/InputMap.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>


static std::unique_ptr<Project> s_OpenProject;

std::string Project::FindProjectOf(const std::string& filepath)
{
	std::error_code error;
	std::filesystem::path folder = std::filesystem::weakly_canonical(std::filesystem::u8path(filepath), error).parent_path();
	while (!folder.empty())
	{
		for (const auto& entry : std::filesystem::directory_iterator(folder, error))
		{
			if (entry.path().extension() == FileExtension && entry.is_regular_file(error))
			{
				return entry.path().generic_u8string();
			}
		}
		if (folder == folder.parent_path())
		{
			break; // the drive
		}
		folder = folder.parent_path();
	}
	return std::string();
}

bool Project::Contains(const std::string& filepath) const
{
	if (filepath.empty())
	{
		return false;
	}
	std::error_code error;
	const std::filesystem::path file = std::filesystem::weakly_canonical(filepath, error);
	const std::filesystem::path relative = (error ? std::filesystem::path(filepath) : file).lexically_relative(GetDirectory());
	return !relative.empty() && *relative.begin() != "..";
}

std::string Project::GetDirectory() const
{
	std::error_code error;
	const std::filesystem::path file = std::filesystem::weakly_canonical(FilePath, error);
	return (error ? std::filesystem::path(FilePath) : file).parent_path().generic_string();
}

std::string Project::GetAssetFolder() const
{
	return (std::filesystem::path(GetDirectory()) / AssetDirectory).lexically_normal().generic_string();
}

std::string Project::GetScenesFolder() const
{
	return (std::filesystem::path(GetDirectory()) / ScenesFolder).generic_string();
}

std::string Project::GetInputMapPath() const
{
	return InputMapFile.empty() ? std::string() : (std::filesystem::path(GetDirectory()) / InputMapFile).lexically_normal().generic_string();
}

std::string Project::GetScriptAssemblyPath() const
{
	return ScriptAssembly.empty() ? std::string() : (std::filesystem::path(GetDirectory()) / ScriptAssembly).lexically_normal().generic_string();
}

std::string Project::GetScriptProjectPath() const
{
	return ScriptProject.empty() ? std::string() : (std::filesystem::path(GetDirectory()) / ScriptProject).lexically_normal().generic_string();
}

std::string Project::GetWindowTitle() const
{
	return Window.Title.empty() ? GetProductName() : Window.Title;
}

std::string Project::GetProductName() const
{
	return Build.ProductName.empty() ? Name : Build.ProductName;
}

std::string Project::GetIconPath() const
{
	return Build.Icon.empty() ? std::string() : (std::filesystem::path(GetDirectory()) / std::filesystem::u8path(Build.Icon)).lexically_normal().generic_u8string();
}

std::vector<std::string> Project::GetBuildScenes() const
{
	std::vector<std::string> scenes;
	for (const ProjectBuildScene& scene : Build.Scenes)
	{
		YAML::Node node;
		node["File"] = scene.File;
		if (scene.ID != 0)
		{
			node["FileID"] = scene.ID;
		}
		scenes.push_back(ProjectPaths::Normalize(AssetReference::Read(node, "File")));
	}
	return scenes;
}

bool Project::Load(const std::string& filepath, Project& project, std::string& error)
{
	YAML::Node root;
	try
	{
		root = YAML::LoadFile(filepath);
	}
	catch (const std::exception& e)
	{
		error = std::string("it can't be read (") + e.what() + ")";
		return false;
	}
	return FromYaml(root, filepath, project, error);
}

bool Project::LoadFromPack(Project& project, std::string& error)
{
	const AssetPack* pack = AssetFiles::GetPack();
	const AssetPack::Entry* entry = pack ? pack->Find(AssetFiles::PackProjectFile, AssetPack::Kind::File) : nullptr;
	std::vector<uint8_t> bytes;
	if (!entry || !pack->Read(*entry, bytes, error))
	{
		if (error.empty())
		{
			error = "the pack has no project";
		}
		return false;
	}
	YAML::Node root;
	try
	{
		root = YAML::Load(std::string(bytes.begin(), bytes.end()));
	}
	catch (const std::exception& e)
	{
		error = std::string("the pack's project can't be read (") + e.what() + ")";
		return false;
	}
	const std::string filepath = (std::filesystem::u8path(AssetFiles::GetPackFile()).parent_path() / AssetFiles::PackProjectFile).generic_u8string();
	return FromYaml(root, filepath, project, error);
}

bool Project::FromYaml(const YAML::Node& root, const std::string& filepath, Project& project, std::string& error)
{
	YAML::Node node = root["Project"];
	if (!node || !node.IsMap())
	{
		error = "it is not a project file (it has no Project)";
		return false;
	}

	project = Project();
	std::error_code fileError;
	project.FilePath = std::filesystem::absolute(filepath, fileError).lexically_normal().generic_string();
	project.Name = node["Name"].as<std::string>(std::filesystem::path(filepath).stem().string());
	project.StartScene = node["StartScene"].as<std::string>("");
	project.AssetDirectory = node["AssetDirectory"].as<std::string>(project.AssetDirectory);
	project.InputMapFile = node["InputMap"].as<std::string>(""); // projects made before input actions have none
	project.ScriptAssembly = node["ScriptAssembly"].as<std::string>(""); // the game's C# scripts (none before Phase 4)
	project.ScriptProject = node["ScriptProject"].as<std::string>("");
	project.Shipped = node["Shipped"].as<bool>(false);
	if (project.ScriptProject.empty() && !project.ScriptAssembly.empty())
	{
		// Projects made before 4.7: the .csproj in its Scripts folder, when there is one
		const std::filesystem::path scripts = std::filesystem::path(project.GetDirectory()) / "Scripts";
		for (const auto& entry : std::filesystem::directory_iterator(scripts, fileError))
		{
			if (entry.path().extension() == ".csproj")
			{
				project.ScriptProject = "Scripts/" + entry.path().filename().generic_string();
				break;
			}
		}
	}
	if (YAML::Node window = node["Window"])
	{
		project.Window.Width = window["Width"].as<uint32_t>(project.Window.Width);
		project.Window.Height = window["Height"].as<uint32_t>(project.Window.Height);
		project.Window.Fullscreen = window["Fullscreen"].as<bool>(project.Window.Fullscreen);
		project.Window.VSync = window["VSync"].as<bool>(project.Window.VSync);
		project.Window.FrameRateLimit = std::max(window["FrameRateLimit"].as<int>(project.Window.FrameRateLimit), 0);
		project.Window.PhoneFrameRateLimit = std::max(window["PhoneFrameRateLimit"].as<int>(project.Window.PhoneFrameRateLimit), 0);
		project.Window.BatteryFrameRateLimit = std::max(window["BatteryFrameRateLimit"].as<int>(project.Window.BatteryFrameRateLimit), 0);
		project.Window.Title = window["Title"].as<std::string>("");
	}
	YAML::Node physics = node["Physics"];
	if (YAML::Node collisions = physics && physics.IsMap() ? physics["Collisions"] : YAML::Node(); collisions && collisions.IsSequence())
	{
		// The pairs that collide: any other pair doesn't (projects made before have none: the engine's choice)
		project.Collisions = PhysicsCollisionMatrix();
		for (uint32_t& mask : project.Collisions.Masks)
		{
			mask = 0;
		}
		for (const YAML::Node& pair : collisions)
		{
			const std::string text = pair.as<std::string>("");
			const size_t dash = text.find('-');
			uint32_t a, b;
			if (dash == std::string::npos || !PhysicsCollisionMatrix::FindLayer(text.substr(0, dash), a) ||
				!PhysicsCollisionMatrix::FindLayer(text.substr(dash + 1), b))
			{
				Log::GetLogger()->warn("Project '{0}': '{1}' is not a pair of physics layers (as Static-Dynamic): left out", filepath, text);
				continue;
			}
			project.Collisions.Set(a, b, true);
		}
	}
	if (YAML::Node audio = node["Audio"]; audio && audio.IsMap())
	{
		project.Volumes.Master = audio["Master"].as<float>(project.Volumes.Master);
		for (int i = 0; i < (int)AudioBus::Count; i++)
		{
			project.Volumes.Buses[i] = audio[GetAudioBusName((AudioBus)i)].as<float>(project.Volumes.Buses[i]);
		}
	}
	if (YAML::Node build = node["Build"]; build && build.IsMap())
	{
		project.Build.ProductName = build["ProductName"].as<std::string>("");
		project.Build.Company = build["Company"].as<std::string>("");
		project.Build.Version = build["Version"].as<std::string>(project.Build.Version);
		project.Build.Icon = build["Icon"].as<std::string>("");
		const std::string quality = build["DefaultQuality"].as<std::string>(GetQualityTierName(project.Build.DefaultQuality));
		if (!FindQualityTier(quality, project.Build.DefaultQuality))
		{
			Log::GetLogger()->warn("Project '{0}': Build.DefaultQuality '{1}' is none of Auto, Low, Medium, High, Ultra (Auto then)", filepath, quality);
		}
		const std::string api = build["GraphicsAPI"].as<std::string>(project.Build.GraphicsAPI);
		if (api == "vulkan" || api == "d3d12" || api == "webgpu" || api == "automatic")
		{
			project.Build.GraphicsAPI = api;
		}
		else
		{
			Log::GetLogger()->warn("Project '{0}': Build.GraphicsAPI '{1}' is none of vulkan, d3d12, webgpu, automatic (vulkan then)", filepath, api);
		}
		if (YAML::Node scenes = build["Scenes"]; scenes && scenes.IsSequence())
		{
			for (const YAML::Node& scene : scenes)
			{
				project.Build.Scenes.push_back({ scene["File"].as<std::string>(""), scene["FileID"].as<uint64_t>(0) });
			}
		}
	}
	return true;
}

bool Project::Save(std::string& error) const
{
	YAML::Emitter out;
	out << YAML::BeginMap;
	out << YAML::Key << "Project" << YAML::Value << YAML::BeginMap;
	out << YAML::Key << "Version" << YAML::Value << 1;
	out << YAML::Key << "Name" << YAML::Value << Name;
	out << YAML::Key << "StartScene" << YAML::Value << StartScene;
	out << YAML::Key << "AssetDirectory" << YAML::Value << AssetDirectory;
	out << YAML::Key << "InputMap" << YAML::Value << InputMapFile;
	out << YAML::Key << "ScriptAssembly" << YAML::Value << ScriptAssembly;
	out << YAML::Key << "ScriptProject" << YAML::Value << ScriptProject;
	out << YAML::Key << "Window" << YAML::Value << YAML::Flow << YAML::BeginMap;
	out << YAML::Key << "Width" << YAML::Value << Window.Width;
	out << YAML::Key << "Height" << YAML::Value << Window.Height;
	out << YAML::Key << "Fullscreen" << YAML::Value << Window.Fullscreen;
	out << YAML::Key << "VSync" << YAML::Value << Window.VSync;
	out << YAML::Key << "FrameRateLimit" << YAML::Value << Window.FrameRateLimit;
	out << YAML::Key << "BatteryFrameRateLimit" << YAML::Value << Window.BatteryFrameRateLimit;
	out << YAML::Key << "PhoneFrameRateLimit" << YAML::Value << Window.PhoneFrameRateLimit;
	out << YAML::Key << "Title" << YAML::Value << Window.Title;
	out << YAML::EndMap;
	out << YAML::Key << "Physics" << YAML::Value << YAML::Flow << YAML::BeginMap;
	out << YAML::Key << "Collisions" << YAML::Value << YAML::BeginSeq;
	for (uint32_t a = 0; a < PhysicsCollisionMatrix::LayerCount; a++)
	{
		for (uint32_t b = a; b < PhysicsCollisionMatrix::LayerCount; b++)
		{
			if (Collisions.Collides(a, b))
			{
				out << std::string(PhysicsCollisionMatrix::GetLayerName(a)) + "-" + PhysicsCollisionMatrix::GetLayerName(b);
			}
		}
	}
	out << YAML::EndSeq;
	out << YAML::EndMap;
	out << YAML::Key << "Audio" << YAML::Value << YAML::Flow << YAML::BeginMap;
	out << YAML::Key << "Master" << YAML::Value << Volumes.Master;
	for (int i = 0; i < (int)AudioBus::Count; i++)
	{
		out << YAML::Key << GetAudioBusName((AudioBus)i) << YAML::Value << Volumes.Buses[i];
	}
	out << YAML::EndMap;
	out << YAML::Key << "Build" << YAML::Value << YAML::BeginMap;
	out << YAML::Key << "ProductName" << YAML::Value << Build.ProductName;
	out << YAML::Key << "Company" << YAML::Value << Build.Company;
	out << YAML::Key << "Version" << YAML::Value << Build.Version;
	out << YAML::Key << "Icon" << YAML::Value << Build.Icon;
	out << YAML::Key << "DefaultQuality" << YAML::Value << GetQualityTierName(Build.DefaultQuality);
	out << YAML::Key << "GraphicsAPI" << YAML::Value << Build.GraphicsAPI;
	out << YAML::Key << "Scenes" << YAML::Value << YAML::BeginSeq;
	for (const std::string& scene : GetBuildScenes())
	{
		out << YAML::Flow << YAML::BeginMap;
		AssetReference::Write(out, "File", scene);
		out << YAML::EndMap;
	}
	out << YAML::EndSeq;
	out << YAML::EndMap;
	out << YAML::EndMap;
	out << YAML::EndMap;

	return SafeFile::Write(FilePath, std::string(out.c_str()) + "\n", SafeFile::Format::Text, error);
}

bool Project::Create(const std::string& folder, Project& project, std::string& error)
{
	std::error_code fileError;
	const std::filesystem::path directory = std::filesystem::absolute(folder, fileError).lexically_normal();
	// Not inside another project: its folders (Scenes, Scripts, ...) would get a project of their own
	for (std::filesystem::path parent = directory.parent_path(); parent.has_relative_path(); parent = parent.parent_path())
	{
		for (const auto& entry : std::filesystem::directory_iterator(parent, fileError))
		{
			if (entry.path().extension() == FileExtension)
			{
				error = "the folder is inside the project '" + entry.path().generic_string() + "': choose one outside it";
				return false;
			}
		}
	}
	std::filesystem::create_directories(directory, fileError);
	if (!std::filesystem::is_directory(directory, fileError))
	{
		error = "the folder '" + directory.generic_string() + "' can't be made";
		return false;
	}
	for (const auto& entry : std::filesystem::directory_iterator(directory, fileError))
	{
		if (entry.path().extension() == FileExtension)
		{
			error = "the folder has a project already ('" + entry.path().filename().string() + "'): open it";
			return false;
		}
	}

	project = Project();
	const std::filesystem::path name = directory.filename().empty() ? directory.parent_path().filename() : directory.filename();
	project.Name = name.string();
	project.FilePath = (directory / (project.Name + FileExtension)).generic_string();
	std::filesystem::create_directories(project.GetAssetFolder() + "/" + MaterialsFolder, fileError);
	std::filesystem::create_directories(project.GetScenesFolder(), fileError);
	const std::string inputMapPath = project.GetInputMapPath();
	std::filesystem::create_directories(std::filesystem::path(inputMapPath).parent_path(), fileError);
	if (!InputMap::Default().Save(inputMapPath, error))
	{
		return false;
	}
	// Library: what the engine makes from the project's files (the UI's font atlases, 7.2), made again when missing
	const std::filesystem::path gitignore = directory / ".gitignore";
	if (!std::filesystem::exists(gitignore, fileError))
	{
		std::ofstream(gitignore) << "# Made by the engine from the project's files, made again when missing\nLibrary/\nBuild/\n";
	}
	return project.Save(error);
}

Project* Project::GetOpen()
{
	return s_OpenProject.get();
}

void Project::SetOpen(const Project& project)
{
	s_OpenProject = std::make_unique<Project>(project);
	AssetRegistry::Invalidate();
	Log::GetLogger()->info("Project '{0}' opened from '{1}'", project.Name, project.FilePath);
}

void Project::Close()
{
	if (s_OpenProject)
	{
		Log::GetLogger()->info("Project '{0}' closed", s_OpenProject->Name);
	}
	s_OpenProject.reset();
	AssetRegistry::Invalidate();
}

namespace ProjectPaths
{
	// A path relative to a folder, when it is inside it (empty: it isn't)
	static std::filesystem::path RelativeInside(const std::filesystem::path& absolute, const std::filesystem::path& folder)
	{
		const std::filesystem::path relative = absolute.lexically_relative(folder);
		return (!relative.empty() && *relative.begin() != "..") ? relative : std::filesystem::path();
	}

	std::string ToStored(const std::string& path)
	{
		if (path.empty())
		{
			return path;
		}
		std::error_code error;
		// A built game's files are in its pack, not on the disk: its project's paths by their text alone. weakly_canonical
		// asks the file system for each folder, about 0.7 ms a path, and the scripts name files all the time (a shot's
		// sound, a decal, a HUD image)
		if (AssetFiles::IsPackMounted() && Project::GetOpen())
		{
			const std::filesystem::path full = (std::filesystem::current_path(error) / path).lexically_normal();
			const std::filesystem::path relative = RelativeInside(full, Project::GetOpen()->GetDirectory());
			if (!relative.empty())
			{
				return relative.generic_string();
			}
		}
		const std::filesystem::path absolute = std::filesystem::weakly_canonical(path, error);
		if (error)
		{
			return std::filesystem::path(path).generic_string();
		}
		if (const Project* project = Project::GetOpen())
		{
			const std::filesystem::path relative = RelativeInside(absolute, project->GetDirectory());
			if (!relative.empty())
			{
				return relative.generic_string();
			}
		}
		const std::filesystem::path relative = RelativeInside(absolute, std::filesystem::current_path(error));
		return (!relative.empty() ? relative : absolute).generic_string();
	}

	std::string Resolve(const std::string& storedPath)
	{
		const Project* project = Project::GetOpen();
		if (storedPath.empty() || !project || std::filesystem::path(storedPath).is_absolute())
		{
			return storedPath;
		}
		const std::filesystem::path inProject = std::filesystem::path(project->GetDirectory()) / storedPath;
		return AssetFiles::Exists(inProject.generic_string()) ? inProject.generic_string() : storedPath;
	}

	std::string Normalize(const std::string& path)
	{
		return Resolve(ToStored(path));
	}
}
