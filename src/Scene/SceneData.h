#pragma once

#include "Renderer/Lights.h"
#include "Scene.h"

#include "Renderer/Resources/Camera.h"
#include "Renderer/Resources/Model.h"

#include <glm/glm.hpp>

#include <vector>


/**
 * The scene's components in the forms the renderer and the editor work with: the models and their meshes, the lights as
 * lights (Renderer/Lights.h), the water and the probe volume with their placement taken from their transforms. Both read
 * the scene with these every frame (each into its own copies); the editor also writes edited lights back.
 *
 * Lights are entities (SunComponent, PointLightComponent, SpotLightComponent): their position is the transform's
 * translation and they shine along its -Y axis. A light read into its struct, edited and written back gets its direction
 * and position written only when they changed, so going through Euler angles can't make a light drift.
 */
namespace SceneData
{
	// --- Models

	// The model entities, in the order of the hierarchy, and the terrains (TerrainComponent: their chunks are a model too,
	// once made: TerrainRenderer)
	std::vector<EntityID> GetModels(const Scene& scene);
	// The entities the renderer needs each frame, in the hierarchy's order, from one walk through the scene. Terrains are
	// among the models before they have one (made later in the frame): their GetModel may be null
	struct FrameEntities
	{
		std::vector<EntityID> Models, PointLights, SpotLights;
	};
	void CollectFrameEntities(const Scene& scene, FrameEntities& entities);
	Ref<Model> GetModel(const Scene& scene, EntityID model);
	// The part entity of a model's mesh (NoEntity: none)
	EntityID FindPart(const Scene& scene, EntityID model, int meshIndex);
	// The material each mesh of a model is drawn with (in the model's mesh order; the Default material for a mesh without a part)
	std::vector<Ref<Material>> GetMeshMaterials(const Scene& scene, EntityID model);
	// Where a mesh of a model with this transform is drawn (a rigged mesh of a skinned model: by its bones, from the root)
	glm::mat4 GetMeshTransform(const Ref<Model>& model, const Ref<MeshPart>& mesh, const glm::mat4& transform);

	// --- Lights

	enum class LightKind { None, Sun, Point, Spot };

	// The lights' entities, in the order of LightEnvironment's lists (the order of the hierarchy)
	struct LightEntities
	{
		EntityID Sun = NoEntity;
		std::vector<EntityID> PointLights;
		std::vector<EntityID> SpotLights;

		// The entity of a light of the lists (NoEntity: none)
		EntityID Get(LightKind kind, int index) const;
		// The light an entity is (None: it isn't one), and its index in its list
		LightKind Find(EntityID entity, int& index) const;
	};

	// The scene's lights (a scene without a sun gets one that is off)
	LightEntities ReadLights(const Scene& scene, LightEnvironment& lights);
	LightEntities ReadLights(const Scene& scene, const FrameEntities& frameEntities, LightEnvironment& lights);

	glm::vec3 GetEntityPosition(const Scene& scene, EntityID entity);
	void SetEntityPosition(Scene& scene, EntityID entity, const glm::vec3& position);
	// The direction the entity's light travels (its world -Y axis)
	glm::vec3 GetEntityLightDirection(const Scene& scene, EntityID entity);
	void SetEntityLightDirection(Scene& scene, EntityID entity, const glm::vec3& direction);

	DirectionalLight ReadSun(const Scene& scene, EntityID entity);
	// before: the light as read (only what changed is written)
	void WriteSun(Scene& scene, EntityID entity, const DirectionalLight& sun, const DirectionalLight& before);
	PointLight ReadPointLight(const Scene& scene, EntityID entity);
	void WritePointLight(Scene& scene, EntityID entity, const PointLight& light, const PointLight* before = nullptr);
	SpotLight ReadSpotLight(const Scene& scene, EntityID entity);
	void WriteSpotLight(Scene& scene, EntityID entity, const SpotLight& light, const SpotLight* before = nullptr);

	// --- The water and the probe volume (at most one of each)

	// The water's settings with its placement from the entity's transform (translation: center and height, rotation
	// around Y, scale: the size); Enabled when the scene has a water entity. Returns the entity (NoEntity: none).
	EntityID ReadWater(const Scene& scene, WaterSettings& settings);
	// The probe volume's settings with its placement from the entity's transform (translation: the box's center, scale:
	// its size); Exists when the scene has one. Returns the entity (NoEntity: none).
	EntityID ReadProbeVolume(const Scene& scene, ProbeVolumeSettings& settings);
	glm::mat4 GetProbeVolumeTransform(const ProbeVolumeSettings& settings);

	// --- The cameras (CameraComponent, 6.3)

	// Puts a camera where the transform says: at its translation, looking as its rotation says (x: down (positive) and up,
	// as the editor's camera; y: around the vertical axis, 0 looking along -Z). The pitch is limited to -89..89 degrees,
	// as the camera's own.
	void PlaceCamera(Camera& camera, const TransformComponent& transform);
	// Where a camera is and looks, as a transform PlaceCamera takes back (y within -180..180, no roll, scale 1)
	TransformComponent GetCameraPlacement(const Camera& camera);

	// The camera the game is seen through: the first with Primary, else the first there is (NoEntity: none); cameras that
	// draw into a render texture (CameraComponent::Target) are left out
	EntityID FindPrimaryCamera(const Scene& scene);
	// Where a camera entity is in the world and where it looks, as a transform PlaceCamera takes: a child (of a car, a
	// character) is where its parent puts it, turned with the parent around the vertical axis (a parent's tilt isn't
	// followed: only its own Z rolls it, PlaceGameCamera)
	TransformComponent GetGameCameraPlacement(const Scene& scene, EntityID cameraEntity);
	// The direction a camera's rotation looks (x down, y around the vertical axis, 0 along -Z), of length 1
	glm::vec3 GetCameraForward(const glm::vec3& rotation);
	// The camera placed as the game camera's entity is in the world, with its lens (field of view, near and far planes).
	// Its rotation's Z rolls it about where it looks, positive to the left (its top leans left): a script's, while the game
	// plays (the editor keeps a camera level)
	void PlaceGameCamera(Camera& camera, const Scene& scene, EntityID cameraEntity);
}
