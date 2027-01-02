#pragma once

#include <glm/glm.hpp>

#include <cstdint>


// The two function tables between C++ and C# (docs/engine/Game_Engine_Runtime_Guide.html, 4.3): plain C functions,
// blittable arguments only, strings as UTF-16 with a length. Same order and layout as NativeApi, ManagedApi and the structs
// in ScriptCore/Interop.cs; a change here is a change there. glm::vec3 is System.Numerics.Vector3 (three floats); a matrix
// is glm's column-major mat4, which is System.Numerics.Matrix4x4 in memory (its row vectors are glm's columns).

struct ScriptQuat
{
	float X = 0.0f, Y = 0.0f, Z = 0.0f, W = 1.0f; // System.Numerics.Quaternion's order (glm's constructor takes w first)
};

// An input action as a script reads it. Pressed and Released are the fixed step's edges in OnFixedUpdate, the frame's in
// OnUpdate (InputSystem: ...SinceFixed or ...ThisFrame)
struct ScriptInputAction
{
	glm::vec2 Value = glm::vec2(0.0f);
	int32_t Held = 0, Pressed = 0, Released = 0;
	int32_t Exists = 0; // the input map has it
	int32_t Analog = 0; // where the value is from (the binding that gave it): 1 a gamepad, 2 a control on the screen, 0 anything else
};

struct ScriptTouch
{
	int32_t Id = 0;
	int32_t Phase = 0; // InputTouchPhase
	glm::vec2 Position = glm::vec2(0.0f);
	glm::vec2 Delta = glm::vec2(0.0f);
	int32_t OnUI = 0; // it began on the game's UI
};

struct ScriptCharacterState
{
	int32_t Ground = 0; // ScenePhysics::CharacterGround
	glm::vec3 Velocity = glm::vec3(0.0f);
	glm::vec3 GroundNormal = glm::vec3(0.0f, 1.0f, 0.0f);
	glm::vec3 GroundVelocity = glm::vec3(0.0f); // Milestone 2: what it stands on moves (a platform)
	glm::vec3 GroundAngularVelocity = glm::vec3(0.0f); // radians per second: what it stands on turns
	float Height = 0.0f, StandingHeight = 0.0f;         // E7: the capsule's now, and the component's
};

// A walking agent (NavAgent; SceneNavigation::AgentState) after the last step, and its settings
struct ScriptNavAgentState
{
	int32_t OnNavMesh = 0, HasDestination = 0, PathPending = 0, PathPartial = 0, Arrived = 0, Stuck = 0;
	glm::vec3 Destination = glm::vec3(0.0f);
	glm::vec3 Velocity = glm::vec3(0.0f);
	glm::vec3 DesiredVelocity = glm::vec3(0.0f);
	float RemainingDistance = 0.0f;
	float Speed = 0.0f, Acceleration = 0.0f, StoppingDistance = 0.0f;
	int32_t OnLink = 0, LinkType = -1;    // E1.5: carried along a Nav Link (NavLinkComponent::LinkType; -1 none)
	uint64_t LinkEntity = 0;
	int32_t Controlled = 0;               // Shooter 5.1: the script moves its character (NavAgent_SetControlled)
	int32_t TakesLinks = 1;               // NavAgentComponent::TakesLinks (NavAgent_SetTakesLinks)
};

// A vehicle's driver input (Vehicle.SetInput) and what it does now (ScenePhysics::VehicleInput, VehicleState)
struct ScriptVehicleInput
{
	float Forward = 0.0f, Steer = 0.0f, Brake = 0.0f, Handbrake = 0.0f;
};

struct ScriptVehicleState
{
	float Speed = 0.0f, Rpm = 0.0f;
	int32_t Gear = 0;
	uint32_t Wheels = 0, WheelsOnGround = 0; // WheelsOnGround: a bit per wheel
	ScriptVehicleInput Applied;              // as given to the wheels in the last step (reversing: brakes first)
	float LateralSlip = 0.0f;                // degrees, the most of a wheel on the ground
	float LongitudinalSlip = 0.0f;           // the most of a wheel on the ground (0 rolling, 1 locked)
	float MaxRpm = 0.0f, ShiftUpRpm = 0.0f;  // the component's (a rev counter's scale)
	int32_t Manual = 0;                      // the gearbox is manual (Vehicle_SetManual)
	int32_t Gears = 0;                       // forward gears
	float RevLimit = 0.0f;                   // the most the engine turns: Max RPM + Over-Rev RPM
};

// One wheel of a vehicle after the last step (Vehicle.GetWheel; ScenePhysics::VehicleWheelState)
struct ScriptWheelState
{
	uint64_t Ground = 0;                     // the entity it touches (0: none)
	int32_t OnGround = 0;
	float LateralSlip = 0.0f, LongitudinalSlip = 0.0f;
	float SideSlide = 0.0f, SpinSlide = 0.0f, SlideSpeed = 0.0f; // m/s
	float Radius = 0.0f;
	glm::vec3 Point = glm::vec3(0.0f), Normal = glm::vec3(0.0f, 1.0f, 0.0f);           // world
	glm::vec3 LocalPoint = glm::vec3(0.0f), LocalNormal = glm::vec3(0.0f, 1.0f, 0.0f); // the vehicle's space
};
static_assert(sizeof(ScriptWheelState) == 88, "layout mismatch with NativeWheelState in ScriptCore/NativeApi.cs");

struct ScriptRaycastHit
{
	uint64_t Entity = 0;
	glm::vec3 Point = glm::vec3(0.0f);
	glm::vec3 Normal = glm::vec3(0.0f);
	float Distance = 0.0f;
};

struct ScriptTime
{
	float DeltaTime = 0.0f;      // this update's: the fixed step in OnFixedUpdate, the frame's time in OnUpdate
	float FixedDeltaTime = 0.0f;
	double Time = 0.0;           // game time since the game started, in seconds (the fixed steps')
	uint64_t FrameCount = 0;
	uint64_t FixedStepCount = 0;
	float UnscaledDeltaTime = 0.0f; // the frame's real time (a fixed step's: the step)
	float TimeScale = 1.0f;         // game time per real time
	double UnscaledTime = 0.0;      // real time since the game started, in seconds
};

// An AudioSourceComponent's settings as a script reads and writes them (AudioSource's properties). Bus: AudioBus
struct ScriptAudioSettings
{
	float Volume = 1.0f, Pitch = 1.0f;
	float MinDistance = 1.0f, MaxDistance = 30.0f;
	int32_t Bus = 1;
	int32_t Loop = 0, Spatial = 1;
	int32_t Reserved = 0;
};

// A ParticleEmitterComponent's settings as a script reads and writes them (ParticleEmitter's properties; World/Particles.h)
struct ScriptParticleSettings
{
	int32_t Emitting = 1;
	float Rate = 20.0f, RatePerMeter = 0.0f;
	float SpeedMin = 0.5f, SpeedMax = 1.5f;
	float SizeStart = 0.3f, SizeEnd = 1.2f;
	float ColorStart[4] = { 0.8f, 0.8f, 0.8f, 0.6f };
	float ColorEnd[4] = { 0.8f, 0.8f, 0.8f, 0.0f };
};

// A burst of particles from a place a script gives (ParticleEmitter.Emit with a ParticleBurst; Shooter Phase 2.3): from
// Position, within the emitter's cone around Direction (world). Speed, Lifetime: in place of the emitter's ranges (0: its own)
struct ScriptParticleBurst
{
	float Position[3] = { 0.0f, 0.0f, 0.0f };
	float Direction[3] = { 0.0f, 1.0f, 0.0f };
	float Speed = 0.0f, Lifetime = 0.0f;
};

// A PointLightComponent's or SpotLightComponent's settings as a script reads and writes them (Shooter E8)
struct ScriptLightSettings
{
	int32_t Enabled = 1;
	float Color[3] = { 1.0f, 1.0f, 1.0f };
	float Intensity = 3.0f, Range = 10.0f;
	float InnerAngle = 20.0f, OuterAngle = 30.0f; // a spot light's
	int32_t CastShadows = 0;
	float Softness = 0.0f, NearDistance = 0.0f; // a spot light's
};

// A TrailComponent's settings as a script reads and writes them (Trail's properties; World/Trails.h)
struct ScriptTrailSettings
{
	int32_t Emitting = 1;
	float Width = 0.25f, MinDistance = 0.2f, Lifetime = 0.0f;
	float Color[4] = { 0.05f, 0.05f, 0.05f, 0.7f };
};

// A CameraComponent's settings as a script reads and writes them (Camera's properties)
struct ScriptCameraSettings
{
	int32_t Primary = 1;
	float FieldOfView = 45.0f;
	float NearClip = 0.01f, FarClip = 1000.0f;
	// A render texture camera's (7.5.4)
	int32_t Enabled = 1;
	uint32_t DrawEvery = 1;
	// The view models' field of view (Shooter Phase 2.4: aiming down the sights narrows it too)
	float ViewModelFieldOfView = 55.0f;
	// The field of view the levels of detail are meant for (Shooter E10: 0, none)
	float NormalFieldOfView = 0.0f;
};

// A UIRectComponent as a script reads and writes it (UIRect's properties)
struct ScriptUIRect
{
	glm::vec2 AnchorMin = glm::vec2(0.5f);
	glm::vec2 AnchorMax = glm::vec2(0.5f);
	glm::vec2 Pivot = glm::vec2(0.5f);
	glm::vec2 Position = glm::vec2(0.0f);
	glm::vec2 Size = glm::vec2(100.0f, 30.0f);
	int32_t Visible = 1;
	float Rotation = 0.0f; // degrees, clockwise on the screen
};

// A UITextComponent's look (UIText's properties; the text and the font come apart, UIText_GetText...)
struct ScriptUITextStyle
{
	glm::vec4 Color = glm::vec4(1.0f);
	float Size = 32.0f;
	float LineSpacing = 1.0f;
	int32_t Align = 1;         // UITextAlign
	int32_t VerticalAlign = 1; // UITextVerticalAlign
	int32_t Wrap = 0;
	int32_t Reserved = 0;
};

// A UISliderComponent as a script reads and writes it (UISlider's properties)
struct ScriptUISlider
{
	float Value = 0.5f;
	float Min = 0.0f, Max = 1.0f;
	float Step = 0.0f;
	int32_t WholeNumbers = 0;
	int32_t Interactable = 1;
};

// A UIDropdownComponent as a script reads and writes it (UIDropdown's properties; its options come apart). Set: Open 1
// opens its list, 0 closes it (SceneUI); Count is only read
struct ScriptUIDropdown
{
	int32_t Value = 0;
	int32_t Count = 0;
	int32_t Interactable = 1;
	int32_t Open = 0;
};

// What an animator does now (Animator's properties; its state's name comes apart, Animator_GetState)
struct ScriptAnimatorInfo
{
	float StateTime = 0.0f;      // seconds played in the current state (times its speed)
	float NormalizedTime = 0.0f; // 1 at its clip's end
	float FadeProgress = 0.0f;   // 0 to 1 while InTransition
	int32_t InTransition = 0;
};

// A script field's value between C++ and C# (ScriptField.h has the engine's own ScriptFieldValue). Type: ScriptFieldType.
// Text is UTF-16: a String's characters, a Prefab's file (relative to the project). GetField: C++ gives Text room for TextCapacity characters, C# writes what fits
// and sets TextLength to the string's full length.
struct ScriptValue
{
	int32_t Type = 0;
	int32_t TextLength = 0;
	int64_t Integer = 0;                // Bool (0 or 1), Int, Enum
	double Number = 0.0;                // Float, Double
	glm::vec4 Vector = glm::vec4(0.0f); // Vector2, Vector3, Vector4
	uint64_t Entity = 0;                // Entity: 0 for none
	char16_t* Text = nullptr;           // String
	int32_t TextCapacity = 0;
	int32_t Reserved = 0;
};

// One report of what the game's assembly has (DescribeScripts): a class (Name is nullptr), then each of its fields
struct ScriptFieldReport
{
	const char16_t* Class = nullptr;     // the full name, with the namespace
	const char16_t* Name = nullptr;      // the field's
	const char16_t* TypeName = nullptr;  // the C# type's: "Single", "PlayerController", "Axis"
	const char16_t* EnumNames = nullptr; // Enum: its names, a line feed between them
	const int64_t* EnumValues = nullptr; // and their values
	int32_t ClassLength = 0, NameLength = 0, TypeNameLength = 0, EnumNamesLength = 0;
	int32_t EnumCount = 0;
	int32_t Reserved = 0;
	ScriptValue Default;                 // the field's value in a new instance (a String's Text: its characters)
};

// The components a script can ask an entity for (Entity.HasComponent<T>, GetComponent<T>)
enum class ScriptComponentKind : int32_t { Rigidbody = 0, CharacterController = 1, Collider = 2, AudioSource = 3, AudioListener = 4, Camera = 5,
	Animator = 6, UIRect = 7, UIText = 8, UIImage = 9, UIButton = 10, UISlider = 11, UIDropdown = 12, Vehicle = 13, ParticleEmitter = 14, Trail = 15,
	NavAgent = 16, NavArea = 17, NavLink = 18, Model = 19, PointLight = 20, SpotLight = 21, Decal = 22, Route = 23 };

// What C# may call in C++: grows with each phase. The functions about an entity return 0 when it doesn't exist (any more):
// C# turns that into an exception that names it. Only Log works outside a running game; the rest come with the game's
// scene (ScriptBindings)
struct ScriptNativeApi
{
	void (*Log)(int level, const char16_t* text, int length); // 0 info, 1 warning, 2 error

	// Entity
	int32_t (*Entity_Exists)(uint64_t entity);
	int32_t (*Entity_GetName)(uint64_t entity, char16_t* buffer, int capacity); // the length, -1: doesn't fit, -2: no entity
	int32_t (*Entity_SetName)(uint64_t entity, const char16_t* name, int length);
	int32_t (*Entity_GetTranslation)(uint64_t entity, glm::vec3* out);
	int32_t (*Entity_SetTranslation)(uint64_t entity, const glm::vec3* value);
	int32_t (*Entity_GetRotation)(uint64_t entity, ScriptQuat* out);
	int32_t (*Entity_SetRotation)(uint64_t entity, const ScriptQuat* value);
	int32_t (*Entity_GetEulerAngles)(uint64_t entity, glm::vec3* out); // degrees, as the Inspector shows them
	int32_t (*Entity_SetEulerAngles)(uint64_t entity, const glm::vec3* value);
	int32_t (*Entity_GetScale)(uint64_t entity, glm::vec3* out);
	int32_t (*Entity_SetScale)(uint64_t entity, const glm::vec3* value);
	int32_t (*Entity_GetWorldTransform)(uint64_t entity, glm::mat4* out);
	int32_t (*Entity_HasTag)(uint64_t entity, const char16_t* tag, int length); // 1 yes, 0 no, -1 no entity
	int32_t (*Entity_AddTag)(uint64_t entity, const char16_t* tag, int length);
	int32_t (*Entity_RemoveTag)(uint64_t entity, const char16_t* tag, int length);
	int32_t (*Entity_HasComponent)(uint64_t entity, int32_t component); // 1 yes, 0 no, -1 no entity
	int32_t (*Entity_Destroy)(uint64_t entity); // at the end of the update it was called in

	// Scene
	uint64_t (*Scene_FindEntityByName)(const char16_t* name, int length); // 0: none
	int32_t (*Scene_FindEntitiesWithTag)(const char16_t* tag, int length, uint64_t* out, int capacity); // how many there are

	// Input
	void (*Input_GetAction)(const char16_t* name, int length, ScriptInputAction* out);

	// Rigidbody: 0 when the entity has no dynamic body. mode: ScenePhysics::ForceMode
	int32_t (*Rigidbody_AddForce)(uint64_t entity, const glm::vec3* force, int32_t mode);
	int32_t (*Rigidbody_AddTorque)(uint64_t entity, const glm::vec3* torque, int32_t mode);
	int32_t (*Rigidbody_GetLinearVelocity)(uint64_t entity, glm::vec3* out);
	int32_t (*Rigidbody_SetLinearVelocity)(uint64_t entity, const glm::vec3* value);
	int32_t (*Rigidbody_GetAngularVelocity)(uint64_t entity, glm::vec3* out);
	int32_t (*Rigidbody_SetAngularVelocity)(uint64_t entity, const glm::vec3* value);

	// CharacterController: 0 when the entity isn't a running character
	int32_t (*Character_SetVelocity)(uint64_t entity, const glm::vec3* velocity);
	int32_t (*Character_GetState)(uint64_t entity, ScriptCharacterState* out);

	// Physics queries. layers: ObjectLayers bits (Solid, All...); ignore: an entity the query goes through (0: none).
	// The overlaps return how many entities there are (more than capacity: call again with more room)
	int32_t (*Physics_Raycast)(const glm::vec3* origin, const glm::vec3* direction, float maxDistance, uint32_t layers, uint64_t ignore,
		ScriptRaycastHit* hit);
	int32_t (*Physics_SphereCast)(const glm::vec3* origin, float radius, const glm::vec3* direction, float maxDistance, uint32_t layers,
		uint64_t ignore, ScriptRaycastHit* hit);
	int32_t (*Physics_OverlapSphere)(const glm::vec3* center, float radius, uint32_t layers, uint64_t* out, int capacity);
	int32_t (*Physics_OverlapBox)(const glm::vec3* center, const glm::vec3* halfExtents, const ScriptQuat* rotation, uint32_t layers,
		uint64_t* out, int capacity);

	// Time
	void (*Time_Get)(ScriptTime* out);

	// AudioSource (5.2): 0 when the entity has no AudioSourceComponent. Play, Pause and Stop: also 0 when the game has no
	// sound (its clip couldn't be loaded). Clips are paths relative to the project ("Assets/Audio/Pickup.wav")
	int32_t (*AudioSource_Play)(uint64_t entity);
	int32_t (*AudioSource_Pause)(uint64_t entity);
	int32_t (*AudioSource_Stop)(uint64_t entity);
	int32_t (*AudioSource_IsPlaying)(uint64_t entity); // 1 yes, 0 no, -1 no source
	int32_t (*AudioSource_GetSettings)(uint64_t entity, ScriptAudioSettings* out);
	int32_t (*AudioSource_SetSettings)(uint64_t entity, const ScriptAudioSettings* value);
	int32_t (*AudioSource_GetClip)(uint64_t entity, char16_t* buffer, int capacity); // as Entity_GetName
	int32_t (*AudioSource_SetClip)(uint64_t entity, const char16_t* clip, int length);
	// AudioListener: 0 when the entity has none
	int32_t (*AudioListener_GetActive)(uint64_t entity, int32_t* out);
	int32_t (*AudioListener_SetActive)(uint64_t entity, int32_t active);
	int32_t (*AudioListener_GetRoomSound)(uint64_t entity, float* out); // Occlusion, Reverb
	int32_t (*AudioListener_SetRoomSound)(uint64_t entity, const float* value);

	// Audio: a sound played once, at a place (position: as loud as volume within minDistance meters) or everywhere
	// (nullptr); 0 when its clip can't be loaded. The
	// volumes: Master, then each bus's (AudioBus order), for this game (the project's again at the next Play)
	int32_t (*Audio_PlayOneShot)(const char16_t* clip, int length, const glm::vec3* position, int32_t bus, float volume, float pitch,
		float minDistance);
	// Reads a clip ahead, beside the game (AudioEngine::Preload), so its first play doesn't hold up a frame
	void (*Audio_Preload)(const char16_t* clip, int length);
	void (*Audio_GetVolumes)(float* out);
	void (*Audio_SetVolumes)(const float* volumes);
	// The rooms' sound (5.4): what is between the listener and a place (0 nothing, to 1), and the listener's room (how
	// closed it is, the mean way to its walls, the echo's seconds)
	float (*Audio_GetMuffling)(const glm::vec3* position);
	void (*Audio_GetRoom)(float* out);

	// Camera (6.3): 0 when the entity has no CameraComponent. Primary set: the other cameras stop being primary
	int32_t (*Camera_GetSettings)(uint64_t entity, ScriptCameraSettings* out);
	int32_t (*Camera_SetSettings)(uint64_t entity, const ScriptCameraSettings* value);

	// Scene (6.2). Instantiate: the prefab file (relative to the project) placed at once under parent (0: at the top), at
	// position and rotation in the parent's space; its root, 0 when it can't be placed (logged). Load: the scene file
	// (relative to the project, ".mscene" may be left out) at the end of the frame, nullptr: the current one again; 0 when
	// there is no such file. The current scene's name and file (relative to the project): as Entity_GetName
	uint64_t (*Scene_Instantiate)(const char16_t* prefab, int length, const glm::vec3* position, const ScriptQuat* rotation, uint64_t parent);
	int32_t (*Scene_Load)(const char16_t* scene, int length);
	int32_t (*Scene_GetName)(char16_t* buffer, int capacity);
	int32_t (*Scene_GetPath)(char16_t* buffer, int capacity);

	// Animator (6.4): 0 when the entity has no animator in the running game; -1 when its controller has no parameter of that
	// name and type (type: AnimatorParameterType), or no state of that name. A trigger: value 1 sets it, 0 resets it.
	// Play: to the state at once, crossfading for fade seconds. GetState: the current state's name, as Entity_GetName
	int32_t (*Animator_SetParameter)(uint64_t entity, const char16_t* name, int length, int32_t type, float value);
	int32_t (*Animator_GetParameter)(uint64_t entity, const char16_t* name, int length, int32_t type, float* out);
	// layer: the layer's name ("": the base)
	int32_t (*Animator_Play)(uint64_t entity, const char16_t* state, int length, const char16_t* layer, int layerLength, float fade);
	int32_t (*Animator_GetInfo)(uint64_t entity, ScriptAnimatorInfo* out);
	// The state's name in the base or a layer: its length, -1 when the buffer is too small, -2 without an animator, -3 no such layer
	int32_t (*Animator_GetState)(uint64_t entity, const char16_t* layer, int layerLength, char16_t* buffer, int capacity);
	// A node of the entity's model in the world (Animator.GetBoneTransform): 1, 0 without such a model or node
	int32_t (*Animator_GetBoneTransform)(uint64_t entity, const char16_t* bone, int length, glm::mat4* out);

	// Game UI (7.1): 0 when the entity has no such component. The text and the files (relative to the project) as
	// Entity_GetName; an empty font or texture: the engine's font, a plain rectangle
	int32_t (*UIRect_Get)(uint64_t entity, ScriptUIRect* out);
	int32_t (*UIRect_Set)(uint64_t entity, const ScriptUIRect* value);
	int32_t (*UIText_GetText)(uint64_t entity, char16_t* buffer, int capacity);
	int32_t (*UIText_SetText)(uint64_t entity, const char16_t* text, int length);
	int32_t (*UIText_GetStyle)(uint64_t entity, ScriptUITextStyle* out);
	int32_t (*UIText_SetStyle)(uint64_t entity, const ScriptUITextStyle* value);
	int32_t (*UIText_GetFont)(uint64_t entity, char16_t* buffer, int capacity);
	int32_t (*UIText_SetFont)(uint64_t entity, const char16_t* font, int length);
	int32_t (*UIImage_GetColor)(uint64_t entity, glm::vec4* out);
	int32_t (*UIImage_SetColor)(uint64_t entity, const glm::vec4* value);
	int32_t (*UIImage_GetTexture)(uint64_t entity, char16_t* buffer, int capacity);
	int32_t (*UIImage_SetTexture)(uint64_t entity, const char16_t* texture, int length);

	// Input's cursor: locked = the game wants the mouse. The state: 1 locked, 2 the mouse captured now (input enabled, and
	// the user didn't take it back)
	void (*Input_SetCursorLocked)(int32_t locked);
	int32_t (*Input_GetCursorState)();

	// Game UI (7.3). UIButton: 0 when the entity has no button. The selection (UI/SceneUI): the selected button, 0 for none;
	// UI_Select(0) drops it, and returns 0 when the button can't be selected now (hidden, not Interactable). Pointer over:
	// 1 when the mouse is over an element that catches it
	int32_t (*UIButton_GetInteractable)(uint64_t entity, int32_t* out);
	int32_t (*UIButton_SetInteractable)(uint64_t entity, int32_t interactable);
	uint64_t (*UI_GetSelected)();
	int32_t (*UI_Select)(uint64_t entity);
	int32_t (*UI_IsPointerOver)();
	// Time.TimeScale: game time per real time from the next frame on (0: standing still; below 0 counts as 0)
	void (*Time_SetTimeScale)(float scale);
	// Camera.Target (7.5.4): the render texture file (relative to the project; empty: the screen), as Entity_GetName (-2: no
	// camera). Set: 0 when the entity has no CameraComponent; a file that can't be read is logged when the camera draws
	int32_t (*Camera_GetTarget)(uint64_t entity, char16_t* buffer, int capacity);
	int32_t (*Camera_SetTarget)(uint64_t entity, const char16_t* target, int length);
	// Application.Quit (Milestone 2): the game ends after this frame (the player closes, the editor stops Play)
	void (*Application_Quit)();
	// Settings (Milestone 2): text values by key, kept between the game's runs (GameSettings). Get: as Entity_GetName,
	// -2 when there is no such key. Remove: 1 removed, 0 there was none. Save: 1 written (or nothing to write), 0 failed
	// (logged). GetFile: the file, as Entity_GetName (empty: for this run only)
	int32_t (*Settings_Get)(const char16_t* key, int keyLength, char16_t* buffer, int capacity);
	void (*Settings_Set)(const char16_t* key, int keyLength, const char16_t* value, int valueLength);
	int32_t (*Settings_Remove)(const char16_t* key, int keyLength);
	int32_t (*Settings_Save)();
	int32_t (*Settings_GetFile)(char16_t* buffer, int capacity);
	// UISlider (Milestone 2): 0 when the entity has no slider. Set: the value kept within Min and Max (rounded with
	// WholeNumbers); a value set here calls no On Value Changed and no ValueChanged listener
	int32_t (*UISlider_Get)(uint64_t entity, ScriptUISlider* out);
	int32_t (*UISlider_Set)(uint64_t entity, const ScriptUISlider* value);
	// Application.Fullscreen (Milestone 2): the game's window fills its monitor now (1) or not (0); Set asks for it after
	// this frame (the player switches; the editor's Play is in a panel: logged, nothing changes)
	int32_t (*Application_GetFullscreen)();
	void (*Application_SetFullscreen)(int32_t fullscreen);
	// The player's settings (11.4): what a script sets here is the player's choice, kept in the settings file (PlayerSettings)
	// and put in place at the next start too; Application.Fullscreen and Audio_SetVolumes are too from now on.
	// Resolutions: the monitor's sizes for fullscreen, largest first, as width and height pairs into out (room for capacity of
	// them): how many there are. Resolution: fullscreen's now (out: width, height); Set asks for it after this frame (the
	// player: in fullscreen, at once; else at the next fullscreen). VSync: the window waits for the display (1) or not (0)
	int32_t (*Application_GetResolutions)(uint32_t* out, int capacity);
	void (*Application_GetResolution)(uint32_t* out);
	void (*Application_SetResolution)(uint32_t width, uint32_t height);
	int32_t (*Application_GetVSync)();
	void (*Application_SetVSync)(int32_t vsync);
	// The frame rate limits (FrameLimiter): frames a second at most (0: none), and on a laptop's battery (0: as plugged in).
	// Get: the player's choice, else the project's; Set: kept as the player's, in force after this frame (the player; the
	// editor's Play logs it). IsOnBattery: 1 when the computer runs on its battery now
	int32_t (*Application_GetFrameRateLimit)();
	void (*Application_SetFrameRateLimit)(int32_t framesPerSecond);
	int32_t (*Application_GetBatteryFrameRateLimit)();
	void (*Application_SetBatteryFrameRateLimit)(int32_t framesPerSecond);
	// A menu is on the screen: the player draws no more than about 60 frames a second (until the scene ends)
	int32_t (*Application_GetMenuShown)();
	void (*Application_SetMenuShown)(int32_t shown);
	int32_t (*Application_IsOnBattery)();
	// The computer's GPUs that can run the engine. GetGpu: the name of the one with this index, as Entity_GetName (-1: no more).
	// GetUsedGpu: the index of the one that draws. PreferredGpu: the player's choice, a name (empty: the best one), used from the
	// next start on
	int32_t (*Application_GetGpu)(int32_t index, char16_t* buffer, int capacity);
	int32_t (*Application_GetUsedGpu)();
	int32_t (*Application_GetPreferredGpu)(char16_t* buffer, int capacity);
	void (*Application_SetPreferredGpu)(const char16_t* name, int length);
	// DisplayTest: the present mode and the frame rate limit for this run only, in the editor's Play too; when the game ends
	// they are as before. Modes: RHI::PresentMode's numbers. GetModes: a bit for each one the window has. GetMode: the one in
	// use (-1: no window); GetDefaultMode: the one the engine takes by itself; SetMode: -1 for that one. SetLimit: 0 for none.
	// GetRefreshRate: the monitor's, in Hz (0: not known)
	int32_t (*DisplayTest_GetModes)();
	int32_t (*DisplayTest_GetMode)();
	int32_t (*DisplayTest_GetDefaultMode)();
	void (*DisplayTest_SetMode)(int32_t mode);
	int32_t (*DisplayTest_GetLimit)();
	void (*DisplayTest_SetLimit)(int32_t framesPerSecond);
	int32_t (*DisplayTest_GetRefreshRate)();
	// EyeAdaptation: the setting of the scene's environment (0 and nothing changed without one). GetStops: how much brighter
	// (above 0) or darker the picture is made now, in stops
	int32_t (*EyeAdaptation_GetEnabled)();
	void (*EyeAdaptation_SetEnabled)(int32_t enabled);
	float (*EyeAdaptation_GetStops)();
	// VolumetricLight: the setting of the scene's environment, as EyeAdaptation's
	int32_t (*VolumetricLight_GetEnabled)();
	void (*VolumetricLight_SetEnabled)(int32_t enabled);
	// Quality (11.4): the tier the game is drawn with (QualityTier: 0 Low to 3 Ultra). Set: from the next frame on; -1 is Auto
	// (the GPU's tier, no choice kept). IsAutomatic: 1 when the player chose none. IsRayTracingSupported: 1 when the GPU traces rays
	int32_t (*Quality_GetLevel)();
	void (*Quality_SetLevel)(int32_t level);
	int32_t (*Quality_IsAutomatic)();
	int32_t (*Quality_IsRayTracingSupported)();
	// The render scale: the share of the view's width and height the scene is drawn at (0.5 to 1). Set: from the next frame on; 0 is
	// automatic (the tier's, no choice kept). IsAutomatic: 1 when the player chose none
	float (*Quality_GetRenderScale)();
	void (*Quality_SetRenderScale)(float scale);
	int32_t (*Quality_IsRenderScaleAutomatic)();
	// Input's bindings (11.4): how many an action has (-1: no such action); one as a player reads it ("Space", "Gamepad A"),
	// as Entity_GetName (-2: no such binding or part), with its InputDevice in device (part: InputBindingPart). Rebind: the
	// next press replaces it (InputSystem::StartRebind): 1 started, 0 not. The rebind's InputRebindState; Cancel gives it
	// up; Reset: the project's bindings again, for every action (the player's are forgotten)
	int32_t (*Input_GetBindingCount)(const char16_t* action, int length);
	int32_t (*Input_GetBinding)(const char16_t* action, int length, int32_t binding, int32_t part, int32_t* device, char16_t* buffer, int capacity);
	int32_t (*Input_Rebind)(const char16_t* action, int length, int32_t binding, int32_t part);
	int32_t (*Input_GetRebindState)();
	void (*Input_CancelRebind)();
	void (*Input_ResetBindings)();
	// SaveData (11.4): as Settings, in the save data file. RemoveAll: every value
	int32_t (*SaveData_Get)(const char16_t* key, int keyLength, char16_t* buffer, int capacity);
	void (*SaveData_Set)(const char16_t* key, int keyLength, const char16_t* value, int valueLength);
	int32_t (*SaveData_Remove)(const char16_t* key, int keyLength);
	void (*SaveData_RemoveAll)();
	int32_t (*SaveData_Save)();
	int32_t (*SaveData_GetFile)(char16_t* buffer, int capacity);
	// UIDropdown (11.4): 0 when the entity has no drop-down. Set: the value kept within the options; a value set here calls
	// no On Value Changed and no ValueChanged listener. The options as one text, a line feed between them (Get: as
	// Entity_GetName, -2 without a drop-down)
	int32_t (*UIDropdown_Get)(uint64_t entity, ScriptUIDropdown* out);
	int32_t (*UIDropdown_Set)(uint64_t entity, const ScriptUIDropdown* value);
	int32_t (*UIDropdown_GetOptions)(uint64_t entity, char16_t* buffer, int capacity);
	int32_t (*UIDropdown_SetOptions)(uint64_t entity, const char16_t* options, int length);

	// Vehicle (the vehicle scene, part B): SetInput and GetState 0 when the entity isn't a running vehicle; Controls (the
	// component's: 0 Player, 1 Script) 0 when it has no VehicleComponent
	int32_t (*Vehicle_SetInput)(uint64_t entity, const ScriptVehicleInput* input);
	int32_t (*Vehicle_GetState)(uint64_t entity, ScriptVehicleState* out);
	int32_t (*Vehicle_GetControls)(uint64_t entity, int32_t* out);
	int32_t (*Vehicle_SetControls)(uint64_t entity, int32_t controls);

	// The racing game (Phase 3): a vehicle's tires' sideways grip times the component's (0: not a running vehicle); a
	// project's text file (UTF-8, from the project's folder or the game's pack): its length in UTF-16 units, -1 when the
	// buffer is too small, -2 when there is no such file
	int32_t (*Vehicle_SetGrip)(uint64_t entity, float front, float rear);
	int32_t (*Asset_ReadText)(const char16_t* path, int length, char16_t* buffer, int capacity);
	// A texture loaded before it is first drawn (color: as decals and particles read it; else as the UI does): 1, or 0
	// when it can't be loaded
	int32_t (*Asset_PreloadTexture)(const char16_t* path, int length, int32_t color);

	// The racing game's manual gears: a vehicle's gearbox manual (1) or automatic (0); a shift up (1) or down (-1) in a
	// manual one. 0: not a running vehicle; Shift: 1 shifted, -1 refused (ScenePhysics::ShiftVehicleGear)
	int32_t (*Vehicle_SetManual)(uint64_t entity, int32_t manual);
	int32_t (*Vehicle_Shift)(uint64_t entity, int32_t direction);
	int32_t (*Vehicle_SetGear)(uint64_t entity, int32_t gear); // straight into a gear (0: not a running vehicle)

	// The racing game's engine power setting: a vehicle's engine torque times the component's (0: not a running vehicle)
	int32_t (*Vehicle_SetEngineTorque)(uint64_t entity, float times);

	// ParticleEmitter (12.1): 0 when the entity has no ParticleEmitterComponent. Emit: particles at once (the renderer starts
	// them in its next frame); Clear: the particles alive go
	int32_t (*ParticleEmitter_GetSettings)(uint64_t entity, ScriptParticleSettings* out);
	int32_t (*ParticleEmitter_SetSettings)(uint64_t entity, const ScriptParticleSettings* value);
	int32_t (*ParticleEmitter_Emit)(uint64_t entity, int32_t count);
	int32_t (*ParticleEmitter_Clear)(uint64_t entity);

	// Trail (12.2): 0 when the entity has no TrailComponent. Clear: its marks go (in the renderer's next frame)
	int32_t (*Trail_GetSettings)(uint64_t entity, ScriptTrailSettings* out);
	int32_t (*Trail_SetSettings)(uint64_t entity, const ScriptTrailSettings* value);
	int32_t (*Trail_Clear)(uint64_t entity);

	// The racing game's tire effects (Racing Phase 11.3): one wheel of a running vehicle (0: not one, or no such wheel)
	int32_t (*Vehicle_GetWheel)(uint64_t entity, int32_t wheel, ScriptWheelState* out);

	// Navigation (docs/games/Shooter_Plan.html, E1.3): the scene's baked navmesh (its Nav Mesh's). IsReady: 1 the scene has
	// one. FindPath: the path's corners into out (room for capacity), the first at the start and the last at the end: how
	// many there are (0: no navmesh, a point not near it, or nothing joins them; more than capacity: call again with more
	// room); complete: 1 it reaches the end, 0 it stops at the reachable point nearest it. Raycast: 1 a straight walk stays
	// on the mesh, 0 not (hit: where it leaves it). NearestPoint, RandomPointAround: 1 found (out), 0 not
	int32_t (*Navigation_IsReady)();
	int32_t (*Navigation_FindPath)(const glm::vec3* from, const glm::vec3* to, glm::vec3* out, int capacity, int32_t* complete);
	int32_t (*Navigation_Raycast)(const glm::vec3* from, const glm::vec3* to, glm::vec3* hit);
	int32_t (*Navigation_NearestPoint)(const glm::vec3* position, float maxDistance, glm::vec3* out);
	int32_t (*Navigation_RandomPointAround)(const glm::vec3* center, float radius, glm::vec3* out);

	// NavAgent (E1.4): 0 when the entity isn't a running agent (a Nav Agent on a character, in a scene with a baked navmesh).
	// SetDestination: 1 on its way, -1 nothing on the navmesh near the destination (nothing changes). GetPath: as
	// Navigation_FindPath, from its feet (0 corners: no destination, or arrived; -1: not a running agent)
	int32_t (*NavAgent_SetDestination)(uint64_t entity, const glm::vec3* destination);
	int32_t (*NavAgent_Stop)(uint64_t entity);
	int32_t (*NavAgent_GetState)(uint64_t entity, ScriptNavAgentState* out);
	int32_t (*NavAgent_SetSettings)(uint64_t entity, float speed, float acceleration, float stoppingDistance);
	int32_t (*NavAgent_GetPath)(uint64_t entity, glm::vec3* out, int capacity, int32_t* complete);

	// NavArea and NavLink (E1.5): 0 when the entity has no such component. A change goes into the navmesh at once (the
	// queries after it see it), no new bake. NavArea: type (NavAreaComponent::AreaType), open (a Door), cost
	int32_t (*NavArea_Get)(uint64_t entity, int32_t* type, int32_t* open, float* cost);
	int32_t (*NavArea_Set)(uint64_t entity, int32_t open, float cost);
	int32_t (*NavLink_Get)(uint64_t entity, int32_t* type, int32_t* enabled);
	int32_t (*NavLink_SetEnabled)(uint64_t entity, int32_t enabled);

	// E7: the character's capsule another height, its bottom kept (crouching): 1 done, -1 refused (no room above to stand
	// up), 0 not a running character
	int32_t (*Character_SetHeight)(uint64_t entity, float height);

	// Model (Shooter Phase 1.2): ModelComponent::HiddenInMainView, the first-person player's body (its shadow stays). 0: the
	// entity has no model
	int32_t (*Model_GetHiddenInMainView)(uint64_t entity, int32_t* hidden);
	int32_t (*Model_SetHiddenInMainView)(uint64_t entity, int32_t hidden);
	// Shooter Phase 2.4: ModelComponent::Visible (off: not drawn at all, a weapon put away). 0: the entity has no model
	int32_t (*Model_GetVisible)(uint64_t entity, int32_t* visible);
	int32_t (*Model_SetVisible)(uint64_t entity, int32_t visible);

	// Shooter Phase 2.3. Particles from a place: as ParticleEmitter_Emit, from the burst's place and direction (0: the entity
	// has no ParticleEmitterComponent)
	int32_t (*ParticleEmitter_EmitBurst)(uint64_t entity, int32_t count, const ScriptParticleBurst* burst);
	// Lights (E8): kind 0 the entity's PointLightComponent, 1 its SpotLightComponent (0: it has none). Flash: a short point
	// light (World/Effects.h: FlashLight), fading out over its seconds (0: no running game)
	int32_t (*Light_GetSettings)(uint64_t entity, int32_t kind, ScriptLightSettings* out);
	int32_t (*Light_SetSettings)(uint64_t entity, int32_t kind, const ScriptLightSettings* value);
	int32_t (*Lights_Flash)(const glm::vec3* position, const glm::vec3* color, float intensity, float range, float seconds);
	// Decals (E6): a DecalComponent's color and blend (DecalSettings::BlendMode; 0: the entity has none); Spawn: a decal of
	// the scene's pool (World/Effects.h: SpawnedDecal; texture: an asset path, empty a soft spot; transform: its box), 0
	// without a running game; Clear: the pool's go
	int32_t (*Decal_GetColor)(uint64_t entity, glm::vec4* out);
	int32_t (*Decal_SetColor)(uint64_t entity, const glm::vec4* value);
	int32_t (*Decal_GetBlend)(uint64_t entity, int32_t* out);
	int32_t (*Decal_SetBlend)(uint64_t entity, int32_t value);
	int32_t (*Decals_Spawn)(const char16_t* texture, int length, const glm::mat4* transform, const glm::vec4* color, float lifetime, int32_t blend);
	void (*Decals_Clear)();
	// Route (Shooter Phase 5.1): RouteComponent, 0 when the entity has none. GetPoint: a point in the world (as the entity is
	// now) and its wait in seconds; -1 when index is out of range
	int32_t (*Route_Get)(uint64_t entity, int32_t* count, int32_t* loop);
	int32_t (*Route_GetPoint)(uint64_t entity, int32_t index, glm::vec3* world, float* wait);
	// Shooter 5.1: SceneNavigation::SetControlled (0: not a running agent, or on a link); a Nav Link's two ends in the world
	// (0: no Nav Link)
	int32_t (*NavAgent_SetControlled)(uint64_t entity, int32_t controlled);
	int32_t (*NavLink_GetEnds)(uint64_t entity, glm::vec3* start, glm::vec3* end);
	// ScenePhysics::SetCharacterEnabled (0: no Character Controller, or no game runs); enabled: 1 running, 0 off
	int32_t (*Character_SetEnabled)(uint64_t entity, int32_t enabled);
	int32_t (*Character_IsEnabled)(uint64_t entity, int32_t* enabled);
	// Debug drawings (Shooter Phase 5.2: ScriptDrawings, ScriptBindings.h): the editor's Script Drawings view on (1) or off,
	// set by a script too; lines, dots and triangles in the world for the frame (colors 0xAABBGGRR; width and radius in
	// pixels), kept only while the view is on
	int32_t (*Debug_IsEnabled)();
	void (*Debug_SetEnabled)(int32_t enabled);
	void (*Debug_DrawLine)(const glm::vec3* a, const glm::vec3* b, uint32_t color, float width);
	void (*Debug_DrawDot)(const glm::vec3* center, uint32_t color, float radius);
	void (*Debug_DrawTriangle)(const glm::vec3* a, const glm::vec3* b, const glm::vec3* c, uint32_t color);
	// The game's view (Shooter Phase 7.2.1: a HUD mark over a place in the world): its size in pixels (out: width, height),
	// the player's window or the editor's Viewport panel
	void (*Screen_GetSize)(uint32_t* out);
	// How much of it the debug overlay (F3) covers from the right edge, in pixels (0: hidden)
	float (*Screen_GetDebugOverlayWidth)();
	// The overlay (DebugOverlayMode: 0 hidden, 1 the frame rate, 2 all of it)
	int32_t (*Screen_GetDebugOverlay)();
	void (*Screen_SetDebugOverlay)(int32_t mode);
	// Ragdolls (Shooter Phase 12: SceneRagdolls, of a skinned model's entity): 0 when it can't (no game, no animated model,
	// fewer than two hitboxes on its bones; Stop, IsResting, Pull: no ragdoll; Pull: no such bone). Start: impulse in N s
	// at point in the world. IsActive: 1 it has one
	int32_t (*Ragdoll_Start)(uint64_t entity, const glm::vec3* impulse, const glm::vec3* point);
	int32_t (*Ragdoll_Stop)(uint64_t entity);
	int32_t (*Ragdoll_IsActive)(uint64_t entity);
	int32_t (*Ragdoll_IsResting)(uint64_t entity, int32_t* resting);
	int32_t (*Ragdoll_Pull)(uint64_t entity, const char16_t* bone, int length, const glm::vec3* target, float maxSpeed);
	// Start, falling slower (SceneRagdolls::Fall): gravity of the world's; slump seconds the joints hold the pose, at most
	// muscle N m, fading
	int32_t (*Ragdoll_StartFalling)(uint64_t entity, const glm::vec3* impulse, const glm::vec3* point, float gravity, float slump, float muscle);
	// No ragdoll collides with this entity's body from now on (SceneRagdolls::PassThrough); 0: it has none
	int32_t (*Ragdoll_PassThrough)(uint64_t entity);
	// The engine carries the agent along the Nav Links on its way, or its ways go over none; 0: it has no Nav Agent
	int32_t (*NavAgent_SetTakesLinks)(uint64_t entity, int32_t takesLinks);

	// The fingers on the game's view in this frame (docs/android/Android_Export_Plan.html, 3.2): how many, and one of them (0: no such
	// one). IsMobile: 1 on a phone, or as on one (--as-phone, the editor's Play as on a Phone)
	int32_t (*Input_GetTouchCount)();
	int32_t (*Input_GetTouch)(int32_t index, ScriptTouch* out);
	int32_t (*Application_IsMobile)();
};

// What C++ calls in C#; Interop.Initialize fills it in. A script instance is a GCHandle of the C# object. The Invoke
// functions return 0, or 1 when the script threw (C# has logged it)
struct ScriptManagedApi
{
	int (*GetRuntimeVersion)(char16_t* buffer, int capacity);   // the length written, -1 when it doesn't fit
	int (*GetRuntimeDirectory)(char16_t* buffer, int capacity); // the folder of the base library
	int (*LoadGameAssembly)(const char16_t* path, int length);  // 0 when loaded
	int (*UnloadGameAssembly)();                                // 0 collected, 1 still alive, -1 refused (instances left)
	void* (*CreateInstance)(const char16_t* className, int length, uint64_t entity); // nullptr: no such class, or it threw
	void (*DestroyInstance)(void* instance);
	int (*InvokeCreate)(void* instance);
	int (*InvokeUpdate)(void* instance, float dt);
	int (*InvokeFixedUpdate)(void* instance, float dt);
	// kind: ScriptCollisionKind; point and normal (from the script's entity towards the other) for CollisionEnter
	int (*InvokeCollision)(void* instance, int kind, uint64_t other, const glm::vec3* point, const glm::vec3* normal);
	// The game's script classes and their public fields, one report per call of report (user is passed through): the
	// number of classes, -1 on an error (logged)
	int (*DescribeScripts)(void* user, void (*report)(void* user, const ScriptFieldReport* field));
	// A public field of an instance, by name: 0 done, 1 not (logged: no such field, or of another type)
	int (*SetField)(void* instance, const char16_t* name, int length, const ScriptValue* value);
	int (*GetField)(void* instance, const char16_t* name, int length, ScriptValue* value);
	// An event of the entity's animator (6.4): its name and the state whose clip fired it
	int (*InvokeAnimationEvent)(void* instance, const char16_t* name, int nameLength, const char16_t* state, int stateLength);
	// A UI button's click (7.3): a method of the instance without parameters, by name (public or not): 0 called, 1 threw,
	// 2 its class has no such method
	int (*InvokeMethod)(void* instance, const char16_t* name, int length);
	// The button's Clicked event, to its C# listeners: 0, or 1 when one threw
	int (*InvokeButtonClicked)(uint64_t button);
	// The managed heap in bytes (without collecting) and the garbage collections since startup (7.4's debug overlay)
	void (*GetMemory)(int64_t* bytes, int32_t* collections);
	// A slider's On Value Changed (Milestone 2): a method of the instance with one float parameter, by name (public or
	// not): 0 called, 1 threw, 2 its class has no such method
	int (*InvokeMethodFloat)(void* instance, const char16_t* name, int length, float value);
	// The slider's ValueChanged event, to its C# listeners: 0, or 1 when one threw
	int (*InvokeSliderChanged)(uint64_t slider, float value);
	// A drop-down's On Value Changed (11.4): a method of the instance with one int parameter, as InvokeMethodFloat
	int (*InvokeMethodInt)(void* instance, const char16_t* name, int length, int32_t value);
	// The drop-down's ValueChanged event, to its C# listeners: 0, or 1 when one threw
	int (*InvokeDropdownChanged)(uint64_t dropdown, int32_t value);
	// Who listens to the UI's events (the editor's Inspector), for one element or all (0): a line per listener, "element \t
	// event \t entity \t class \t method \t lambda" (event 0 Clicked, 1 a slider's ValueChanged, 2 a drop-down's). The
	// length written, -1 when it doesn't fit
	int (*DescribeUIListeners)(uint64_t element, char16_t* buffer, int capacity);
	// The methods a UI element can call on a script class (parameters 0 none, 1 a float, 2 an int): a name per line; the
	// length written, -1 when it doesn't fit, 0 without such a class
	int (*DescribeMethods)(const char16_t* className, int length, int parameters, char16_t* buffer, int capacity);
};

enum class ScriptCollisionKind : int32_t { CollisionEnter = 0, CollisionExit = 1, TriggerEnter = 2, TriggerExit = 3 };
