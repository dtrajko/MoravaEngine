#pragma once

#include "Renderer/AntialiasingMode.h"

#include "Renderer/Probes.h"
#include "Renderer/Water.h"

#include "Core/Ref.h"

#include "Audio/AudioBus.h"

#include "Navigation/NavMeshSettings.h"

#include "Scripting/ScriptField.h"

#include "World/Effects.h"
#include "World/Foliage.h"
#include "World/Particles.h"
#include "World/Trails.h"
#include "World/Terrain.h"

#include <glm/glm.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>


class Model;
class Material;
class NavMesh;
struct NavMeshData;

/**
 * The components of the EditorAppScene scene (Scene): plain data, no logic beyond small helpers. Every
 * entity has an ID, a name, a place in the hierarchy and a transform; the other components say what it is.
 *
 * Conventions:
 * - Entities refer to each other by ID (EntityID), never by registry handle or list index, so references
 *   survive removal, reordering and saving.
 * - Rotations are Euler angles in degrees, in ImGuizmo's convention (RecomposeMatrixFromComponents), so the values in
 *   the panels and the gizmo round-trip exactly.
 * - Lights shine along their transform's local -Y axis: with no rotation a spot light points straight down and the sun
 *   is overhead. A light's position is its transform's translation (for the sun, where its icon is drawn).
 */

// An entity's ID: unique, random, stable for the entity's life and across saving and loading. 0 is "no entity".
using EntityID = uint64_t;
constexpr EntityID NoEntity = 0;

struct IDComponent
{
	EntityID ID = NoEntity;
};

struct NameComponent
{
	std::string Name;
};

// Words the game sorts entities by ("Pickup", "Enemy"): scripts ask HasTag and find entities by tag. Any number, each once
struct TagComponent
{
	std::vector<std::string> Tags;

	bool Has(const std::string& tag) const;
	void Add(const std::string& tag);
	void Remove(const std::string& tag);
	// "Pickup, Coin" (the Inspector's field) and back: trimmed, without empty or repeated ones
	std::string ToText() const;
	void FromText(const std::string& text);
};

// The entity's place in the tree. Children are kept in order (the order the hierarchy panel shows them in).
struct HierarchyComponent
{
	EntityID Parent = NoEntity;
	std::vector<EntityID> Children;
};

// Relative to the parent (to the world for an entity without a parent)
struct TransformComponent
{
	glm::vec3 Translation = glm::vec3(0.0f);
	glm::vec3 Rotation = glm::vec3(0.0f); // degrees (ImGuizmo's Euler convention)
	glm::vec3 Scale = glm::vec3(1.0f);

	glm::mat4 GetMatrix() const;
	void SetMatrix(const glm::mat4& matrix); // decomposed into translation, rotation and scale

	// The direction a light with this transform shines (its local -Y axis, normalized), and the rotation that turns it
	// toward a direction (no roll around it)
	glm::vec3 GetLightDirection() const;
	void SetLightDirection(const glm::vec3& direction);
};

// A model loaded from a file. Its parts (the meshes of the file) are child entities with a MeshPartComponent.
struct ModelComponent
{
	std::string FilePath;
	Ref<::Model> Model; // each model entity has its own, so its parts can be edited; the file's geometry is shared (Model::LoadShared)
	// Not drawn in the main view (the game's camera, the editor's viewport): the first-person player's own body. Everything
	// else still sees it: its shadow, the water's reflection, the render textures' cameras, the rays and the probes
	bool HiddenInMainView = false;
	// A first-person view model (Shooter E2: the arms and the gun): while the game camera shows the main view, drawn with the
	// camera's View Model Field Of View and its depth pressed close to the eye, so it never cuts into a wall the player stands
	// against. Lit as the rest (lights, shadows, probes), but nothing else sees it: no shadow of its own, not in the rays,
	// the water's reflection, the render textures or the probes. Outside the game's view (Edit) it is drawn as any model.
	// Hidden In Main View too, it isn't drawn at all (nor a shadow)
	bool ViewModel = false;
	// Drawn at all (Shooter Phase 2.4: a weapon put away). Off, nothing sees it: not the main view, no shadow, not the
	// rays, the probes, the water's reflection or the render textures. Its entity, its transform and its animation stay
	bool Visible = true;
	// Off: light goes through it, in the shadow maps and for the rays (a lamp's housing round its own light)
	bool CastShadows = true;
};

// A part of a model: one of its meshes. Its TransformComponent is the part's place in the model (relative to the model
// entity, its parent).
struct MeshPartComponent
{
	uint32_t MeshIndex = 0;                            // in the model's meshes (shifts when other parts are removed)
	uint32_t SourceMeshIndex = 0;                      // in the model file's meshes (stable: saved scenes match parts by it)
	Ref<::Material> Material;      // from the Material Library (by ID in saved scenes, see Phase 4)
	glm::mat4 OriginalTransform = glm::mat4(1.0f);     // as loaded from the file (Reset Mesh)
	// Runtime: the transform last written into the model's mesh (the part's transform is written again only when it
	// differs, so an imported transform Euler angles can't reproduce exactly, e.g. a mirrored part, stays until edited)
	TransformComponent AppliedTransform;
};

// The sun: a directional light. It shines along its transform's -Y axis; the translation only places its icon.
struct SunComponent
{
	bool Enabled = true;
	glm::vec3 Color = glm::vec3(1.0f);
	float Intensity = 1.0f;
	bool FollowEnvironmentRotation = true; // turns with the environment map (a sun aligned to the HDR stays on its sun)
	bool CastShadows = true;
	bool IconPlaced = false;               // false: the icon is drawn in the sky, along the light; true: at the translation
};

struct PointLightComponent
{
	bool Enabled = true;
	glm::vec3 Color = glm::vec3(1.0f);
	float Intensity = 3.0f;
	float Range = 10.0f; // the light reaches exactly zero here
	bool CastShadows = false;
	// A box the light stays in, relative to the light's position along the world's axes: a lamp without shadows lights
	// its room, not the next one through the wall (the level builder gives each lamp its room's box)
	bool Bounded = false;
	glm::vec3 BoundsMin = glm::vec3(-2.0f);
	glm::vec3 BoundsMax = glm::vec3(2.0f);
};

// Shines along its transform's -Y axis
struct SpotLightComponent
{
	bool Enabled = true;
	glm::vec3 Color = glm::vec3(1.0f);
	float Intensity = 10.0f;
	float Range = 10.0f;
	float InnerAngle = 20.0f; // half-angles of the cone (degrees): full intensity inside, fading to zero at OuterAngle
	float OuterAngle = 30.0f;
	float Softness = 0.0f;    // above 0: one even curve from a bright middle to OuterAngle (a flashlight's: SpotLight::Softness)
	float NearDistance = 0.0f; // above 0: surfaces closer than this (meters) aren't overexposed (SpotLight::NearDistance)
	bool CastShadows = false;
};

// The water plane (at most one per scene). Its placement is the entity's transform: translation = center and height,
// rotation around Y only (the other two are kept at 0), scale = size in meters (Y kept at 1). The settings' own Center,
// Height, Size and Rotation are filled from the transform before rendering.
struct WaterComponent
{
	WaterSettings Settings;
};

// The probe volume (at most one per scene): a box with a grid of probes that hold the scene's indirect light (see
// Probes). Its placement is the entity's transform: translation = the box's center, scale = its size in
// meters; it isn't turned (the rotation is kept at 0). The settings' own Center and Size are filled from the transform
// before rendering.
struct ProbeVolumeComponent
{
	ProbeVolumeSettings Settings;
};

// A terrain made from a seed (World/Terrain.h, docs/engine/Game_Engine_Runtime_Guide.html): hills, valleys and a flat area
// to start in, a square of Settings.Size meters around the entity's position. Its heights and meshes aren't saved: they are
// made from the settings when the scene opens, and again when the shape's settings change (TerrainRenderer::Update).
// It is drawn in chunks, by the library materials of its three layers (sand low down, rock on steep slopes and high up,
// grass elsewhere; none: a plain color), and physics gets a static height field of it (Friction), without a Collider.
// Placement: the entity's translation only (not turned, not scaled: kept so by the editor).
struct TerrainComponent
{
	TerrainSettings Settings;

	enum Layer : uint32_t { Sand = 0, Grass, Rock, LayerCount };
	static const char* GetLayerName(uint32_t layer);
	// A layer's material: in the scene file by ID (and its file, for a material not loaded yet)
	struct LayerMaterial
	{
		uint64_t ID = 0;
		std::string File;
		Ref<::Material> Material; // runtime: found by ID or loaded from File (TerrainRenderer::Update)
	};
	std::array<LayerMaterial, LayerCount> Layers;

	// What the ground follows (Settings' Guide values): model entities (a road) whose surfaces it keeps just below and its
	// hills near at their heights. Their triangles as drawn (TerrainRenderer::GatherGuides); moving one makes the terrain again
	std::vector<EntityID> Guides;

	// Runtime: made from the settings, shared by the copies of the scene (Play)
	std::shared_ptr<const TerrainHeights> Heights;
	Ref<::Model> Model; // the chunks
	uint64_t ModelShapeHash = 0;      // of the heights they were made from
	std::shared_ptr<const TerrainLods> Lods; // the chunks' levels of detail (in the model's index buffer)
};

// Trees, bushes and rocks scattered over the terrain of the same entity (World/Foliage.h; the racing game's Phase 8): the
// settings only are saved (Foliage: in the .mscene, each species' model by file and ID). The places are made from them and
// the terrain's heights when the scene opens, and again when a setting or the terrain's shape changes (FoliageRenderer).
// The copies are drawn only: no colliders
struct FoliageComponent
{
	FoliageSettings Settings;
	bool Enabled = true;

	// Runtime: made from the settings, shared by the copies of the scene (Play)
	std::shared_ptr<const FoliageInstances> Instances;
};

// The scene's navmesh (docs/games/Shooter_Plan.html, E1): what it is baked for (one agent size) is saved in the scene; the
// baked mesh is <Scene>.mnav next to the scene file (Navigation/NavMeshFile.h), read when the scene opens
// (SceneLoader) or made by the editor's Bake from the scene's static colliders and terrains. A scene has one
// (the first: FindFirst). Its entity's transform isn't used.
struct NavMeshComponent
{
	NavMeshSettings Settings;

	// Runtime: not in the scene file. The baked mesh as its file has it (SourceHash: what it was baked from) and ready for
	// queries; none: not baked yet. Shared by the copies of the scene (Play). Only the Nav Areas' and Nav Links' states
	// change in it (a door locked, a link off: NavMesh::SetAreaWalkable), put there from the running scene's components
	// (SceneNavigation::SyncStates): the edited scene's again when the game stops
	std::shared_ptr<const NavMeshData> Data;
	std::shared_ptr<NavMesh> Mesh;
};

// A box of the navmesh with rules of its own (docs/games/Shooter_Plan.html, E1.5): the polygons baked inside it. Its box is
// HalfExtents around the entity, turned and scaled with it (its height too: the floor in it must be inside). A Door's
// polygons can be closed while the game runs (Open: a locked door; no new bake), a Costly area is walked through only when
// going around costs more (Cost: mud, water, a lit yard), a Blocked one isn't on the navmesh at all (a pit the colliders
// don't show, a minefield: kept away from by the agent's radius). Moving the box, or changing its type, needs a new bake;
// Open and Cost don't.
struct NavAreaComponent
{
	enum class AreaType { Door, Costly, Blocked };
	AreaType Type = AreaType::Door;
	glm::vec3 HalfExtents = glm::vec3(1.0f, 1.25f, 0.5f);
	float Cost = 1.0f;                         // times the length walked in it (1: as the ground; Door and Costly)
	bool Open = true;                          // a Door: walkable (false: closed, the paths go around or stop before it)

	static const char* GetTypeName(AreaType type);
};

// A way between two places on the navmesh that the ground doesn't give (E1.5): a ladder, a jump down or across, a step over
// a gap. It starts at the entity's position and ends at End (from the entity, turned and scaled with it); both ends on the
// navmesh (within Radius across and a step up and down). Agents take it as part of their paths, and the engine moves them
// along it (a Ladder straight up or down, a Jump in an arc, a Walk in a line). One way (start to end) or both. Moving it
// needs a new bake; Enabled doesn't (a raised ladder, a lift away).
struct NavLinkComponent
{
	enum class LinkType { Ladder, Jump, Walk };
	LinkType Type = LinkType::Ladder;
	glm::vec3 End = glm::vec3(0.0f, 3.0f, 1.0f);
	bool Bidirectional = true;
	float Radius = 0.5f;                       // meters: how far from the navmesh an end may be
	bool Enabled = true;

	static const char* GetTypeName(LinkType type);
};

// A route of points on the level (docs/games/Shooter_Plan.html, Phase 5.1): a guard's patrol, a walker's round. The points
// are in the entity's space (moving the entity moves the route), each with the seconds to stand there; Loop: from the last
// back to the first, else back and forth. The editor places them in the viewport (clicked on the level, handles dragged);
// scripts read them (C#: Route).
struct RoutePoint
{
	glm::vec3 Position = glm::vec3(0.0f);
	float Wait = 0.0f;                         // seconds to stand there
};

struct RouteComponent
{
	std::vector<RoutePoint> Points;
	bool Loop = true;
};

// Particles that start at the entity (World/Particles.h; docs/engine/Game_Engine_Runtime_Guide.html, 12.1): the settings are
// saved, the particles live on the GPU (Particles). While a game runs every emitter emits; in the editor's Edit
// only the selected ones do (and those under a selected entity), as a preview. A script's requests wait here for the
// renderer's next frame.
struct ParticleEmitterComponent
{
	ParticleEmitterSettings Settings;

	// Runtime: not saved. Particles a script asked for at once (C#: Emit), from the emitter or from places of their own,
	// and its Clear (the alive ones go)
	uint32_t Burst = 0;
	std::vector<ParticleBurst> PlacedBursts;
	bool ClearRequested = false;
};

// A decal (World/Effects.h; Shooter E6): its texture projected along the entity's -Y onto the opaque surfaces inside its box,
// a unit cube scaled by the entity's transform (a bullet hole 0.1 x 0.05 x 0.1, a poster 1 x 0.2 x 1.5)
struct DecalComponent
{
	DecalSettings Settings;
};

// Marks the entity leaves behind as it moves: skid marks (World/Trails.h; docs/engine/Game_Engine_Runtime_Guide.html, 12.2).
// The settings are saved; the points live here while the scene runs (the renderer adds them: Trails) and go
// with a copy of the scene. While a game runs every trail leaves points; in the editor's Edit only the selected ones do
// (and those under a selected entity), as a preview.
struct TrailComponent
{
	TrailSettings Settings;

	// Runtime: not saved. A script's Clear (for the renderer's next frame), and the points
	bool ClearRequested = false;
	TrailPoints Points;
};

// A game camera (docs/engine/Game_Engine_Runtime_Guide.html, 6.3): the game is seen through the primary one (the first
// with Primary). Its placement is the entity's world transform: translation = where it is, rotation = where it looks: x
// down (positive) and up (pitch), y around the vertical axis (0 looks along -Z, positive turns to the left); it isn't
// rolled. The editor has a view of its own (the scene file's EditorCamera), which Edit and Simulate show; Play shows this.
struct CameraComponent
{
	bool Primary = true;

	// The angle the view spans from its bottom edge to its top edge, in degrees. Small: a telephoto lens (flat, distant
	// things stay large); large: a wide-angle lens (strong perspective, stretched towards the edges).
	float FieldOfView = 45.0f;

	// Meters: nothing nearer or farther is drawn. A far plane far away from a near plane very near makes distant surfaces
	// flicker into each other (the depth buffer's precision)
	float NearClip = 0.01f;
	float FarClip = 1000.0f;

	// The view models' (ModelComponent::ViewModel) field of view, in degrees, while this camera shows the game: the arms and
	// the gun keep their shape whatever the scene's field of view (a wide one would stretch them)
	float ViewModelFieldOfView = 55.0f;

	// Detail by the field of view (Shooter E10): the field of view the scene's levels of detail are meant for (degrees; 0:
	// whatever FieldOfView is, no zoom). Narrower than it (a scope's zoom), every distance that picks a level of detail
	// (the terrain's chunks, the foliage's impostors) is measured as the zoom sees it: times DetailZoom, so a tree 300 m
	// away seen ten times larger keeps the detail of one 30 m away. The culling and the shadows' distance don't change
	float NormalFieldOfView = 0.0f;

	// The distances' scale for the levels of detail: tan(FieldOfView / 2) over tan(NormalFieldOfView / 2) (1: no zoom)
	float DetailZoom() const
	{
		if (NormalFieldOfView <= 0.0f)
		{
			return 1.0f;
		}
		const float normal = std::tan(glm::radians(glm::clamp(NormalFieldOfView, MinFieldOfView, MaxFieldOfView)) * 0.5f);
		const float now = std::tan(glm::radians(glm::clamp(FieldOfView, MinFieldOfView, MaxFieldOfView)) * 0.5f);
		return now / normal;
	}

	// A render texture (7.5, a .mrtex file: absolute here, relative to the project in the scene file) the camera draws into
	// instead of the screen: a mirror, a monitor, a minimap. Empty: the screen. A camera with a target never shows the
	// game (Primary doesn't apply to it)
	std::string Target;
	// It draws every this many frames (1: every frame): a monitor needs fewer pictures than the game
	uint32_t DrawEvery = 1;
	// A camera with a target draws only while enabled (7.5.4): off, its texture keeps the last picture and the camera costs
	// nothing (a monitor nobody looks at, a closed menu's portrait). Enabled again, it draws at once. The screen's cameras
	// don't use it (Primary chooses the game's view)
	bool Enabled = true;
	// A camera with a target: its picture has the lights' shadows (the sun's, the spot and point lights'). Off: lit as if
	// nothing cast a shadow (a map seen from above: the sun's cascades are fitted to the main camera, so its shadows would
	// show only round the player, and a plan reads better without them)
	bool Shadows = true;
	// A camera with a target: its near and far planes cut the terrain as they cut the rest. Off: the terrain is drawn whole
	// (depth clamped, not clipped), so a map's camera whose near plane cuts the buildings above the player's floor still
	// shows the hills that rise above that plane (without it, the sky shows through holes where they were cut)
	bool CutTerrain = true;
	// A camera with a target: its picture has the scene's distance haze (the Environment's Haze). Off: none (a map seen
	// from high above is all far enough to be hazed, and looking straight down the haze takes the sky's horizon all round
	// the middle of the picture: a bright fan toward the sun; Shooter Phase 7.2.3)
	bool Haze = true;
	// A camera with a Color target: how its picture's edges are smoothed (8.1). Off by default: its picture is small and cheap
	AntialiasingMode Antialiasing = AntialiasingMode::Off;

	static constexpr float MinFieldOfView = 2.0f; // (a sniper scope's 12x of 70 degrees: 6.7)
	static constexpr float MaxFieldOfView = 120.0f;
	static constexpr float MinNearClip = 0.001f;
};

// The environment: the HDR map the scene is lit by and its skybox (one per scene)
struct EnvironmentComponent
{
	std::string FilePath;            // the .hdr map
	float Rotation = 0.0f;           // degrees around Y
	float Exposure = 1.0f;
	bool AutoExposure = true;
	float HuePreservation = 0.5f;    // tonemapping: 0 ACES per channel, 1 hue-preserving
	bool ExtractSun = true;          // a real sun in the map is taken out of the lighting and given to the sun entity
	// The map's brightness: its skybox and the light it gives (Shooter Phase 10.1: a night photo's sky, exposed bright,
	// dimmed under the lamps). Its pixels are scaled when it is loaded, after its sun is taken out (the sun entity has its
	// own Intensity); Auto Exposure is measured before, so a dimmer sky is a darker one
	float Intensity = 1.0f;
	// The extracted sun on the skybox only (Shooter's night: a moon less shiny): how much of the photo's glow around it is
	// shown, 0 to 1 (1: the photo as it is), and below 1 a clean disc in place of the photo's clipped one (Skybox.glsl).
	// The light is the same: the sun entity's, and the environment lighting is built from the map as it was
	float SunGlow = 1.0f;
	float SunDiscSize = 0.3f;       // below Sun Glow 1: the disc's radius, degrees (the real moon's 0.26)
	float SunDiscBrightness = 1.0f; // and its brightness: 1 the level Extract Sun dimmed the sun to
	float SkyboxLod = 0.0f;

	// Eye adaptation (Renderer/EyeAdaptation): the exposure follows the picture's brightness while the game runs. A change on
	// top of Exposure and Auto Exposure, in stops (1 stop: twice as bright)
	struct EyeAdaptationSettings
	{
		bool Enabled = false;
		float Strength = 0.7f;        // 0 nothing, 1 every view as bright as the next (a cellar as bright as a meadow)
		float Comfort = 0.75f;        // stops around middle gray: a picture this close to it stays as it is
		float MaxBrighter = 2.0f;     // stops, in dark places
		float MaxDarker = 2.0f;       // stops, in bright ones
		float ToDarkSeconds = 2.0f;   // 90% of the way when it gets darker: an eye takes its time
		float ToBrightSeconds = 0.6f; // and when it gets brighter
	};
	EyeAdaptationSettings EyeAdaptation;

	// Volumetric light (Renderer/VolumetricLight): the light that dust and damp in the air send to the camera, so lamps' beams
	// show, and the shafts of what stands in them. It only adds light; hiding what is far is the Haze's
	struct VolumetricLightSettings
	{
		bool Enabled = false;
		float Density = 0.02f;       // per meter, up to BaseHeight: the part of the light the air scatters on one meter
		float HeightFalloff = 0.05f; // per meter above BaseHeight: the density halves every ln 2 / falloff meters (14 m here)
		float BaseHeight = 0.0f;     // meters (world)
		float Anisotropy = 0.4f;     // 0: every way alike; to 0.95: mostly straight on (beams bright when one looks at the lamp)
		float SunIntensity = 1.0f;   // the sun's light in the air, times this
		float LampIntensity = 1.0f;  // the point and spot lights'
		float MaxDistance = 60.0f;   // meters from the camera: the air farther away isn't lit
	};
	VolumetricLightSettings VolumetricLight;

	// Distance haze (Resources/Shaders/Include/Haze.glslh): far surfaces fade into the sky's own color in their direction
	// (the environment map near the horizon), so the haze matches any sky and hides where the ground ends. Thicker low
	// down: the density falls off with the height above BaseHeight.
	struct HazeSettings
	{
		bool Enabled = false;
		float Density = 0.0015f;      // per meter, at BaseHeight (about 1 - e^-1.5: 78% haze after 1 km at that height)
		float StartDistance = 150.0f; // meters from the camera: no haze nearer
		float HeightFalloff = 0.015f; // per meter up: the density halves every ln 2 / falloff meters (46 m here); 0: even
		float BaseHeight = 0.0f;      // meters (world): where the density is Density
	} Haze;
};

// A test of the game's input (docs/engine/Game_Engine_Runtime_Guide.html, 2.3), until scripts do this (Phase 4): while the
// game runs, the entity moves with the Move action (as seen from the camera: forward is away from it), jumps with Jump and
// lands back at its height when the game started, and turns with Look. Without a CharacterControllerComponent it goes
// through walls; with one it asks the character for that velocity (the jump and the gravity its own), and physics stops it.
struct InputTestComponent
{
	float Speed = 4.0f;        // meters per second
	float JumpSpeed = 6.0f;    // meters per second, up, when it jumps
	float Gravity = 20.0f;     // meters per second squared
	float TurnSpeed = 1.0f;    // Look turns it: degrees per unit of Look (the mouse: 0.1 degrees per pixel by default)
	bool CaptureMouse = false; // the game captures the mouse (Escape gives it back in the editor)

	// Runtime: not saved
	bool Started = false;
	float GroundHeight = 0.0f;
	float VerticalSpeed = 0.0f;
};

// The shape the entity collides with (docs/engine/Game_Engine_Runtime_Guide.html, 3.4). With a RigidBodyComponent the
// entity is simulated as its Type says; without one it is static (a floor, a wall). In the entity's own space: the
// entity's world scale is applied when the game starts (a Sphere takes the largest scale; a Capsule the larger of X and Z for its radius, Y for its height: they stay round).
struct ColliderComponent
{
	enum class Shape { Box, Sphere, Capsule, ConvexMesh, TriangleMesh };
	Shape Type = Shape::Box;
	glm::vec3 Offset = glm::vec3(0.0f);        // the shape's center (Box, Sphere, Capsule)
	glm::vec3 HalfExtents = glm::vec3(0.5f);   // Box
	float Radius = 0.5f;                       // Sphere, Capsule
	float HalfHeight = 0.5f;                   // Capsule: of its middle part (it stands along Y: 2 * (HalfHeight + Radius) tall)
	float Friction = 0.5f;
	float Restitution = 0.0f;                  // bounciness: 0 stays, 1 bounces back as high
	bool IsTrigger = false;                    // a sensor: things pass through it, and it reports what enters and leaves it
	// The navmesh (E1.5): its top isn't walkable (a table, a car's roof, a crate characters shouldn't stand on). It still
	// blocks the navmesh around and under it
	bool NotWalkable = false;

	// ConvexMesh: the model's meshes wrapped tightly (no holes or hollows), for moving bodies. TriangleMesh: the
	// meshes' triangles as they are, for static bodies only (a moving one gets the convex hull)
	static const char* GetShapeName(Shape shape);
};

// The entity moves with physics: Dynamic (falls, is pushed, bounces), Kinematic (moved by the game, pushes the dynamic
// ones and isn't pushed back) or Static. Needs a ColliderComponent on the same entity.
struct RigidBodyComponent
{
	enum class BodyType { Static, Dynamic, Kinematic };
	BodyType Type = BodyType::Dynamic;
	float Mass = 1.0f;                         // kilograms
	float LinearDamping = 0.05f;               // how fast moving and turning slow down by themselves (air)
	float AngularDamping = 0.05f;
	float GravityFactor = 1.0f;                // 0: floats
	bool LockRotationX = false, LockRotationY = false, LockRotationZ = false;
	bool ContinuousCollision = false;          // fast and small: never passes through a thin wall between two steps

	static const char* GetTypeName(BodyType type);
};

// The entity is a character (docs/engine/Game_Engine_Runtime_Guide.html, 3.5): a standing capsule the game moves by
// asking for a velocity. It stops at walls and slides along them, walks up slopes up to MaxSlopeDegrees and slides down
// steeper ones, climbs steps up to StepHeight, stands on what is below it (also when that moves) and pushes dynamic bodies.
// It doesn't turn: the entity's rotation stays the game's. Sizes in meters, in the world (the entity's scale doesn't
// change them). A Collider or Rigid Body on the same entity isn't used: the capsule is its shape.
struct CharacterControllerComponent
{
	float Height = 1.8f;                       // the capsule, top to bottom
	float Radius = 0.3f;
	glm::vec3 Offset = glm::vec3(0.0f);        // the capsule's center, from the entity's position
	float MaxSlopeDegrees = 45.0f;
	float StepHeight = 0.35f;
	float Mass = 70.0f;                        // kilograms: its weight presses on what it stands on
	float PushStrength = 100.0f;               // newtons: the most it pushes a dynamic body with
};

// The character walks by itself to where the game sends it (docs/games/Shooter_Plan.html, E1.4; Navigation/SceneNavigation.h):
// along the scene's baked navmesh, around the other characters (Detour's crowd). Beside a CharacterControllerComponent (its
// size is the agent's): each fixed step the crowd gives the velocity to walk with, which goes to the character, and after
// the step the agent takes the character's real position back (physics decides where it is). The game says where to go
// (C#: NavAgent.SetDestination); the entity's rotation stays the game's (a script turns it to Velocity).
struct NavAgentComponent
{
	float Speed = 3.5f;                        // meters per second at most
	float Acceleration = 8.0f;                 // meters per second squared: how fast it gets to its speed, and turns
	float StoppingDistance = 0.2f;             // meters: it has arrived this near its destination
	// How hard it looks for a way around the other characters (theirs: where they are and how they move). None: only its
	// path (physics still stops it at them)
	enum class AvoidanceQuality { None, Low, Medium, High };
	AvoidanceQuality Avoidance = AvoidanceQuality::Medium;
	// The engine carries it along the Nav Links on its way. Off: its ways never go over a link (it walks as near as it gets
	// without one), for a character whose script takes them itself: the lift to call and ride (Outpost's guards)
	bool TakesLinks = true;

	static const char* GetAvoidanceName(AvoidanceQuality quality);
};

// The entity is a wheeled vehicle (docs/engine/Game_Engine_Runtime_Guide.html, the vehicle scene, part B): its dynamic body
// (Collider + Rigid Body, Dynamic: the mass is the Rigid Body's) rides on wheels with springs, an engine drives some of
// them through an automatic gearbox, and some steer. Jolt's VehicleConstraint with a WheeledVehicleController does the
// physics. Its forward is the entity's -Z (as a camera looks), up its +Y; it should not be scaled (its wheels' models,
// children of it, would be stretched as they turn): an Empty, with the body's model a scaled child.
//
// The wheels are cylinders cast down from the body along the suspension, each with a radius and a width; a wheel's Entity (a model:
// a cylinder, a tire) is only what is drawn, placed by the engine where the wheel is while the game runs, turned as it
// rolls and steers (from its place in the editor: the rotation it has there is the wheel's at rest).
struct VehicleComponent
{
	struct Wheel
	{
		EntityID Entity = NoEntity; // what is drawn as the wheel (none: nothing)
		glm::vec3 Position = glm::vec3(0.0f);   // the wheel's center with the spring fully out, in the vehicle's space (meters)
		float Radius = 0.35f;
		float Width = 0.25f;
		bool Steers = false;
		bool Driven = true;                     // the engine turns it (wheels at the same height across: one axle)
		bool Handbrake = false;
	};
	std::vector<Wheel> Wheels;

	// Who drives it: Player, from the input's actions (Accelerate, Brake, Steer, Handbrake; without them Move and Jump);
	// Script, from a script's Vehicle.SetInput (an AI driver, a cutscene)
	enum class ControlMode { Player, Script };
	ControlMode Controls = ControlMode::Player;

	// The engine and the gearbox
	float EngineTorque = 500.0f;            // newton meters, at its best
	float MaxRpm = 6000.0f;
	// Steering and brakes
	float MaxSteerAngle = 30.0f;            // degrees
	float BrakeTorque = 1500.0f;            // newton meters, per wheel
	float HandbrakeTorque = 4000.0f;
	// The springs: how far a wheel goes up from fully out, how fast it bounces (Hz: higher is stiffer) and how soon it stops
	float SuspensionTravel = 0.3f;
	float SuspensionFrequency = 1.5f;
	float SuspensionDamping = 0.5f;
	bool AntiRollBars = true;               // an axle's two wheels pull each other down: it leans less in turns
	// It is kept from tipping over further than this (degrees from upright; 180: free)
	float MaxTilt = 60.0f;
	// The center of its mass, moved from the body shape's: lower is steadier (a real car's engine sits low)
	glm::vec3 CenterOfMassOffset = glm::vec3(0.0f, -0.3f, 0.0f);
	// Racing (the racing game, Phase 3): the tires' sideways grip, front (the wheels ahead of the vehicle's middle) and rear,
	// times their usual grip (a script can change them while it drives: Vehicle.SetGrip, a drift); its top speed in meters
	// per second (the engine at MaxRpm in the top gear: the final drive is chosen for it; 0: Jolt's usual final drive); the
	// automatic gearbox's shifts
	float FrontGrip = 1.0f;
	float RearGrip = 1.0f;
	float TopSpeed = 0.0f;
	float ShiftTime = 0.5f;                 // seconds a gear change takes
	float ShiftUpRpm = 4000.0f;             // the engine's speed at which it shifts up
	float ShiftDownRpm = 2000.0f;           // the engine's speed at which it shifts down (Jolt's default)
	// The manual gearbox's engine braking (the racing game): off the throttle in gear, the engine holds the car back with
	// this share of Engine Torque at Max RPM (less at lower rpm, more in a lower gear). 0: none beyond Jolt's own
	float EngineBraking = 0.0f;
	// Revolutions per minute the engine may turn above MaxRpm (a GT40's 7000 to 8000): the throttle is cut at MaxRpm (a rev
	// limiter), so only a manual downshift (or rolling downhill) takes it into this band, where it brakes harder. 0: MaxRpm
	// is the engine's hard limit
	float OverRevRpm = 0.0f;
	// The forward gears' ratios, first to top (the engine turns this many times per turn of the gearbox's output); empty:
	// Jolt's five (2.66, 1.78, 1.30, 1.00, 0.74). A longer first gear (a lower ratio) pulls less and reaches a higher speed
	std::vector<float> GearRatios;

	static const char* GetControlName(ControlMode mode);
};

// A C# script on the entity (docs/engine/Game_Engine_Runtime_Guide.html, 4.5): a class of the project's game assembly that
// derives from Morava.Entity. While the game runs, an instance of it gets the entity's OnCreate, OnUpdate, OnFixedUpdate and
// collision calls (ScriptRuntime keeps the instances, not this component). Fields: the public fields set in the
// Inspector, given to the instance after it is made and before its OnCreate; the others keep the values the class gives them,
// so a changed default in the code reaches every entity that didn't set its own.
struct ScriptComponent
{
	struct Field
	{
		std::string Name;
		ScriptFieldValue Value;
	};
	std::string ClassName;     // with its namespace: "Sample.PlayerController"
	std::vector<Field> Fields; // in the order they were set

	const ScriptFieldValue* FindField(const std::string& name) const;
	void SetField(const std::string& name, const ScriptFieldValue& value);
	void ResetField(const std::string& name); // back to the class's own value
};

// A sound the entity plays while the game runs (docs/engine/Game_Engine_Runtime_Guide.html, 5.1), from where it is: louder
// near the listener and from its side (Spatial), or the same everywhere (music, a menu's sounds). SceneAudio plays it (this
// component holds the settings, not the playing sound). Clip: WAV, FLAC, MP3 or Ogg Vorbis, absolute here and relative to
// the project in the scene file. Stream: read while it plays, not loaded first (music: long, played once at a time)
struct AudioSourceComponent
{
	std::string Clip;
	AudioBus Bus = AudioBus::Effects;
	float Volume = 1.0f;                       // 0 to 1 (above 1 amplifies)
	float Pitch = 1.0f;                        // 2: an octave higher and twice as fast
	bool Loop = false;
	bool PlayOnStart = false;                  // when the game starts; else when a script plays it
	bool Stream = false;
	bool Spatial = true;
	float MinDistance = 1.0f;                  // meters: full volume up to here, then softer (inverse distance)
	float MaxDistance = 30.0f;                 // meters: no softer beyond
};

// Where the game is heard from: its position and the way it faces (-Z: forward, Y: up). Usually on the camera. Without one
// (or none Active), the primary game camera is the listener
//
// The rooms' sound (5.4), both 0 unless set: Occlusion, how much walls between the listener and a spatial sound muffle it
// (0 to 1), and Reverb, the echo of the room the listener is in (0 to 2, 1: as measured). SceneAudio measures both with
// rays against the colliders that don't move or are moved by code (walls, floors, doors)
struct AudioListenerComponent
{
	bool Active = true;
	float Occlusion = 0.0f;
	float Reverb = 0.0f;
};

// The entity's skinned model is posed by an animator controller while the game runs (docs/engine/Game_Engine_Runtime_Guide.html,
// 6.4): its states, transitions and parameters (Animation/AnimatorController.h), played by SceneAnimation; scripts set the
// parameters (Animator.SetFloat...). Outside the game the model shows its own animation (the Inspector's Animation section)
struct AnimatorComponent
{
	std::string Controller; // the .manim file: absolute here, relative to the project in the scene file
};

// The entity follows a bone (a node) of its parent's model (docs/engine/Game_Engine_Runtime_Guide.html, 6.4; the shooter's
// E3): a gun in a hand, a helmet on a head. Its own transform is then an offset in the bone's space. The bone moves with
// the parent's animator (in the game, and in the editor's preview of the entry states), or stands where the model's bind
// pose has it without one. Without a parent, or a model with that node, the entity is placed as any child
struct BoneAttachmentComponent
{
	std::string Bone; // the node's name in the parent's model (hand_r)
	// Where the bone is now in the parent's space (SceneAnimation keeps it each frame; not saved). Identity: not found
	glm::mat4 BoneTransform = glm::mat4(1.0f);
};

// The root of a placed prefab (docs/engine/Game_Engine_Runtime_Guide.html, 6.1): the prefab file it came from, and what
// it was when it last matched it, to tell what changed since (Prefab). The root's translation and rotation
// are the instance's own (where it is placed); the rest of the instance is the prefab's
struct PrefabComponent
{
	std::string File;            // absolute here; in the scene file an asset reference (AssetReference)
	uint64_t PrefabHash = 0;     // the prefab file's content when the instance last matched it
	uint64_t InstanceHash = 0;   // the instance's own content then (Prefab::GetInstanceHash)
	uint32_t HashVersion = 2;    // 1: InstanceHash was made before assets had IDs (a scene opened in the editor gets 2)
};

// ---- Game UI (docs/engine/Game_Engine_Runtime_Guide.html, 7.1): screen-space elements laid out by UI/UILayout and drawn
// over the finished image. Units are reference pixels (the canvas's ReferenceResolution), x to the right and y down, with
// (0, 0) at the top-left corner (as on the screen and for the mouse). A UI element is drawn only under a canvas.

// The root of a screen's UI: it covers the whole view. Its elements are laid out for ReferenceResolution and scaled to
// the real view: by its width (MatchWidthOrHeight 0), its height (1) or between them (0.5: a geometric mean, so a wider
// or a taller window changes the size equally). Canvases are drawn by SortOrder (higher: on top), equal ones by the
// scene's order
struct UICanvasComponent
{
	glm::vec2 ReferenceResolution = glm::vec2(1920.0f, 1080.0f);
	float MatchWidthOrHeight = 0.5f;
	int SortOrder = 0;
};

// Where an element is in its parent's rectangle (the canvas: the whole view). The anchors are points of the parent's
// rectangle, from (0, 0) top-left to (1, 1) bottom-right. Both at one point (AnchorMin == AnchorMax): the element keeps
// its Size and stays at Position from that point (a score in the top-left corner stays there in any window). Apart: the
// element stretches with the parent between them, and Size is added to that span (0: exactly the span; -20: 10 short of
// each edge). The pivot is the element's own point that Position places (0.5, 0.5: its center); it is also the point
// it grows from. Children are drawn over their parent, later siblings over earlier ones.
struct UIRectComponent
{
	glm::vec2 AnchorMin = glm::vec2(0.5f);
	glm::vec2 AnchorMax = glm::vec2(0.5f);
	glm::vec2 Pivot = glm::vec2(0.5f);
	glm::vec2 Position = glm::vec2(0.0f);
	glm::vec2 Size = glm::vec2(100.0f, 30.0f);
	float Rotation = 0.0f; // degrees, clockwise on the screen, around the pivot; its children turn with it (a dial's needle)
	bool Visible = true;   // false hides the element and its children (a closed menu)
};

enum class UITextAlign { Left, Center, Right };
enum class UITextVerticalAlign { Top, Middle, Bottom };

// Text in the element's rectangle, in a font made into a signed distance field atlas (UI/UIFont): sharp at any size.
// Lines are broken at "\n", and with Wrap also between words where a line would leave the rectangle. Font: a .ttf or
// .otf file, absolute here and relative to the project in the scene file; empty: the engine's font (Open Sans)
struct UITextComponent
{
	std::string Text = "Text";
	std::string Font;
	float Size = 32.0f;                        // the font's em size, in reference pixels
	glm::vec4 Color = glm::vec4(1.0f);         // as it appears on the screen (not exposed or tonemapped)
	UITextAlign Align = UITextAlign::Center;
	UITextVerticalAlign VerticalAlign = UITextVerticalAlign::Middle;
	bool Wrap = false;
	float LineSpacing = 1.0f;                  // times the font's own line height
	// An outline round the letters (Shooter Phase 7.2.3, the user: a HUD's text barely seen on a bright sky): this many
	// reference pixels wide, of OutlineColor (0: none). A shadow under them: the letters again, ShadowOffset reference
	// pixels away (y down), ShadowSoftness pixels soft, as wide as the outline, of ShadowColor (alpha 0: none). Both from
	// the font's distance field: at most about an eighth of the text's size (wider is drawn that wide)
	float OutlineWidth = 0.0f;
	glm::vec4 OutlineColor = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
	glm::vec2 ShadowOffset = glm::vec2(2.0f, 2.0f);
	float ShadowSoftness = 2.0f;
	glm::vec4 ShadowColor = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f);

	static const char* GetAlignName(UITextAlign align);
	static const char* GetVerticalAlignName(UITextVerticalAlign align);
};

// A picture filling the element's rectangle, tinted by Color; without a texture a plain rectangle of that color (a
// panel, a health bar). Texture: absolute here and relative to the project in the scene file. Its colors are used as
// they are in the file: what the file shows is what the screen shows
struct UIImageComponent
{
	std::string Texture;
	glm::vec4 Color = glm::vec4(1.0f);
};

// A button (docs/engine/Game_Engine_Runtime_Guide.html, 7.3): its rectangle takes the mouse's clicks, and the keyboard and
// gamepad move between buttons (the actions UI_Navigate and UI_Submit). UI/SceneUI runs it while the game does. The
// element's own image is multiplied by the color of its state: Normal, Highlighted (under the mouse, or selected by the
// keyboard or the gamepad), Pressed, Disabled (not Interactable); the change fades over FadeDuration seconds of real time
// (a pause menu at time scale 0 still fades). A click calls OnClickMethod, a method without parameters, of the script of
// OnClickTarget; no target: of the first script that has the method, from the button up to its canvas. C# scripts can
// also listen to it: button.Clicked += ...
struct UIButtonComponent
{
	bool Interactable = true;
	glm::vec4 Normal = glm::vec4(0.85f, 0.85f, 0.85f, 1.0f);
	glm::vec4 Highlighted = glm::vec4(1.0f);
	glm::vec4 Pressed = glm::vec4(0.65f, 0.65f, 0.65f, 1.0f);
	glm::vec4 Disabled = glm::vec4(0.55f, 0.55f, 0.55f, 0.5f);
	float FadeDuration = 0.1f;
	EntityID OnClickTarget = NoEntity;
	std::string OnClickMethod;

	// Runtime: not saved. The color the image is multiplied by now (SceneUI fades it; not set: the state's own)
	glm::vec4 Tint = glm::vec4(1.0f);
	bool TintSet = false;

	glm::vec4 GetTint() const { return TintSet ? Tint : (Interactable ? Normal : Disabled); }
};

// A slider (docs/engine/Game_Engine_Runtime_Guide.html, Milestone 2): a value between Min and Max, chosen along the
// element's width. Its own image is the track; the slider draws the fill (FillColor, from the left to the value) and the
// handle (HandleSize reference pixels, HandleColor times the color of its state, as a button's image) over it, the handle
// kept inside the rectangle. The mouse: a press on it moves the value there and drags it while held. Selected (as buttons
// are, by the mouse, the keyboard or the gamepad), UI_Navigate's left and right change the value by Step (held: it
// repeats), up and down move the selection. A change by the player calls OnValueChangedMethod, a method with one float
// parameter, of the script of OnValueChangedTarget (none: the first script that has it, from the slider up to its
// canvas), and C#'s slider.ValueChanged listeners; a value set by a script or the Inspector calls neither.
struct UISliderComponent
{
	float Value = 0.5f;
	float Min = 0.0f;
	float Max = 1.0f;
	bool WholeNumbers = false; // the value is rounded to whole numbers
	float Step = 0.0f;         // UI_Navigate's change per push; 0: a tenth of the range (at least 1 with WholeNumbers)
	bool Interactable = true;
	glm::vec4 FillColor = glm::vec4(0.16f, 0.42f, 0.78f, 1.0f);
	glm::vec4 HandleColor = glm::vec4(1.0f);
	glm::vec2 HandleSize = glm::vec2(28.0f, 44.0f); // reference pixels; centered on the track's height
	glm::vec4 Normal = glm::vec4(0.85f, 0.85f, 0.85f, 1.0f);
	glm::vec4 Highlighted = glm::vec4(1.0f);
	glm::vec4 Pressed = glm::vec4(0.65f, 0.65f, 0.65f, 1.0f);
	glm::vec4 Disabled = glm::vec4(0.55f, 0.55f, 0.55f, 0.5f);
	float FadeDuration = 0.1f;
	EntityID OnValueChangedTarget = NoEntity;
	std::string OnValueChangedMethod;

	// Runtime: not saved. The color the handle is multiplied by now (SceneUI fades it; not set: the state's own)
	glm::vec4 Tint = glm::vec4(1.0f);
	bool TintSet = false;

	glm::vec4 GetTint() const { return TintSet ? Tint : (Interactable ? Normal : Disabled); }
	// The value as the slider keeps it: within Min and Max (either way round), rounded with WholeNumbers
	float Constrain(float value) const;
	// 0 at Min, 1 at Max
	float GetNormalized() const;
	float GetStep() const;
};

// A drop-down list (11.4): one of its Options, chosen from a list that opens over the rest of the UI. Closed, the element
// shows its image (times the color of its state, as a button's), the chosen option in the style of its own UI Text (its
// text is replaced; no UI Text: the engine's font, white) and an arrow at its right end. A click or UI_Submit opens the
// list below the element (above it when it doesn't fit there), one row of the element's height per option, the chosen one
// marked; UI_Navigate's up and down move along it, UI_Submit or a click chooses, a click outside it closes it unchanged
// (a script can close it too: the sample's Escape). While it is open the rest of the UI waits. A choice by the player calls
// OnValueChangedMethod, a method with one int parameter, of the script of OnValueChangedTarget (none: the first script
// that has it, from the drop-down up to its canvas), and C#'s dropdown.ValueChanged listeners; a value set by a script or
// the Inspector calls neither.
struct UIDropdownComponent
{
	std::vector<std::string> Options;
	int Value = 0;           // the chosen option's index (Constrain: within the options)
	bool Interactable = true;
	glm::vec4 ListColor = glm::vec4(0.07f, 0.08f, 0.11f, 0.97f);   // the open list's background
	glm::vec4 ItemHighlight = glm::vec4(0.16f, 0.42f, 0.78f, 1.0f); // its row under the mouse or the keyboard
	glm::vec4 Normal = glm::vec4(0.85f, 0.85f, 0.85f, 1.0f);
	glm::vec4 Highlighted = glm::vec4(1.0f);
	glm::vec4 Pressed = glm::vec4(0.65f, 0.65f, 0.65f, 1.0f);
	glm::vec4 Disabled = glm::vec4(0.55f, 0.55f, 0.55f, 0.5f);
	float FadeDuration = 0.1f;
	EntityID OnValueChangedTarget = NoEntity;
	std::string OnValueChangedMethod;

	// Runtime: not saved. The color the image is multiplied by now (as a button's); the list open (UI/SceneUI opens and
	// closes it) and its row the keyboard or the mouse is on
	glm::vec4 Tint = glm::vec4(1.0f);
	bool TintSet = false;
	bool Expanded = false;
	int HighlightedOption = 0;

	glm::vec4 GetTint() const { return TintSet ? Tint : (Interactable ? Normal : Disabled); }
	// The index within the options (0 when there are none)
	int Constrain(int value) const { return Options.empty() ? 0 : glm::clamp(value, 0, (int)Options.size() - 1); }
	// The chosen option's text ("" when there are none)
	const std::string& GetChosen() const;
};

// What a control on a phone's screen is
enum class TouchControlKind { Stick, LookArea, Button };

// A control on a phone's screen (docs/android/Android_Export_Plan.html, 5.1): the element's rectangle is where a finger gets it, and
// the input file's bindings say what it does ({ Touch: <Control> }; Input/InputMap), so scripts ask for the same actions as with keys
// and gamepads. A stick comes up where the finger lands in its rectangle, until then it shows at the rectangle's center; a
// look area shows nothing (the finger's motion turns a camera); a button is a disc, with the element's own UI Text or image on it.
// Each finger has one control until it is lifted, several at once. The rest of the UI over them comes first (a menu's panel).
// Shown only on a phone (or played as on one), not while the game stands still (time scale 0: a pause menu) or a gamepad is used.
struct UITouchControlComponent
{
	TouchControlKind Kind = TouchControlKind::Stick;
	std::string Control = "LeftStick"; // the name the bindings have for it
	std::string DragControl;           // a button's: the finger on it is also a look area of this name while it moves (Fire, and aiming with the
	                                   // same thumb). "": none
	float Radius = 130.0f;             // a stick's: this far from where the finger landed it is fully pushed (reference pixels)
	glm::vec4 Color = glm::vec4(1.0f, 1.0f, 1.0f, 0.22f);
	glm::vec4 Pressed = glm::vec4(1.0f, 1.0f, 1.0f, 0.5f); // the knob's or button's with a finger on it

	// Runtime: not saved (UI/SceneUI)
	bool Shown = true;
	bool Held = false;
	glm::vec2 Base = glm::vec2(0.0f); // a stick held: where the finger landed (view pixels), and how it is pushed (y down, up to 1 long)
	glm::vec2 Push = glm::vec2(0.0f);

	static const char* GetKindName(TouchControlKind kind);
};

// A list of component types, for code that does the same for each (Scene::CopyFrom):
// ComponentList<A, B>::ForEach([](auto type) { using T = typename decltype(type)::Type; ... });
template<typename T>
struct ComponentType
{
	using Type = T;
};

template<typename... T>
struct ComponentList
{
	template<typename F>
	static void ForEach(F&& f)
	{
		(f(ComponentType<T>{}), ...);
	}
};

// The components that are scene data: every component above but IDComponent (the scene gives each entity its own). A new
// component is added here too (Phase 3 on: rigid bodies, scripts, sounds...), or a copied scene (Play) goes without it.
using SceneComponents = ComponentList<NameComponent, TagComponent, HierarchyComponent, TransformComponent, ModelComponent, MeshPartComponent,
	SunComponent, PointLightComponent, SpotLightComponent, WaterComponent, ProbeVolumeComponent, TerrainComponent, FoliageComponent, NavMeshComponent, NavAreaComponent, NavLinkComponent, RouteComponent, ParticleEmitterComponent, DecalComponent, TrailComponent, CameraComponent, EnvironmentComponent, InputTestComponent,
	ColliderComponent, RigidBodyComponent, CharacterControllerComponent, NavAgentComponent, VehicleComponent, ScriptComponent, AudioSourceComponent, AudioListenerComponent, AnimatorComponent,
	BoneAttachmentComponent, PrefabComponent, UICanvasComponent, UIRectComponent, UITextComponent, UIImageComponent, UIButtonComponent, UISliderComponent, UIDropdownComponent, UITouchControlComponent>;
