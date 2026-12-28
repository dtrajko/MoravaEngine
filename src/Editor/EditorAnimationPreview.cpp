// The animation preview (docs/engine/Game_Engine_Runtime_Guide.html, #animation-preview): an animator controller's (.manim)
// states on their model alone in the Viewport, started from the Animator panel. It has a scene of its own (the model, a
// floor, lights), which the renderer draws instead of the edited one; the edited scene isn't touched, not even its
// models' poses: the preview's model is its own (its geometry shared). Two ways to play:
// - one state: it plays by itself, as its clip was made (no transitions), with a timeline to stop and move in, and the
//   clip's events on it;
// - the state machine: the controller as in the game, its parameters set by hand instead of by scripts.


#include "Animation/AnimatorController.h"
#include "Animation/SceneAnimation.h"

#include "Assets/ModelData.h"

#include "Renderer/Renderer.h"
#include "Renderer/Resources/Model.h"

#include "Scene/SceneLoader.h"

#include "Assets/AssetFiles.h"

#include "Project/Project.h"

#include "Core/Application.h"
#include "Core/FileDialogs.h"
#include "Core/Log.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <map>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>


#include "EditorState.h"


using namespace SceneData;

// Asked for by a panel, done at the start of the next frame (the renderer may be drawing the models now)
struct PreviewRequest
{
	bool Open = false;
	bool Close = false;
	std::string Controller;
	std::string State;
	std::string Layer;
	std::string ModelFile; // chosen by the user (empty: found)
};
static PreviewRequest s_Request;

static bool s_Open = false;
static Scene s_PreviewScene;
static SceneAnimation s_PreviewAnimation;
static RenderSettings s_PreviewRenderSettings;
static ViewOptions s_PreviewViewOptions;
static EntityID s_PreviewEntity = NoEntity;
static std::string s_ControllerFile; // absolute, normalized
static std::string s_ModelName;      // for the bar: the entity's name, or the file's
static std::vector<Ref<Material>> s_AddedMaterials; // the library's only for the preview: gone with it
static std::string s_Problem, s_ProblemController;  // why the last Preview showed nothing, for the Animator panel
static std::map<std::string, std::string> s_ChosenModels; // by controller: the model files the user chose (kept in imgui.ini)

// What plays
static bool s_WholeMachine = false; // the state machine; else one state
static std::string s_State;         // the one state
static std::string s_StateLayer;    // and its layer ("" the base)
static bool s_Playing = true;
static bool s_Loop = true;
static float s_Speed = 1.0f;
static std::vector<std::pair<std::string, float>> s_AskedParameters; // --preview-animation's
static float s_AskedTime = -1.0f;
static std::map<std::string, float> s_EventSeen; // an event's name, and for how much longer its marker shines (seconds)

// The camera goes around a point of the model
static SceneSerializer::EditorView s_ViewBehind; // the edited scene's view, back when the preview closes
static glm::vec3 s_Target = glm::vec3(0.0f);
static float s_Distance = 3.0f;
static float s_Turn = 25.0f, s_Pitch = 8.0f; // degrees; pitch: positive looks down
static float s_ModelSize = 2.0f;
static bool s_FrameModel = false;            // once the first pose is there
enum class CameraDrag { None, Turn, Move };
static CameraDrag s_Drag = CameraDrag::None;

static constexpr float PreviewFieldOfView = 35.0f;
static const ImVec4 s_PreviewColor(0.45f, 0.9f, 0.45f, 1.0f);

static std::string Normalized(const std::string& path)
{
	std::error_code error;
	return std::filesystem::weakly_canonical(std::filesystem::u8path(path), error).generic_u8string();
}

static float s_BarHeight = 0.0f;

float GetAnimationPreviewBarHeight()
{
	return s_Open ? s_BarHeight : 0.0f;
}

bool IsAnimationPreviewOpen()
{
	return s_Open;
}

SceneAnimation* GetPreviewAnimation(const std::string& controllerFile, EntityID& entity, Ref<Model>& model)
{
	if (!s_Open || controllerFile != s_ControllerFile)
	{
		return nullptr;
	}
	entity = s_PreviewEntity;
	model = s_PreviewScene.Get<ModelComponent>(s_PreviewEntity).Model;
	return &s_PreviewAnimation;
}

SceneSerializer::EditorView* GetViewBehindAnimationPreview()
{
	return s_Open ? &s_ViewBehind : nullptr;
}

void RequestAnimationPreview(const std::string& controllerFile, const std::string& state, const std::string& layer)
{
	s_Request = PreviewRequest();
	s_Request.Open = true;
	s_Request.Controller = Normalized(controllerFile);
	s_Request.State = state;
	s_Request.Layer = layer;
}

void RequestCloseAnimationPreview()
{
	s_Request = PreviewRequest();
	s_Request.Close = true;
}

// ---- The scene

// The entity of the edited scene whose model shows the controller: the selected one, else the first that uses it
static EntityID FindAnimatedEntity(const std::string& controllerFile)
{
	const auto uses = [&](EntityID entity)
	{
		const AnimatorComponent* animator = entity != NoEntity ? s_Scene.TryGet<AnimatorComponent>(entity) : nullptr;
		const ModelComponent* model = animator ? s_Scene.TryGet<ModelComponent>(entity) : nullptr;
		return model && model->Model && model->Model->IsSkinned() && Normalized(animator->Controller) == controllerFile;
	};
	const EntityID selected = GetSelectedModel();
	if (uses(selected))
	{
		return selected;
	}
	EntityID found = NoEntity;
	s_Scene.Each<AnimatorComponent>([&](EntityID entity, AnimatorComponent&)
	{
		found = found == NoEntity && uses(entity) ? entity : found;
	});
	return found;
}

// Alone, standing upright at the origin, as large as it was
static void PlaceUpright(EntityID entity, const glm::mat4& world)
{
	TransformComponent& transform = s_PreviewScene.Get<TransformComponent>(entity);
	transform = TransformComponent();
	transform.Scale = glm::vec3(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])));
}

// The edited scene's entity with what hangs on it (a gun in its hand), standing upright at the origin. Its model is loaded
// again (the geometry is shared): a pose belongs to a model, and the edited scene's keeps its own
static EntityID CopyAnimatedEntity(EntityID source)
{
	const EntityID entity = s_PreviewScene.CopySubtree(s_Scene, source, NoEntity);
	std::map<EntityID, Ref<Material>> materials;
	for (EntityID child : s_PreviewScene.GetChildren(entity))
	{
		if (const MeshPartComponent* part = s_PreviewScene.TryGet<MeshPartComponent>(child))
		{
			materials[child] = part->Material;
		}
	}
	if (!SceneLoader::AttachModel(s_PreviewScene, entity, {}))
	{
		return NoEntity;
	}
	for (const auto& [child, material] : materials)
	{
		if (MeshPartComponent* part = s_PreviewScene.TryGet<MeshPartComponent>(child); part && material)
		{
			part->Material = material; // the scene's, which may not be the file's
		}
	}
	PlaceUpright(entity, s_Scene.GetWorldTransform(source));
	return entity;
}

// The project's prefabs and scenes whose text names the controller: the prefabs first (a character as it is meant), then the
// smallest scenes (read soonest)
static std::vector<std::filesystem::path> FindFilesUsing(const std::string& controllerFile)
{
	const Project* project = Project::GetOpen();
	if (!project)
	{
		return {};
	}
	const std::string name = "/" + std::filesystem::u8path(controllerFile).filename().u8string();
	std::vector<std::filesystem::path> files;
	std::error_code error;
	for (const std::string& folder : { project->GetAssetFolder(), project->GetScenesFolder() })
	{
		for (auto it = std::filesystem::recursive_directory_iterator(std::filesystem::u8path(folder), error);
			it != std::filesystem::recursive_directory_iterator(); it.increment(error))
		{
			const std::filesystem::path extension = it->path().extension();
			std::string text;
			if ((extension == SceneSerializer::PrefabExtension || extension == SceneSerializer::FileExtension) &&
				std::find(files.begin(), files.end(), it->path()) == files.end() &&
				AssetFiles::ReadText(it->path().generic_u8string(), text) && text.find(name) != std::string::npos)
			{
				files.push_back(it->path());
			}
		}
	}
	std::sort(files.begin(), files.end(), [&](const std::filesystem::path& a, const std::filesystem::path& b)
	{
		const bool prefabA = a.extension() == SceneSerializer::PrefabExtension, prefabB = b.extension() == SceneSerializer::PrefabExtension;
		return prefabA != prefabB ? prefabA : std::filesystem::file_size(a, error) < std::filesystem::file_size(b, error);
	});
	return files;
}

// The model that uses the controller in one of the project's prefabs or scenes, with what hangs on it: no scene has to be
// open. Only that model is loaded, not the scene's others
static EntityID LoadAnimatedEntity(const std::string& controllerFile)
{
	for (const std::filesystem::path& path : FindFilesUsing(controllerFile))
	{
		const std::string file = path.generic_u8string();
		Scene scene;
		std::unordered_map<EntityID, SceneSerializer::MaterialRef> materials;
		std::vector<EntityID> created;
		std::string name, error;
		RenderSettings settings;
		const bool read = path.extension() == SceneSerializer::PrefabExtension ?
			SceneSerializer::DeserializePrefab(file, scene, NoEntity, nullptr, materials, created, error) :
			SceneSerializer::Deserialize(file, scene, name, settings, materials, error);
		if (!read)
		{
			Log::GetLogger()->warn("Animation preview: '{0}' could not be read: {1}", file, error);
			continue;
		}
		std::vector<EntityID> users;
		scene.Each<AnimatorComponent>([&](EntityID entity, AnimatorComponent& animator)
		{
			if (scene.Has<ModelComponent>(entity) && Normalized(animator.Controller) == controllerFile)
			{
				users.push_back(entity);
			}
		});
		for (EntityID user : users)
		{
			if (!SceneLoader::AttachModel(scene, user, materials) || !scene.Get<ModelComponent>(user).Model->IsSkinned())
			{
				continue;
			}
			for (EntityID entity : std::vector<EntityID>(scene.GetSubtree(user)))
			{
				if (entity != user && scene.Exists(entity) && scene.Has<ModelComponent>(entity) && !SceneLoader::AttachModel(scene, entity, materials))
				{
					scene.DestroyEntity(entity); // (logged) the character without it
				}
			}
			const EntityID copy = s_PreviewScene.CopySubtree(scene, user, NoEntity);
			PlaceUpright(copy, scene.GetWorldTransform(user));
			s_ModelName = scene.Get<NameComponent>(user).Name + " (" + path.filename().u8string() + ")";
			return copy;
		}
	}
	return NoEntity;
}

// The materials the preview's models brought into the library: not the user's, so the panels don't list them
static void HideAddedMaterials(const std::vector<Ref<Material>>& before)
{
	for (Ref<Material> material : MaterialLibrary::GetMaterials())
	{
		if (std::find(before.begin(), before.end(), material) == before.end())
		{
			material->SetInternal(true);
			s_AddedMaterials.push_back(material);
		}
	}
}

// Out of the library again, but for one the edited scene uses by now (the same model added to it meanwhile)
static void RemoveAddedMaterials()
{
	for (Ref<Material> material : s_AddedMaterials)
	{
		bool used = false;
		s_Scene.Each<MeshPartComponent>([&](EntityID, MeshPartComponent& part) { used |= part.Material == material; });
		if (used)
		{
			material->SetInternal(false);
			continue;
		}
		if (s_SelectedMaterial == material)
		{
			s_SelectedMaterial = Ref<Material>();
		}
		MaterialLibrary::Remove(material);
	}
	s_AddedMaterials.clear();
}

static void ShowProblem(const std::string& controllerFile, const std::string& problem)
{
	s_Problem = problem;
	s_ProblemController = controllerFile;
	Log::GetLogger()->warn("Animation preview: {0}", problem);
}

static Ref<Material> s_FloorMaterial;

// A gray square to stand on
static void AddFloor(float height, float half)
{
	ModelData data;
	for (int corner = 0; corner < 4; corner++)
	{
		const float x = corner == 1 || corner == 2 ? 1.0f : -1.0f, z = corner >= 2 ? 1.0f : -1.0f;
		Vertex vertex;
		vertex.Position = glm::vec3(x * half, 0.0f, z * half);
		vertex.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
		vertex.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
		vertex.Binormal = glm::vec3(0.0f, 0.0f, 1.0f);
		vertex.Texcoord = glm::vec2(x, z) * half;
		data.StaticVertices.push_back(vertex);
	}
	data.Indices = { { 0, 2, 1 }, { 0, 3, 2 } };
	ModelMeshData mesh;
	mesh.Name = "Floor";
	mesh.IndexCount = 6;
	mesh.VertexCount = 4;
	mesh.TriangleCount = 2;
	mesh.BoundsMin = glm::vec3(-half, 0.0f, -half);
	mesh.BoundsMax = glm::vec3(half, 0.0f, half);
	data.Meshes.push_back(mesh);
	ModelMaterialData material; // (the part's is drawn)
	material.Name = "Floor";
	data.Materials.push_back(material);
	AnimationSkeleton::SourceNode root;
	root.Name = "Floor";
	data.Nodes.push_back(root);
	data.NodeMeshes = { { 0 } };

	const EntityID entity = s_PreviewScene.CreateEntity("Floor");
	ModelComponent& component = s_PreviewScene.Add<ModelComponent>(entity);
	component.Model = Ref<Model>::Create("Animation preview floor", std::move(data));
	s_PreviewScene.Get<TransformComponent>(entity).Translation.y = height;
	const EntityID partEntity = s_PreviewScene.CreateEntity("Floor", entity);
	s_FloorMaterial = MaterialLibrary::CreateMaterial("Animation preview floor");
	s_FloorMaterial->SetInternal(true);
	s_FloorMaterial->Get<glm::vec3>("u_MaterialUniforms.AlbedoColor") = glm::vec3(0.16f, 0.17f, 0.19f);
	s_FloorMaterial->Get<float>("u_MaterialUniforms.Roughness") = 0.9f;
	s_PreviewScene.Add<MeshPartComponent>(partEntity).Material = s_FloorMaterial;
}

// The model's box as it is posed now, in the preview's scene
static AABB GetPreviewBounds()
{
	const Ref<Model> model = s_PreviewScene.Get<ModelComponent>(s_PreviewEntity).Model;
	const glm::mat4 world = s_PreviewScene.GetWorldTransform(s_PreviewEntity) * model->GetRootTransform();
	AABB box;
	if (!model->GetPosedBounds(box))
	{
		return AABB(glm::vec3(-0.5f, 0.0f, -0.5f), glm::vec3(0.5f, 1.8f, 0.5f));
	}
	glm::vec3 low(std::numeric_limits<float>::max()), high(-std::numeric_limits<float>::max());
	for (int corner = 0; corner < 8; corner++)
	{
		const glm::vec3 point = glm::vec3(world * glm::vec4((corner & 1) ? box.Max.x : box.Min.x, (corner & 2) ? box.Max.y : box.Min.y,
			(corner & 4) ? box.Max.z : box.Min.z, 1.0f));
		low = glm::min(low, point);
		high = glm::max(high, point);
	}
	return AABB(low, high);
}

// The floor under the model, the lights and the camera, as large and as far as the model needs
static void FitToModel()
{
	const AABB box = GetPreviewBounds();
	const glm::vec3 size = box.Max - box.Min;
	s_ModelSize = std::max({ size.x, size.y, size.z, 0.01f });
	s_Target = (box.Min + box.Max) * 0.5f;
	s_Distance = 0.5f * s_ModelSize / std::tan(glm::radians(PreviewFieldOfView * 0.5f)) * 1.5f;
	// Made with its feet at the origin (nearly every character): the floor is there, though a pose lifts them
	AddFloor(std::abs(box.Min.y) < 0.15f * s_ModelSize ? 0.0f : box.Min.y, 12.0f * s_ModelSize);
}

static void AddLights()
{
	// The edited scene's environment map stays loaded (reading another one takes seconds): its light, blurred behind the
	// model, without haze and without an exposure that changes
	if (const EnvironmentComponent* environment = s_Scene.TryGet<EnvironmentComponent>(s_Scene.FindFirst<EnvironmentComponent>()))
	{
		EnvironmentComponent& copy = s_PreviewScene.Add<EnvironmentComponent>(s_PreviewScene.CreateEntity("Environment"));
		copy = *environment;
		copy.Haze.Enabled = false;
		copy.EyeAdaptation.Enabled = false;
		copy.VolumetricLight.Enabled = false;
		copy.SkyboxLod = 6.0f;
	}
	const EntityID sunEntity = s_PreviewScene.CreateEntity("Sun");
	SunComponent& sun = s_PreviewScene.Add<SunComponent>(sunEntity);
	sun.Intensity = 2.5f;
	s_PreviewScene.Get<TransformComponent>(sunEntity).Rotation = glm::vec3(38.0f, 0.0f, -28.0f); // from the front, above the right shoulder
}

static void PlayPreviewState(const std::string& state, const std::string& layer)
{
	s_State = state;
	s_StateLayer = layer;
	s_PreviewAnimation.Play(s_PreviewEntity, state, 0.0f, layer);
	// A layer faded in by a parameter shows
	if (const auto controller = s_PreviewAnimation.GetController(s_PreviewEntity); controller && !layer.empty())
	{
		const int index = controller->FindLayer(layer);
		if (index >= 0 && !controller->Layers[index].WeightParameter.empty())
		{
			s_PreviewAnimation.SetParameter(s_PreviewEntity, controller->Layers[index].WeightParameter, AnimatorParameterType::Float, 1.0f);
		}
	}
}

void CloseAnimationPreview()
{
	if (!s_Open)
	{
		return;
	}
	Renderer::WaitIdle(); // a frame in flight may still draw the preview's models
	s_PreviewAnimation.Stop();
	s_PreviewScene.Clear();
	if (s_FloorMaterial)
	{
		MaterialLibrary::Remove(s_FloorMaterial);
		s_FloorMaterial = Ref<Material>();
	}
	RemoveAddedMaterials();
	s_PreviewEntity = NoEntity;
	s_Open = false;
	s_Drag = CameraDrag::None;
	SetEditorView(s_ViewBehind);
	Renderer::OnSceneReplaced();
	Log::GetLogger()->info("Animation preview: closed, the scene is back");
}

static void OpenPreview(const PreviewRequest& request)
{
	s_Problem.clear();
	const std::shared_ptr<AnimatorController> controller = AnimatorControllerLibrary::Get(request.Controller);
	if (!controller || controller->States.empty())
	{
		ShowProblem(request.Controller, "Nothing to preview: the controller has no states.");
		return;
	}
	// The same controller open already: only another state
	if (s_Open && request.Controller == s_ControllerFile && request.ModelFile.empty())
	{
		s_WholeMachine = request.State.empty() && s_WholeMachine;
		s_Playing = true;
		if (!request.State.empty())
		{
			PlayPreviewState(request.State, request.Layer);
		}
		FocusViewportNextFrame(); // Space and Escape are the preview's, not the pressed button's
		return;
	}

	// The model: chosen now, an entity's of the open scene, the one chosen for this controller before, or one of the
	// project's prefabs and scenes
	const EntityID source = request.ModelFile.empty() ? FindAnimatedEntity(request.Controller) : NoEntity;
	std::string modelFile = request.ModelFile;
	if (source == NoEntity && modelFile.empty())
	{
		const auto chosen = s_ChosenModels.find(request.Controller);
		modelFile = chosen != s_ChosenModels.end() && std::filesystem::exists(std::filesystem::u8path(chosen->second)) ? chosen->second : std::string();
	}
	CloseAnimationPreview();
	Renderer::WaitIdle();
	const std::vector<Ref<Material>> materialsBefore = MaterialLibrary::GetMaterials();

	EntityID entity = NoEntity;
	if (source != NoEntity)
	{
		entity = CopyAnimatedEntity(source);
		s_ModelName = s_Scene.Get<NameComponent>(source).Name;
	}
	else if (!modelFile.empty())
	{
		entity = SceneLoader::AddModel(s_PreviewScene, modelFile);
		s_ModelName = std::filesystem::u8path(modelFile).filename().u8string();
	}
	else
	{
		entity = LoadAnimatedEntity(request.Controller);
	}
	HideAddedMaterials(materialsBefore);
	const ModelComponent* model = entity != NoEntity ? s_PreviewScene.TryGet<ModelComponent>(entity) : nullptr;
	if (!model || !model->Model || !model->Model->IsSkinned())
	{
		s_PreviewScene.Clear();
		RemoveAddedMaterials();
		ShowProblem(request.Controller, source == NoEntity && modelFile.empty() ?
			"No model to show it on: none of the project's prefabs and scenes uses this controller. Choose one with Model..." :
			"'" + s_ModelName + "' can't show animations: it has no skeleton. Choose another with Model...");
		return;
	}
	if (!request.ModelFile.empty())
	{
		s_ChosenModels[request.Controller] = request.ModelFile;
		SaveEditorSettings();
	}
	if (!s_PreviewScene.Has<AnimatorComponent>(entity))
	{
		s_PreviewScene.Add<AnimatorComponent>(entity);
	}
	s_PreviewScene.Get<AnimatorComponent>(entity).Controller = request.Controller;
	// A first person's arms, a body hidden from its own eyes, a weapon put away: all seen here
	s_PreviewScene.Each<ModelComponent>([](EntityID, ModelComponent& component)
	{
		component.HiddenInMainView = component.ViewModel = false;
	});
	s_PreviewScene.Get<ModelComponent>(entity).Visible = true;
	AddLights();

	s_ViewBehind = GetEditorView();
	s_PreviewEntity = entity;
	s_ControllerFile = request.Controller;
	s_Open = true;
	s_WholeMachine = false;
	s_Playing = true;
	s_Turn = 25.0f;
	s_Pitch = 8.0f;
	s_FrameModel = true;
	s_EventSeen.clear();
	s_PreviewAnimation.Start(s_PreviewScene);
	const bool named = !request.State.empty();
	PlayPreviewState(named ? request.State : controller->States[std::max(controller->GetEntryState(), 0)].Name, named ? request.Layer : std::string());
	Renderer::OnSceneReplaced();
	FocusViewportNextFrame();
	Log::GetLogger()->info("Animation preview: '{0}' on '{1}', state '{2}'", std::filesystem::u8path(s_ControllerFile).filename().u8string(),
		s_ModelName, s_State);
}

// ---- Each frame

// The state shown: its settings (nullptr: gone, by an edit) and what it does now
static const AnimatorState* GetShownState(SceneAnimation::LayerInfo& live)
{
	SceneAnimation::Info info;
	const std::shared_ptr<AnimatorController> controller = s_PreviewAnimation.GetController(s_PreviewEntity);
	if (!controller || !s_PreviewAnimation.GetInfo(s_PreviewEntity, info))
	{
		return nullptr;
	}
	const std::string layer = s_WholeMachine ? std::string() : s_StateLayer;
	live = info;
	for (const SceneAnimation::LayerInfo& other : info.Layers)
	{
		if (!layer.empty() && other.Name == layer)
		{
			live = other;
		}
	}
	const AnimatorStateMachine* machine = controller->GetMachine(layer.empty() ? -1 : controller->FindLayer(layer));
	const int state = machine ? machine->FindState(live.State) : -1;
	return state >= 0 ? &machine->States[state] : nullptr;
}

static void PlacePreviewCamera(Camera* camera)
{
	TransformComponent placement;
	placement.Rotation = glm::vec3(s_Pitch, s_Turn, 0.0f);
	placement.Translation = s_Target - GetCameraForward(placement.Rotation) * s_Distance;
	PlaceCamera(*camera, placement);
	camera->SetPerspectiveVerticalFOV(PreviewFieldOfView);
	camera->SetPerspectiveNearClip(std::clamp(s_Distance * 0.01f, 0.001f, 0.1f));
	camera->SetPerspectiveFarClip(1000.0f);
}

bool UpdateAnimationPreview(Camera* camera, float frameTime)
{
	// --preview-animation on the command line, once the startup scene is open
	static bool commandLineDone = false, panelOpened = false;
	static int frames = 0; // (the startup scene opens in the first)
	const std::string& asked = Application::Get()->GetCommandLine().PreviewAnimation;
	if (!commandLineDone && !panelOpened && !asked.empty() && ++frames == 3)
	{
		// The Animator panel in this frame, the preview in the next: the Viewport has the keyboard last
		panelOpened = OpenAnimatorController(asked.substr(0, asked.find(',')));
		if (!panelOpened)
		{
			Log::GetLogger()->warn("--preview-animation: the controller's project isn't open (--project)");
		}
	}
	else if (!commandLineDone && panelOpened)
	{
		commandLineDone = true;
		std::vector<std::string> parts(1);
		for (char c : asked)
		{
			if (c == ',') parts.emplace_back();
			else parts.back() += c;
		}
		std::string state, layer;
		for (size_t p = 1; p < parts.size(); p++)
		{
			const size_t equals = parts[p].find('='), colon = parts[p].find(':');
			if (equals != std::string::npos)
			{
				s_AskedParameters.emplace_back(parts[p].substr(0, equals), (float)std::atof(parts[p].c_str() + equals + 1));
			}
			else if (parts[p][0] == '@')
			{
				s_AskedTime = (float)std::atof(parts[p].c_str() + 1);
			}
			else if (parts[p] == "once")
			{
				s_Loop = false;
			}
			else
			{
				state = colon == std::string::npos ? parts[p] : parts[p].substr(colon + 1);
				layer = colon == std::string::npos ? std::string() : parts[p].substr(0, colon);
			}
		}
		OpenPreview([&]
		{
			PreviewRequest open;
			open.Controller = Normalized(parts[0]);
			open.State = state == "*" ? std::string() : state;
			open.Layer = layer;
			return open;
		}());
		s_WholeMachine = s_Open && state == "*";
		for (const auto& [name, value] : s_AskedParameters)
		{
			const std::shared_ptr<AnimatorController> controller = s_Open ? s_PreviewAnimation.GetController(s_PreviewEntity) : nullptr;
			const int parameter = controller ? controller->FindParameter(name) : -1;
			if (parameter >= 0)
			{
				s_PreviewAnimation.SetParameter(s_PreviewEntity, name, controller->Parameters[parameter].Type, value);
			}
			else
			{
				Log::GetLogger()->warn("--preview-animation: no parameter '{0}'", name);
			}
		}
		if (s_Open && s_AskedTime >= 0.0f)
		{
			s_Playing = false;
			s_PreviewAnimation.Seek(s_PreviewEntity, s_AskedTime, s_StateLayer);
		}
	}

	const PreviewRequest request = s_Request;
	s_Request = PreviewRequest();
	if (request.Close || IsPlaying())
	{
		CloseAnimationPreview();
	}
	else if (request.Open)
	{
		OpenPreview(request);
	}
	if (!s_Open)
	{
		return false;
	}

	s_PreviewAnimation.SetHeldStates(!s_WholeMachine);
	s_PreviewAnimation.Update(s_Playing ? frameTime * s_Speed : 0.0f);
	for (auto& [name, time] : s_EventSeen)
	{
		time = std::max(time - frameTime, 0.0f);
	}
	for (const SceneAnimation::Event& event : s_PreviewAnimation.GetEvents())
	{
		s_EventSeen[event.Name] = 0.35f;
	}
	SceneAnimation::LayerInfo live;
	const AnimatorState* state = GetShownState(live);
	if (state && !s_WholeMachine)
	{
		s_State = live.State; // renamed or deleted in the Animator panel
		const float end = state->Speed < 0.0f ? 0.0f : 1.0f;
		const bool over = end > 0.0f ? live.NormalizedTime >= 1.0f : live.NormalizedTime <= 0.0f;
		if (s_Playing && over && (s_Loop ? !state->Loop || end == 0.0f : true))
		{
			// Around again, or held on the last frame
			s_PreviewAnimation.Seek(s_PreviewEntity, s_Loop ? 1.0f - end : (state->Loop ? std::abs(end - 0.0001f) : end), s_StateLayer);
			s_PreviewAnimation.Update(0.0f);
			s_Playing = s_Loop;
		}
	}
	if (s_FrameModel)
	{
		s_FrameModel = false;
		FitToModel();
	}
	PlacePreviewCamera(camera);

	// Drawn as the scene is (its quality), without its grid, overlays and game UI
	s_PreviewRenderSettings = s_RenderSettings;
	s_PreviewViewOptions = ViewOptions();
	s_PreviewViewOptions.DebugView = s_ViewOptions.DebugView;
	s_PreviewViewOptions.DebugViewDepthRange = s_ViewOptions.DebugViewDepthRange;
	s_PreviewViewOptions.DebugViewMotionScale = s_ViewOptions.DebugViewMotionScale;
	s_PreviewViewOptions.PathTracer = s_ViewOptions.PathTracer;
	return true;
}

bool SetAnimationPreviewScene()
{
	if (!s_Open)
	{
		return false;
	}
	Renderer::SetScene(&s_PreviewScene, &s_PreviewRenderSettings, &s_PreviewViewOptions);
	return true;
}

// ---- In the Viewport

static void SetPreviewTime(float normalized, bool stop)
{
	s_Playing = s_Playing && !stop;
	s_PreviewAnimation.Seek(s_PreviewEntity, normalized, s_StateLayer);
}

// The state's clip from its start to its end, with its events: a click or a drag goes there
static void DrawTimeline(const AnimatorState& state, const SceneAnimation::LayerInfo& live, float length)
{
	const float shown = state.Loop ? live.NormalizedTime - std::floor(live.NormalizedTime) : std::clamp(live.NormalizedTime, 0.0f, 1.0f);
	const ImVec2 min = ImGui::GetCursorScreenPos();
	const ImVec2 size(std::max(ImGui::GetContentRegionAvail().x, 40.0f), ImGui::GetFrameHeight());
	ImGui::InvisibleButton("##Timeline", size);
	const bool hovered = ImGui::IsItemHovered();
	const float mouse = std::clamp((ImGui::GetMousePos().x - min.x) / size.x, 0.0f, 0.9999f);
	if (ImGui::IsItemActive() && !s_WholeMachine)
	{
		SetPreviewTime(mouse, true);
	}
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImVec2 max(min.x + size.x, min.y + size.y);
	drawList->AddRectFilled(min, max, IM_COL32(60, 62, 68, 230), 3.0f);
	drawList->AddRectFilled(min, ImVec2(min.x + size.x * shown, max.y), IM_COL32(70, 110, 160, 230), 3.0f);
	for (const AnimatorEvent& event : state.Events)
	{
		const float x = min.x + size.x * std::clamp(event.Time, 0.0f, 1.0f);
		const auto seen = s_EventSeen.find(event.Name);
		const bool shines = seen != s_EventSeen.end() && seen->second > 0.0f;
		const ImU32 color = shines ? IM_COL32(255, 225, 90, 255) : IM_COL32(225, 150, 60, 255);
		drawList->AddLine(ImVec2(x, min.y), ImVec2(x, max.y), color, shines ? 3.0f : 1.5f);
		drawList->AddTriangleFilled(ImVec2(x - 5.0f, min.y - 5.0f), ImVec2(x + 5.0f, min.y - 5.0f), ImVec2(x, min.y + 3.0f), color);
		if (hovered && std::abs(ImGui::GetMousePos().x - x) < 6.0f)
		{
			ImGui::SetTooltip("%s at %.2f (%.2f s)", event.Name.c_str(), event.Time, event.Time * length);
		}
	}
	const float x = min.x + size.x * shown;
	drawList->AddLine(ImVec2(x, min.y - 2.0f), ImVec2(x, max.y + 2.0f), IM_COL32(255, 255, 255, 255), 2.0f);
	char text[64];
	snprintf(text, sizeof(text), "%.2f / %.2f s", shown * length, length);
	drawList->AddText(ImVec2(min.x + 8.0f, min.y + (size.y - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(240, 240, 240, 255), text);
}

// A list of the controller's states, the layers' under their names
static void StateChoice(const AnimatorController& controller, float width)
{
	ImGui::SetNextItemWidth(width);
	const std::string label = s_StateLayer.empty() ? s_State : s_StateLayer + ": " + s_State;
	if (!ImGui::BeginCombo("##State", label.c_str(), ImGuiComboFlags_HeightLarge))
	{
		return;
	}
	for (int layer = -1; layer < (int)controller.Layers.size(); layer++)
	{
		const std::string name = layer < 0 ? std::string() : controller.Layers[layer].Name;
		if (layer >= 0)
		{
			ImGui::SeparatorText(name.c_str());
		}
		ImGui::PushID(layer);
		for (const AnimatorState& state : controller.GetMachine(layer)->States)
		{
			if (ImGui::Selectable(state.Name.c_str(), name == s_StateLayer && state.Name == s_State))
			{
				PlayPreviewState(state.Name, name);
				s_Playing = true;
			}
		}
		ImGui::PopID();
	}
	ImGui::EndCombo();
}

// The parameters, set by hand: all of them for the state machine, for one state the one that blends its clips
static void ParameterChoices(const AnimatorController& controller, const AnimatorState* state)
{
	for (const AnimatorParameter& parameter : controller.Parameters)
	{
		if (!s_WholeMachine && (!state || state->Blend.empty() || state->BlendParameter != parameter.Name))
		{
			continue;
		}
		float value = 0.0f;
		s_PreviewAnimation.GetParameter(s_PreviewEntity, parameter.Name, parameter.Type, value);
		ImGui::PushID(parameter.Name.c_str());
		if (parameter.Type == AnimatorParameterType::Float)
		{
			// The values that matter: the blends' thresholds, and those the transitions compare with
			float low = std::min(0.0f, parameter.Default), high = std::max(1.0f, parameter.Default);
			for (int layer = -1; layer < (int)controller.Layers.size(); layer++)
			{
				const AnimatorStateMachine& machine = *controller.GetMachine(layer);
				for (const AnimatorState& other : machine.States)
				{
					for (const AnimatorBlendClip& clip : other.Blend)
					{
						if (other.BlendParameter == parameter.Name)
						{
							low = std::min(low, clip.Threshold);
							high = std::max(high, clip.Threshold);
						}
					}
				}
				for (const AnimatorTransition& transition : machine.Transitions)
				{
					for (const AnimatorCondition& condition : transition.Conditions)
					{
						if (condition.Parameter == parameter.Name)
						{
							low = std::min(low, condition.Value * 1.5f);
							high = std::max(high, condition.Value * 1.5f);
						}
					}
				}
			}
			ImGui::SetNextItemWidth(130.0f);
			if (ImGui::SliderFloat(parameter.Name.c_str(), &value, low, high, "%.2f"))
			{
				s_PreviewAnimation.SetParameter(s_PreviewEntity, parameter.Name, parameter.Type, value);
			}
		}
		else if (parameter.Type == AnimatorParameterType::Bool)
		{
			bool on = value != 0.0f;
			if (ImGui::Checkbox(parameter.Name.c_str(), &on))
			{
				s_PreviewAnimation.SetParameter(s_PreviewEntity, parameter.Name, parameter.Type, on ? 1.0f : 0.0f);
			}
		}
		else if (ImGui::Button(parameter.Name.c_str()))
		{
			s_PreviewAnimation.SetParameter(s_PreviewEntity, parameter.Name, parameter.Type, 1.0f);
		}
		ImGui::PopID();
	}
}

// Drag: around the model; middle button or Shift: sideways; the wheel: nearer and farther
static void HandlePreviewCamera(bool imageHovered)
{
	const ImGuiIO& io = ImGui::GetIO();
	if (imageHovered && s_Drag == CameraDrag::None)
	{
		const bool shift = io.KeyShift || io.KeyCtrl; // (the same modifier in the Viewport)
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || (shift && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))
		{
			s_Drag = CameraDrag::Move;
		}
		else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		{
			s_Drag = CameraDrag::Turn;
		}
	}
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle))
	{
		s_Drag = CameraDrag::None;
	}
	if (s_Drag == CameraDrag::Turn)
	{
		s_Turn = std::remainder(s_Turn - io.MouseDelta.x * 0.35f, 360.0f);
		s_Pitch = std::clamp(s_Pitch + io.MouseDelta.y * 0.3f, -30.0f, 89.0f);
	}
	else if (s_Drag == CameraDrag::Move)
	{
		const glm::vec3 forward = GetCameraForward(glm::vec3(s_Pitch, s_Turn, 0.0f));
		const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
		const float scale = s_Distance * 0.0012f;
		s_Target += (glm::cross(right, forward) * io.MouseDelta.y - right * io.MouseDelta.x) * scale;
	}
	if (imageHovered && io.MouseWheel != 0.0f)
	{
		s_Distance = std::clamp(s_Distance * std::pow(0.88f, io.MouseWheel), 0.2f * s_ModelSize, 10.0f * s_ModelSize);
	}
}

void OnImGuiRenderAnimationPreview(const ImVec2& imageMin, const ImVec2& imageSize, bool imageHovered)
{
	HandlePreviewCamera(imageHovered);
	const std::shared_ptr<AnimatorController> controller = s_PreviewAnimation.GetController(s_PreviewEntity);
	SceneAnimation::LayerInfo live;
	const AnimatorState* state = GetShownState(live);
	if (!controller || imageSize.x < 100.0f || imageSize.y < 100.0f)
	{
		return;
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::GetIO().WantTextInput &&
		!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
		{
			s_Playing = !s_Playing;
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !s_ViewportFullscreen)
		{
			RequestCloseAnimationPreview();
		}
	}

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.10f, 0.12f, 0.85f));
	const float line = ImGui::GetFrameHeight(), margin = 8.0f;
	const ImGuiChildFlags flags = ImGuiChildFlags_AlwaysUseWindowPadding;
	const ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNavInputs;

	// On top: the way back, what is shown, and one state or the state machine (in a narrow Viewport on a second line)
	const std::string title = std::filesystem::u8path(s_ControllerFile).filename().u8string() + " on " + s_ModelName;
	const char* back = "Back to scene";
	const auto textWidth = [](const char* text) { return ImGui::CalcTextSize(text).x; };
	const bool twoLines = imageSize.x < textWidth(back) + textWidth("Preview:") + textWidth(title.c_str()) + textWidth("One state State machine") + 4.0f * line + 40.0f;
	const float top = (twoLines ? 2.0f * line + ImGui::GetStyle().ItemSpacing.y : line) + 12.0f;
	s_BarHeight = top;
	ImGui::SetCursorScreenPos(ImVec2(imageMin.x, imageMin.y));
	if (ImGui::BeginChild("##PreviewTop", ImVec2(imageSize.x, top), flags, windowFlags))
	{
		if (ImGui::Button(back))
		{
			RequestCloseAnimationPreview();
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Escape");
		}
		ImGui::SameLine();
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(s_PreviewColor, "Preview:");
		ImGui::SameLine();
		ImGui::TextUnformatted(title.c_str());
		if (!twoLines)
		{
			ImGui::SameLine(0.0f, 20.0f);
		}
		if (ImGui::RadioButton("One state", !s_WholeMachine) && s_WholeMachine)
		{
			s_WholeMachine = false;
			PlayPreviewState(live.State, std::string()); // the one it is in
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("One state plays by itself, as its clip was made: no transitions");
		}
		ImGui::SameLine();
		if (ImGui::RadioButton("State machine", s_WholeMachine) && !s_WholeMachine)
		{
			s_WholeMachine = s_Playing = true;
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("The controller as in the game: set the parameters and watch its transitions");
		}
	}
	ImGui::EndChild();

	// The parameters, under it on the left
	const bool blends = state && !state->Blend.empty();
	if (!controller->Parameters.empty() && (s_WholeMachine || blends))
	{
		ImGui::SetCursorScreenPos(ImVec2(imageMin.x + margin, imageMin.y + top + 34.0f)); // (the frame rate is between them)
		ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(imageSize.x, std::max(imageSize.y - top - 34.0f - 2.0f * line - 50.0f, 40.0f)));
		if (ImGui::BeginChild("##PreviewParameters", ImVec2(0.0f, 0.0f), flags | ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY))
		{
			ParameterChoices(*controller, state);
		}
		ImGui::EndChild();
	}

	// Below: the timeline, under it play and the state
	const float bottom = 2.0f * line + 24.0f;
	ImGui::SetCursorScreenPos(ImVec2(imageMin.x, imageMin.y + imageSize.y - bottom));
	if (ImGui::BeginChild("##PreviewBottom", ImVec2(imageSize.x, bottom), flags, windowFlags))
	{
		ImGui::SetCursorPosY(10.0f);
		if (state)
		{
			DrawTimeline(*state, live, s_PreviewAnimation.GetCurrentLength(s_PreviewEntity, s_WholeMachine ? std::string() : s_StateLayer));
		}
		if (ImGui::Button(s_Playing ? "Pause" : "Play", ImVec2(56.0f, 0.0f)))
		{
			s_Playing = !s_Playing;
			if (s_Playing && !s_Loop && !s_WholeMachine && live.NormalizedTime >= 0.999f)
			{
				SetPreviewTime(0.0f, false); // from the start again
			}
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Space");
		}
		ImGui::SameLine();
		if (s_WholeMachine)
		{
			ImGui::AlignTextToFramePadding();
			const std::string text = live.InTransition && !live.PreviousState.empty() ? live.PreviousState + " -> " + live.State : live.State;
			ImGui::TextColored(s_PreviewColor, "%-20s", text.c_str());
			ImGui::SameLine();
		}
		else
		{
			StateChoice(*controller, std::clamp(imageSize.x - 280.0f, 80.0f, 220.0f));
			ImGui::SameLine();
			ImGui::Checkbox("Loop", &s_Loop);
			ImGui::SameLine();
		}
		ImGui::SetNextItemWidth(80.0f);
		ImGui::SliderFloat("##Speed", &s_Speed, 0.1f, 2.0f, "%.2fx");
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("How fast it plays (Ctrl + click: type it)");
		}
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
	ImGui::PopStyleVar();
}

// The Animator panel's: Preview, and the model when the scene has none that uses the controller
void AnimationPreviewButtons(const std::string& controllerFile)
{
	const bool open = s_Open && controllerFile == s_ControllerFile;
	ImGui::BeginDisabled(IsPlaying());
	if (ImGui::Button(open ? "Close Preview" : "Preview"))
	{
		if (open)
		{
			RequestCloseAnimationPreview();
		}
		else
		{
			RequestAnimationPreview(controllerFile);
		}
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip(IsPlaying() ? "Not while the game runs" : "The controller's animations in the Viewport, on the model alone (the scene comes back after).\n"
			"The arrow beside a state shows that one");
	}
	ImGui::SameLine();
	if (ImGui::Button("Model..."))
	{
		const std::string file = FileDialogs::OpenFile({ { "Model", "fbx,glb,gltf,dae" } }, GetAssetFolderForDialog());
		if (!file.empty())
		{
			RequestAnimationPreview(controllerFile);
			s_Request.ModelFile = file;
		}
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("Preview on another model. Without one: the selected entity's, or one of the scene that uses this\n"
			"controller, or the model chosen here before, or one of the project's prefabs and scenes");
	}
	ImGui::EndDisabled();
	if (!open && !s_Problem.empty() && s_ProblemController == controllerFile)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.3f, 1.0f));
		ImGui::TextWrapped("%s", s_Problem.c_str());
		ImGui::PopStyleColor();
	}
}

// ---- imgui.ini: the models chosen, a line each

bool ReadAnimationPreviewSetting(const char* line)
{
	static const std::string key = "PreviewModel=";
	const std::string text = line;
	const size_t separator = text.find('|');
	if (text.rfind(key, 0) != 0 || separator == std::string::npos)
	{
		return false;
	}
	s_ChosenModels[text.substr(key.size(), separator - key.size())] = text.substr(separator + 1);
	return true;
}

void WriteAnimationPreviewSettings(ImGuiTextBuffer* buffer)
{
	for (const auto& [controller, model] : s_ChosenModels)
	{
		buffer->appendf("PreviewModel=%s|%s\n", controller.c_str(), model.c_str());
	}
}
