using System.Numerics;
using System.Runtime.InteropServices;

namespace Morava
{
    // What C# may call in C++: plain C functions, blittable arguments only, strings as UTF-16 with a length. Same order and
    // layout as ScriptNativeApi and its structs in src/Scripting/ScriptApi.h; grows with each phase. The functions about an
    // entity return 0 when it doesn't exist (any more). Only Log is there outside a running game.
    [StructLayout(LayoutKind.Sequential)]
    unsafe struct NativeApi
    {
        public delegate* unmanaged<int, char*, int, void> Log;

        public delegate* unmanaged<ulong, int> Entity_Exists;
        public delegate* unmanaged<ulong, char*, int, int> Entity_GetName;
        public delegate* unmanaged<ulong, char*, int, int> Entity_SetName;
        public delegate* unmanaged<ulong, Vector3*, int> Entity_GetTranslation;
        public delegate* unmanaged<ulong, Vector3*, int> Entity_SetTranslation;
        public delegate* unmanaged<ulong, Quaternion*, int> Entity_GetRotation;
        public delegate* unmanaged<ulong, Quaternion*, int> Entity_SetRotation;
        public delegate* unmanaged<ulong, Vector3*, int> Entity_GetEulerAngles;
        public delegate* unmanaged<ulong, Vector3*, int> Entity_SetEulerAngles;
        public delegate* unmanaged<ulong, Vector3*, int> Entity_GetScale;
        public delegate* unmanaged<ulong, Vector3*, int> Entity_SetScale;
        public delegate* unmanaged<ulong, Matrix4x4*, int> Entity_GetWorldTransform;
        public delegate* unmanaged<ulong, char*, int, int> Entity_HasTag;
        public delegate* unmanaged<ulong, char*, int, int> Entity_AddTag;
        public delegate* unmanaged<ulong, char*, int, int> Entity_RemoveTag;
        public delegate* unmanaged<ulong, int, int> Entity_HasComponent;
        public delegate* unmanaged<ulong, int> Entity_Destroy;

        public delegate* unmanaged<char*, int, ulong> Scene_FindEntityByName;
        public delegate* unmanaged<char*, int, ulong*, int, int> Scene_FindEntitiesWithTag;

        public delegate* unmanaged<char*, int, NativeInputAction*, void> Input_GetAction;

        public delegate* unmanaged<ulong, Vector3*, int, int> Rigidbody_AddForce;
        public delegate* unmanaged<ulong, Vector3*, int, int> Rigidbody_AddTorque;
        public delegate* unmanaged<ulong, Vector3*, int> Rigidbody_GetLinearVelocity;
        public delegate* unmanaged<ulong, Vector3*, int> Rigidbody_SetLinearVelocity;
        public delegate* unmanaged<ulong, Vector3*, int> Rigidbody_GetAngularVelocity;
        public delegate* unmanaged<ulong, Vector3*, int> Rigidbody_SetAngularVelocity;

        public delegate* unmanaged<ulong, Vector3*, int> Character_SetVelocity;
        public delegate* unmanaged<ulong, NativeCharacterState*, int> Character_GetState;

        public delegate* unmanaged<Vector3*, Vector3*, float, uint, ulong, NativeRaycastHit*, int> Physics_Raycast;
        public delegate* unmanaged<Vector3*, float, Vector3*, float, uint, ulong, NativeRaycastHit*, int> Physics_SphereCast;
        public delegate* unmanaged<Vector3*, float, uint, ulong*, int, int> Physics_OverlapSphere;
        public delegate* unmanaged<Vector3*, Vector3*, Quaternion*, uint, ulong*, int, int> Physics_OverlapBox;

        public delegate* unmanaged<NativeTime*, void> Time_Get;

        public delegate* unmanaged<ulong, int> AudioSource_Play;
        public delegate* unmanaged<ulong, int> AudioSource_Pause;
        public delegate* unmanaged<ulong, int> AudioSource_Stop;
        public delegate* unmanaged<ulong, int> AudioSource_IsPlaying;
        public delegate* unmanaged<ulong, NativeAudioSettings*, int> AudioSource_GetSettings;
        public delegate* unmanaged<ulong, NativeAudioSettings*, int> AudioSource_SetSettings;
        public delegate* unmanaged<ulong, char*, int, int> AudioSource_GetClip;
        public delegate* unmanaged<ulong, char*, int, int> AudioSource_SetClip;
        public delegate* unmanaged<ulong, int*, int> AudioListener_GetActive;
        public delegate* unmanaged<ulong, int, int> AudioListener_SetActive;
        public delegate* unmanaged<ulong, float*, int> AudioListener_GetRoomSound;
        public delegate* unmanaged<ulong, float*, int> AudioListener_SetRoomSound;

        public delegate* unmanaged<char*, int, Vector3*, int, float, float, float, int> Audio_PlayOneShot;
        public delegate* unmanaged<char*, int, void> Audio_Preload;
        public delegate* unmanaged<float*, void> Audio_GetVolumes;
        public delegate* unmanaged<float*, void> Audio_SetVolumes;
        public delegate* unmanaged<Vector3*, float> Audio_GetMuffling;
        public delegate* unmanaged<float*, void> Audio_GetRoom;

        public delegate* unmanaged<ulong, NativeCameraSettings*, int> Camera_GetSettings;
        public delegate* unmanaged<ulong, NativeCameraSettings*, int> Camera_SetSettings;

        public delegate* unmanaged<char*, int, Vector3*, Quaternion*, ulong, ulong> Scene_Instantiate;
        public delegate* unmanaged<char*, int, int> Scene_Load;
        public delegate* unmanaged<char*, int, int> Scene_GetName;
        public delegate* unmanaged<char*, int, int> Scene_GetPath;

        public delegate* unmanaged<ulong, char*, int, int, float, int> Animator_SetParameter;
        public delegate* unmanaged<ulong, char*, int, int, float*, int> Animator_GetParameter;
        public delegate* unmanaged<ulong, char*, int, char*, int, float, int> Animator_Play;
        public delegate* unmanaged<ulong, NativeAnimatorInfo*, int> Animator_GetInfo;
        public delegate* unmanaged<ulong, char*, int, char*, int, int> Animator_GetState;
        public delegate* unmanaged<ulong, char*, int, Matrix4x4*, int> Animator_GetBoneTransform;

        public delegate* unmanaged<ulong, NativeUIRect*, int> UIRect_Get;
        public delegate* unmanaged<ulong, NativeUIRect*, int> UIRect_Set;
        public delegate* unmanaged<ulong, char*, int, int> UIText_GetText;
        public delegate* unmanaged<ulong, char*, int, int> UIText_SetText;
        public delegate* unmanaged<ulong, NativeUITextStyle*, int> UIText_GetStyle;
        public delegate* unmanaged<ulong, NativeUITextStyle*, int> UIText_SetStyle;
        public delegate* unmanaged<ulong, char*, int, int> UIText_GetFont;
        public delegate* unmanaged<ulong, char*, int, int> UIText_SetFont;
        public delegate* unmanaged<ulong, Vector4*, int> UIImage_GetColor;
        public delegate* unmanaged<ulong, Vector4*, int> UIImage_SetColor;
        public delegate* unmanaged<ulong, char*, int, int> UIImage_GetTexture;
        public delegate* unmanaged<ulong, char*, int, int> UIImage_SetTexture;
        public delegate* unmanaged<int, void> Input_SetCursorLocked;
        public delegate* unmanaged<int> Input_GetCursorState;

        public delegate* unmanaged<ulong, int*, int> UIButton_GetInteractable;
        public delegate* unmanaged<ulong, int, int> UIButton_SetInteractable;
        public delegate* unmanaged<ulong> UI_GetSelected;
        public delegate* unmanaged<ulong, int> UI_Select;
        public delegate* unmanaged<int> UI_IsPointerOver;
        public delegate* unmanaged<float, void> Time_SetTimeScale;
        public delegate* unmanaged<ulong, char*, int, int> Camera_GetTarget;
        public delegate* unmanaged<ulong, char*, int, int> Camera_SetTarget;
        public delegate* unmanaged<void> Application_Quit;
        public delegate* unmanaged<char*, int, char*, int, int> Settings_Get;
        public delegate* unmanaged<char*, int, char*, int, void> Settings_Set;
        public delegate* unmanaged<char*, int, int> Settings_Remove;
        public delegate* unmanaged<int> Settings_Save;
        public delegate* unmanaged<char*, int, int> Settings_GetFile;
        public delegate* unmanaged<ulong, NativeUISlider*, int> UISlider_Get;
        public delegate* unmanaged<ulong, NativeUISlider*, int> UISlider_Set;
        public delegate* unmanaged<int> Application_GetFullscreen;
        public delegate* unmanaged<int, void> Application_SetFullscreen;
        public delegate* unmanaged<uint*, int, int> Application_GetResolutions;
        public delegate* unmanaged<uint*, void> Application_GetResolution;
        public delegate* unmanaged<uint, uint, void> Application_SetResolution;
        public delegate* unmanaged<int> Application_GetVSync;
        public delegate* unmanaged<int, void> Application_SetVSync;
        public delegate* unmanaged<int> Application_GetFrameRateLimit;
        public delegate* unmanaged<int, void> Application_SetFrameRateLimit;
        public delegate* unmanaged<int> Application_GetBatteryFrameRateLimit;
        public delegate* unmanaged<int, void> Application_SetBatteryFrameRateLimit;
        public delegate* unmanaged<int> Application_GetMenuShown;
        public delegate* unmanaged<int, void> Application_SetMenuShown;
        public delegate* unmanaged<int> Application_IsOnBattery;
        public delegate* unmanaged<int, char*, int, int> Application_GetGpu;
        public delegate* unmanaged<int> Application_GetUsedGpu;
        public delegate* unmanaged<char*, int, int> Application_GetPreferredGpu;
        public delegate* unmanaged<char*, int, void> Application_SetPreferredGpu;
        public delegate* unmanaged<int> DisplayTest_GetModes;
        public delegate* unmanaged<int> DisplayTest_GetMode;
        public delegate* unmanaged<int> DisplayTest_GetDefaultMode;
        public delegate* unmanaged<int, void> DisplayTest_SetMode;
        public delegate* unmanaged<int> DisplayTest_GetLimit;
        public delegate* unmanaged<int, void> DisplayTest_SetLimit;
        public delegate* unmanaged<int> DisplayTest_GetRefreshRate;
        public delegate* unmanaged<int> EyeAdaptation_GetEnabled;
        public delegate* unmanaged<int, void> EyeAdaptation_SetEnabled;
        public delegate* unmanaged<float> EyeAdaptation_GetStops;
        public delegate* unmanaged<int> VolumetricLight_GetEnabled;
        public delegate* unmanaged<int, void> VolumetricLight_SetEnabled;
        public delegate* unmanaged<int> Quality_GetLevel;
        public delegate* unmanaged<int, void> Quality_SetLevel;
        public delegate* unmanaged<int> Quality_IsAutomatic;
        public delegate* unmanaged<int> Quality_IsRayTracingSupported;
        public delegate* unmanaged<float> Quality_GetRenderScale;
        public delegate* unmanaged<float, void> Quality_SetRenderScale;
        public delegate* unmanaged<int> Quality_IsRenderScaleAutomatic;
        public delegate* unmanaged<char*, int, int> Input_GetBindingCount;
        public delegate* unmanaged<char*, int, int, int, int*, char*, int, int> Input_GetBinding;
        public delegate* unmanaged<char*, int, int, int, int> Input_Rebind;
        public delegate* unmanaged<int> Input_GetRebindState;
        public delegate* unmanaged<void> Input_CancelRebind;
        public delegate* unmanaged<void> Input_ResetBindings;
        public delegate* unmanaged<char*, int, char*, int, int> SaveData_Get;
        public delegate* unmanaged<char*, int, char*, int, void> SaveData_Set;
        public delegate* unmanaged<char*, int, int> SaveData_Remove;
        public delegate* unmanaged<void> SaveData_RemoveAll;
        public delegate* unmanaged<int> SaveData_Save;
        public delegate* unmanaged<char*, int, int> SaveData_GetFile;
        public delegate* unmanaged<ulong, NativeUIDropdown*, int> UIDropdown_Get;
        public delegate* unmanaged<ulong, NativeUIDropdown*, int> UIDropdown_Set;
        public delegate* unmanaged<ulong, char*, int, int> UIDropdown_GetOptions;
        public delegate* unmanaged<ulong, char*, int, int> UIDropdown_SetOptions;

        public delegate* unmanaged<ulong, NativeVehicleInput*, int> Vehicle_SetInput;
        public delegate* unmanaged<ulong, NativeVehicleState*, int> Vehicle_GetState;
        public delegate* unmanaged<ulong, int*, int> Vehicle_GetControls;
        public delegate* unmanaged<ulong, int, int> Vehicle_SetControls;
        public delegate* unmanaged<ulong, float, float, int> Vehicle_SetGrip;
        public delegate* unmanaged<char*, int, char*, int, int> Asset_ReadText;
        public delegate* unmanaged<char*, int, int, int> Asset_PreloadTexture;
        public delegate* unmanaged<ulong, int, int> Vehicle_SetManual;
        public delegate* unmanaged<ulong, int, int> Vehicle_Shift;
        public delegate* unmanaged<ulong, int, int> Vehicle_SetGear;
        public delegate* unmanaged<ulong, float, int> Vehicle_SetEngineTorque;
        public delegate* unmanaged<ulong, NativeParticleSettings*, int> ParticleEmitter_GetSettings;
        public delegate* unmanaged<ulong, NativeParticleSettings*, int> ParticleEmitter_SetSettings;
        public delegate* unmanaged<ulong, int, int> ParticleEmitter_Emit;
        public delegate* unmanaged<ulong, int> ParticleEmitter_Clear;
        public delegate* unmanaged<ulong, NativeTrailSettings*, int> Trail_GetSettings;
        public delegate* unmanaged<ulong, NativeTrailSettings*, int> Trail_SetSettings;
        public delegate* unmanaged<ulong, int> Trail_Clear;
        public delegate* unmanaged<ulong, int, NativeWheelState*, int> Vehicle_GetWheel;

        public delegate* unmanaged<int> Navigation_IsReady;
        public delegate* unmanaged<Vector3*, Vector3*, Vector3*, int, int*, int> Navigation_FindPath;
        public delegate* unmanaged<Vector3*, Vector3*, Vector3*, int> Navigation_Raycast;
        public delegate* unmanaged<Vector3*, float, Vector3*, int> Navigation_NearestPoint;
        public delegate* unmanaged<Vector3*, float, Vector3*, int> Navigation_RandomPointAround;

        public delegate* unmanaged<ulong, Vector3*, int> NavAgent_SetDestination;
        public delegate* unmanaged<ulong, int> NavAgent_Stop;
        public delegate* unmanaged<ulong, NativeNavAgentState*, int> NavAgent_GetState;
        public delegate* unmanaged<ulong, float, float, float, int> NavAgent_SetSettings;
        public delegate* unmanaged<ulong, Vector3*, int, int*, int> NavAgent_GetPath;
        public delegate* unmanaged<ulong, int*, int*, float*, int> NavArea_Get;
        public delegate* unmanaged<ulong, int, float, int> NavArea_Set;
        public delegate* unmanaged<ulong, int*, int*, int> NavLink_Get;
        public delegate* unmanaged<ulong, int, int> NavLink_SetEnabled;

        public delegate* unmanaged<ulong, float, int> Character_SetHeight;

        public delegate* unmanaged<ulong, int*, int> Model_GetHiddenInMainView;
        public delegate* unmanaged<ulong, int, int> Model_SetHiddenInMainView;
        public delegate* unmanaged<ulong, int*, int> Model_GetVisible;
        public delegate* unmanaged<ulong, int, int> Model_SetVisible;

        public delegate* unmanaged<ulong, int, NativeParticleBurst*, int> ParticleEmitter_EmitBurst;
        public delegate* unmanaged<ulong, int, NativeLightSettings*, int> Light_GetSettings;
        public delegate* unmanaged<ulong, int, NativeLightSettings*, int> Light_SetSettings;
        public delegate* unmanaged<Vector3*, Vector3*, float, float, float, int> Lights_Flash;
        public delegate* unmanaged<ulong, Vector4*, int> Decal_GetColor;
        public delegate* unmanaged<ulong, Vector4*, int> Decal_SetColor;
        public delegate* unmanaged<ulong, int*, int> Decal_GetBlend;
        public delegate* unmanaged<ulong, int, int> Decal_SetBlend;
        public delegate* unmanaged<char*, int, Matrix4x4*, Vector4*, float, int, int> Decals_Spawn;
        public delegate* unmanaged<void> Decals_Clear;
        public delegate* unmanaged<ulong, int*, int*, int> Route_Get;
        public delegate* unmanaged<ulong, int, Vector3*, float*, int> Route_GetPoint;
        public delegate* unmanaged<ulong, int, int> NavAgent_SetControlled;
        public delegate* unmanaged<ulong, Vector3*, Vector3*, int> NavLink_GetEnds;
        public delegate* unmanaged<ulong, int, int> Character_SetEnabled;
        public delegate* unmanaged<ulong, int*, int> Character_IsEnabled;
        public delegate* unmanaged<int> Debug_IsEnabled;
        public delegate* unmanaged<int, void> Debug_SetEnabled;
        public delegate* unmanaged<Vector3*, Vector3*, uint, float, void> Debug_DrawLine;
        public delegate* unmanaged<Vector3*, uint, float, void> Debug_DrawDot;
        public delegate* unmanaged<Vector3*, Vector3*, Vector3*, uint, void> Debug_DrawTriangle;
        public delegate* unmanaged<uint*, void> Screen_GetSize;
        public delegate* unmanaged<float> Screen_GetDebugOverlayWidth;
        public delegate* unmanaged<int> Screen_GetDebugOverlay;
        public delegate* unmanaged<int, void> Screen_SetDebugOverlay;
        public delegate* unmanaged<ulong, Vector3*, Vector3*, int> Ragdoll_Start;
        public delegate* unmanaged<ulong, int> Ragdoll_Stop;
        public delegate* unmanaged<ulong, int> Ragdoll_IsActive;
        public delegate* unmanaged<ulong, int*, int> Ragdoll_IsResting;
        public delegate* unmanaged<ulong, char*, int, Vector3*, float, int> Ragdoll_Pull;
        public delegate* unmanaged<ulong, Vector3*, Vector3*, float, float, float, int> Ragdoll_StartFalling;
        public delegate* unmanaged<ulong, int> Ragdoll_PassThrough;
        public delegate* unmanaged<ulong, int, int> NavAgent_SetTakesLinks;
        public delegate* unmanaged<int> Input_GetTouchCount;
        public delegate* unmanaged<int, NativeTouch*, int> Input_GetTouch;
        public delegate* unmanaged<int> Application_IsMobile;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeInputAction
    {
        public Vector2 Value;
        public int Held, Pressed, Released, Exists, Analog;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeTouch
    {
        public int Id, Phase;
        public Vector2 Position, Delta;
        public int OnUI;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeCharacterState
    {
        public int Ground;
        public Vector3 Velocity;
        public Vector3 GroundNormal;
        public Vector3 GroundVelocity;
        public Vector3 GroundAngularVelocity;
        public float Height, StandingHeight;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeNavAgentState
    {
        public int OnNavMesh, HasDestination, PathPending, PathPartial, Arrived, Stuck;
        public Vector3 Destination;
        public Vector3 Velocity;
        public Vector3 DesiredVelocity;
        public float RemainingDistance;
        public float Speed, Acceleration, StoppingDistance;
        public int OnLink, LinkType;
        public ulong LinkEntity;
        public int Controlled, TakesLinks;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeVehicleInput
    {
        public float Forward, Steer, Brake, Handbrake;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeVehicleState
    {
        public float Speed, Rpm;
        public int Gear;
        public uint Wheels, WheelsOnGround;
        public NativeVehicleInput Applied;
        public float LateralSlip, LongitudinalSlip;
        public float MaxRpm, ShiftUpRpm;
        public int Manual, Gears;
        public float RevLimit;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeRaycastHit
    {
        public ulong Entity;
        public Vector3 Point;
        public Vector3 Normal;
        public float Distance;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeAudioSettings
    {
        public float Volume, Pitch;
        public float MinDistance, MaxDistance;
        public int Bus;
        public int Loop, Spatial;
        public int Reserved;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeParticleSettings
    {
        public int Emitting;
        public float Rate, RatePerMeter;
        public float SpeedMin, SpeedMax;
        public float SizeStart, SizeEnd;
        public Vector4 ColorStart, ColorEnd;
    }

    // ScriptParticleBurst
    [StructLayout(LayoutKind.Sequential)]
    struct NativeParticleBurst
    {
        public Vector3 Position;
        public Vector3 Direction;
        public float Speed, Lifetime;
    }

    // ScriptLightSettings
    [StructLayout(LayoutKind.Sequential)]
    struct NativeLightSettings
    {
        public int Enabled;
        public Vector3 Color;
        public float Intensity, Range;
        public float InnerAngle, OuterAngle;
        public int CastShadows;
        public float Softness, NearDistance;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeWheelState
    {
        public ulong Ground;
        public int OnGround;
        public float LateralSlip, LongitudinalSlip;
        public float SideSlide, SpinSlide, SlideSpeed;
        public float Radius;
        public Vector3 Point, Normal, LocalPoint, LocalNormal;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeTrailSettings
    {
        public int Emitting;
        public float Width, MinDistance, Lifetime;
        public Vector4 Color;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeCameraSettings
    {
        public int Primary;
        public float FieldOfView;
        public float NearClip, FarClip;
        public int Enabled;
        public uint DrawEvery;
        public float ViewModelFieldOfView;
        public float NormalFieldOfView;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeUIRect
    {
        public Vector2 AnchorMin, AnchorMax, Pivot, Position, Size;
        public int Visible;
        public float Rotation;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeUITextStyle
    {
        public Vector4 Color;
        public float Size, LineSpacing;
        public int Align, VerticalAlign, Wrap, Reserved;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeUISlider
    {
        public float Value, Min, Max, Step;
        public int WholeNumbers, Interactable;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeUIDropdown
    {
        public int Value, Count, Interactable, Open;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeAnimatorInfo
    {
        public float StateTime, NormalizedTime, FadeProgress;
        public int InTransition;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeTime
    {
        public float DeltaTime, FixedDeltaTime;
        public double Time;
        public ulong FrameCount, FixedStepCount;
        public float UnscaledDeltaTime, TimeScale;
        public double UnscaledTime;
    }

    // A script field's value (ScriptValue). Type: FieldKind. GetField: C++ gives Text room for TextCapacity characters
    [StructLayout(LayoutKind.Sequential)]
    unsafe struct NativeValue
    {
        public int Type;
        public int TextLength;
        public long Integer;
        public double Number;
        public Vector4 Vector;
        public ulong Entity;
        public char* Text;
        public int TextCapacity;
        public int Reserved;
    }

    // A class (Name null) or one of its fields (ScriptFieldReport)
    [StructLayout(LayoutKind.Sequential)]
    unsafe struct NativeFieldReport
    {
        public char* Class;
        public char* Name;
        public char* TypeName;
        public char* EnumNames;
        public long* EnumValues;
        public int ClassLength, NameLength, TypeNameLength, EnumNamesLength;
        public int EnumCount;
        public int Reserved;
        public NativeValue Default;
    }
}
