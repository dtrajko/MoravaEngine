using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>Where a hit came from (Phase 3.2, Player.HitDirections).</summary>
    public record struct HitDirection
    {
        public Entity? Source;   // what it came from, while it exists (null: the world, or gone)
        public Vector3 From;     // the point it came from, in the world
        public float Left;       // how much of its time is left: 1 just hit, 0 gone
        public float Strength;   // 0.4 a scratch to 1 a big hit
    }

    /// <summary>
    /// The player (docs/games/Shooter_Plan.html, Phase 1), on a Character (Inspector: Physics) whose entity stands at the
    /// feet. Each fixed step the local input becomes a PlayerCommand and the PlayerMotor moves the character by it (a
    /// fast walk, sprint, walk quietly, crouch, jump, fall damage); each frame the body (PlayerBody: the Body child's model
    /// and animator) shows it, the camera goes to the eyes (lower when crouched, eased) or over the shoulder (PlayerView),
    /// and the steps are heard. SwitchView (V) changes the view, SwapShoulder (X) the shoulder; both are kept in the
    /// settings. In first person the body (and the weapon in its hand) is hidden from the camera, its shadow stays, and the
    /// view model (the arms and the weapon, models marked View Model: E2) is shown at the eyes instead. In third person
    /// the body holds the weapon in its hand and aims where the camera looks (Phase 2.1: E3, E5).
    ///
    /// The weapons (Phase 2.4: PlayerArsenal; each a PlayerWeapon, its numbers from Assets/Weapons/&lt;name&gt;.weapon.json)
    /// are the rifle, the pistol and the knife, switched with the number keys, the wheel and Q; each has its model on the
    /// body's hand and on the view model's (the one out is visible: Model.Visible), and its own animator states. The
    /// weapon out fires, reloads and switches its fire mode (the knife strikes) in the fixed step from the same commands;
    /// its shots kick the look, and are heard here (Phase 2.2) and seen through Effects (WeaponEffects, Phase 2.3: the
    /// flash, the tracers, the hits), with a hit marker on the crosshair. Aim held aims down the sights: the view narrows,
    /// the first person's eye goes onto the sight line, the third person's camera comes closer.
    ///
    /// Phase 2.5, the sniper rifle (slot 2): its bolt worked after each shot (the body's and the arms' clip, its sounds),
    /// and its scope. Aim steps the zoom (4x, 10x, off), the wheel zooms between 2x and 12x. Scoping, the camera goes to
    /// the eyes (in third person too, back after), the view model comes up to the eye, then the scope's overlay (the HUD's)
    /// shows with a short darkening while the view narrows to the zoom; the view sways with the weapon's breathing (the
    /// shot goes where it looks), the look turns slower in proportion to the zoom (times the ScopeSensitivity setting).
    /// The camera's Normal Field of View is the unzoomed one, so far terrain and trees keep their detail (E10).
    ///
    /// Phase 3.1, health: PlayerHealth's rules (armor takes two thirds of a hit while it lasts; falls go through it),
    /// health packs, vests and ammo boxes (Pickup: TryPickUp), hazards (HazardZone). Dying, the body falls (both views: a
    /// camera above it looks down at it), the weapons are put away; Fire or Jump after RespawnDelay starts again at the
    /// last Checkpoint passed (none: where it started) with full health, StartArmor and every weapon as at the start.
    ///
    /// F2 (DebugFly) hands the view to the debug fly camera (the Camera entity's FlyCamera) and back: the player stands
    /// still meanwhile.
    ///
    /// Phase 4.2, ladders: Use on a Ladder climbs it (PlayerClimb: W and S up and down, Jump lets go; it steps off at the
    /// top and at the foot by itself). The weapon is put away and both hands are on the rungs: the body plays the climb's
    /// clips (Player.manim's Climb and ClimbTop, their time pinned to the height), and in first person the arms (the view
    /// model) play them too, placed where the body is and drawn with the world's field of view, the eyes at the head.
    /// </summary>
    public partial class Player : Entity, IDamageable
    {
        /// <summary>The view: the scene's camera entity (with a FlyCamera script for F2).</summary>
        public Entity? Camera;

        /// <summary>The body: a child at the feet with the model and its animator (Player.manim).</summary>
        public Entity? Body;

        /// <summary>The weapons in the body's right hand: the body's children on its hand_r bone (Inspector: Bone Attachment).</summary>
        public Entity? BodyGun, BodySniper, BodyPistol, BodyKnife;

        /// <summary>
        /// The sniper rifle on the left hand's bone (hand_l): shown instead of the right hand's while the right hand works
        /// the bolt (the weapon's LeftHand: its place there, by the clip). The body's, and the view model's below.
        /// </summary>
        public Entity? BodySniperLeft, ViewModelSniperLeft;

        /// <summary>
        /// First person's view model (Inspector: Model, View Model): the arms (ViewModel.manim), placed at the eyes each frame,
        /// and the weapons they hold, its children. Shown only in first person.
        /// </summary>
        public Entity? ViewModel;
        public Entity? ViewModelGun, ViewModelSniper, ViewModelPistol, ViewModelKnife;

        /// <summary>
        /// Phase 11.2: the suppressor (Assets/Models/OutpostWeapons/Suppressor.glb) at the pistol's muzzle, a child of the
        /// body's pistol and of the view model's: shown as the pistol is while a Suppressed weapon is out, hidden otherwise.
        /// </summary>
        public Entity? BodySuppressor, ViewModelSuppressor;

        /// <summary>Taking a weapon out, the view model comes up from this far below the view (meters), turned this far down (degrees).</summary>
        public float LoweredDrop = 0.28f, LoweredTilt = 35.0f;

        /// <summary>Third person: meters behind the shoulder, and to the side of the eyes.</summary>
        public float ThirdPersonDistance = 2.5f;
        public float ShoulderOffset = 0.5f;

        /// <summary>Times the input map's Look.</summary>
        public float Sensitivity = 1.0f;

        /// <summary>Meters from the feet to the eyes, standing (crouched: lower by what the capsule is).</summary>
        public float EyeHeight = 1.62f;

        public float MoveSpeed = 3.0f, SprintSpeed = 6.5f, WalkSpeed = 2.2f, CrouchSpeed = 1.8f;
        public float JumpHeight = 1.0f;
        public float CrouchHeight = 1.2f;

        /// <summary>
        /// Phase 3.1: the most health and armor (PlayerHealth: armor takes two thirds of a hit while it lasts), and the
        /// armor at the start and after a respawn.
        /// </summary>
        public float MaxHealth = 100.0f, MaxArmor = 100.0f, StartArmor = 0.0f;

        /// <summary>
        /// Dead, Fire (or Jump) starts again at the last checkpoint (Checkpoint; none: where the player started) once this
        /// many seconds passed: full health, StartArmor, every weapon as at the start, the first one out.
        /// </summary>
        public float RespawnDelay = 2.0f;

        /// <summary>Heard when hurt (not more often than HurtSoundEvery seconds) and when dying.</summary>
        public string HurtSound = "Assets/Audio/Player_Hurt.wav";
        public string DeathSound = "Assets/Audio/Player_Death.wav";
        public float HurtVolume = 0.7f, HurtSoundEvery = 0.3f;

        /// <summary>Dead, the camera looks down at the body from this far, rising to DeathCameraRise over the first seconds, turning slowly round it (degrees a second).</summary>
        public float DeathCameraDistance = 2.2f, DeathCameraRise = 3.6f, DeathCameraPitch = 55.0f, DeathCameraTurn = 8.0f;

        /// <summary>
        /// Steps: the sound ({0}: 1 to FootstepVariants), meters between steps and volumes by the way it moves. Crouched it
        /// makes none (with Alt or without).
        /// </summary>
        public string FootstepSound = "Assets/Audio/Footstep_{0}.wav";
        public int FootstepVariants = 4;
        public float StrideMove = 1.0f, StrideSprint = 2.1f, StrideWalk = 1.0f;
        /// <summary>
        /// Straight to the side the strides are this times as long (the strafe's steps: 0.76 m, half its 1.52 m cycle; it was
        /// a step-together's 0.36 m until Phase 5.5, which then played the steps twice as often as the legs took them), in
        /// between blended as Move's clips are.
        /// </summary>
        public float StrideSideScale = 0.76f;
        public float MoveVolume = 0.45f, SprintVolume = 0.9f, WalkVolume = 0.12f;

        /// <summary>
        /// Fire while sprinting (the user, 2026-12-08): the sprint stops, the weapon takes RaiseSeconds to come up, then
        /// fires (a press meanwhile is kept for it); the sprint comes back when Fire is let go and SprintAfterShot passed
        /// since the last shot, Shift still held.
        /// </summary>
        public float RaiseSeconds = 0.2f, SprintAfterShot = 0.3f;

        /// <summary>
        /// Phase 5.2, what the guards hear: a step or a landing carries its volume times this many meters (a sprint's 18 m,
        /// a quiet walk's 2.4); a bullet striking, this far round where it struck.
        /// </summary>
        public float StepNoisePerVolume = 20.0f, ImpactNoiseRadius = 6.0f;
        public string JumpSound = "Assets/Audio/JumpTakeoff.wav";
        public string LandSound = "Assets/Audio/Land.wav";

        /// <summary>
        /// The weapons carried (Phase 2.4), their data files' names (Assets/Weapons/&lt;name&gt;.weapon.json) separated by
        /// commas; the first one is out at the start. The shots' volume, the knife's.
        /// </summary>
        public string WeaponNames = "Rifle,Sniper,Pistol,Knife";
        public float ShotVolume = 0.8f, KnifeVolume = 0.7f;

        /// <summary>The scope's zoom stepped (Aim): its click, and the volume.</summary>
        public string ScopeSound = "Assets/Audio/Rifle_FireMode.wav";
        public float ScopeVolume = 0.25f;

        /// <summary>
        /// What the shots look like (Phase 2.3): the entity with the WeaponEffects script and its emitters. The hit marker's
        /// sound, its volume, and how long the marker shows (seconds; a kill's a little longer).
        /// </summary>
        public Entity? Effects;
        public string HitMarkerSound = "Assets/Audio/HitMarker.wav";
        public float HitMarkerVolume = 0.5f;
        public float HitMarkerSeconds = 0.18f, KillMarkerSeconds = 0.35f;

        CharacterController character = null!;
        PlayerMotor motor = null!;
        LocalPlayerInput input = null!;
        PlayerBody? body;
        PlayerView view = null!;
        PlayerViewSettings viewSettings = null!;
        Model? viewModelArms;
        float eyeOffset;          // the eyes below EyeHeight now (eased towards the crouch's)
        float stepDistance;       // meters walked since the last step's sound
        int lastVariant;
        Vector3 lastFeet;
        PlayerCommand lastCommand;
        readonly Random random = new Random(7);
        PlayerArsenal arsenal = null!;
        Animator? viewModelAnimator;
        Animator? bodyAnimator;
        Morava.Camera? camera;
        float baseFieldOfView = 70.0f, baseViewModelFieldOfView = 55.0f;
        // The camera at the eyes in the last frame (the first person, or scoped): the shots go from the eyes then
        bool cameraAtEyes = true;
        float aimBlend;               // 0 at the hip, 1 down the sights (eased, the weapon's AimSeconds)
        Vector3 lastEyes, lastCamera; // the last frame's: where the shots of the next fixed steps aim from
        int reloadSounds;             // the reload's sounds played so far (its cues)
        int boltSounds;               // the bolt's sounds played so far (its cues)
        float scopeBlend;             // 0 down, 1 up: the scope coming up (the view model to the eye, then the overlay)
        float shownZoom = 1.0f;       // the zoom the view shows (eased toward the weapon's)
        float sinceStep;              // seconds since the last fixed step (the sway between steps)
        float raiseLeft;              // seconds until the weapon is up after a sprint (RaiseSeconds)
        float sinceShot = 1e6f;       // seconds since the last shot (SprintAfterShot)
        bool firePending;             // Fire pressed while the weapon was down: fired once it is up
        WeaponEffects? effects;
        readonly List<ShotResult> shotsToShow = new(); // fired in fixed steps, shown in the frame
        float hitMarker;              // seconds the hit marker still shows

        /// <summary>Each weapon's models: on the body's hand, on the view model's.</summary>
        readonly Dictionary<PlayerWeapon, (Entity? Body, Entity? View)> held = new();

        /// <summary>The weapons' models on the left hand (the sniper rifle's: while the right hand works the bolt).</summary>
        readonly Dictionary<PlayerWeapon, (Entity? Body, Entity? View)> heldLeft = new();
        WeaponData.LeftHold? leftPlaced; // the left models' place now (the bolt's or the reload's)
        bool inLeftHand;

        // Phase 3.1: health and armor, dying and starting again
        PlayerHealth health = null!;
        float deadSeconds;            // since dying
        float deathYaw;               // the look's yaw when it died (the death camera turns from it)
        Vector3 spawnFeet;            // where it starts again: the last checkpoint's, or where it started
        float spawnYaw;
        float sinceHurtSound = 10.0f;
        float hurtFlash;              // the HUD's red at the edges: 1 at a hit, fading
        float messageLeft;            // seconds the HUD's pickup message still shows
        readonly List<HitDirection> hitDirections = new(); // Phase 3.2: where the recent hits came from (the HUD's arcs)

        // Phase 8.3: the camera's shake
        readonly ViewShake shake = new();

        /// <summary>
        /// The view's shake at its peak (degrees; GameOptions.CameraShake times it): a hit of ShakeFullDamage or more (rolled
        /// to its other side, thrown back or forward, turned), a landing at 10 m/s (down, and meters down), and one's own shot
        /// (rolled, for each degree the shot kicks up; to the other side each time).
        /// </summary>
        public float ShakeHitRoll = 2.6f, ShakeHitPitch = 1.6f, ShakeHitYaw = 0.6f, ShakeFullDamage = 25.0f;
        public float ShakeLandPitch = 2.0f, ShakeLandDrop = 0.08f, ShakeShotRoll = 0.35f;

        /// <summary>Third person: the shake times this (the camera is behind the one hit).</summary>
        public float ShakeThirdPerson = 0.6f;

        /// <summary>The camera's shake now, as it is seen: degrees down, left and rolled left (a test reads them).</summary>
        public Vector3 ShownShake { get; private set; }

        /// <summary>The body's last flinch (the Hit layer's state; "": none yet).</summary>
        public string LastFlinch { get; private set; } = "";

        // Phase 4.2: on a ladder
        readonly PlayerClimb climb = new();
        Vector3 climbEndVelocity;     // the climb ended in this fixed step: the velocity the walk goes on with
        bool climbEnded;
        int climbStepIndex;           // the climb's move last sounded (Ladder.StepIndex)

        /// <summary>Heard as a hand and a boot come onto the rungs ({0}: 1 to LadderStepVariants), and its volume.</summary>
        public string LadderStepSound = "Assets/Audio/Ladder_Step_{0}.wav";
        public int LadderStepVariants = 4;
        public float LadderStepVolume = 0.5f;

        bool Flying => Camera is FlyCamera fly && fly.IsActive;

        /// <summary>The weapon out (null: none could be read).</summary>
        public PlayerWeapon? Weapon => arsenal.Current;

        /// <summary>The weapons carried, the switching.</summary>
        public PlayerArsenal Arsenal => arsenal;

        /// <summary>Down the sights now (eased: 0 at the hip, 1 aiming), for the HUD and a test.</summary>
        public float AimBlend => aimBlend;

        /// <summary>
        /// The scope's overlay (Phase 2.5): shown (the view through the scope), how dark it still is coming up (0 to 1), and
        /// the zoom the view shows.
        /// </summary>
        public bool ScopeShown { get; private set; }
        public float ScopeDarkness { get; private set; }
        public float ScopeZoom => ScopeShown ? shownZoom : 1.0f;

        /// <summary>The setting the scope's turning is times (1: in proportion to the zoom alone; GameOptions keeps it).</summary>
        public const string ScopeSensitivitySetting = GameOptions.ScopeKey;

        /// <summary>The debug fly camera has the view (F2): the player stands still, the HUD is hidden.</summary>
        public bool IsFlying => Flying;

        /// <summary>The last shot, and the knife's last strike (a test reads them).</summary>
        public ShotResult LastShot { get; private set; }
        public ShotResult LastStrike { get; private set; }

        /// <summary>The hit marker on the crosshair: how much it still shows (1 at a hit, 0 gone), and whether the hit downed its target.</summary>
        public float HitMarker => KillMarker ? hitMarker / KillMarkerSeconds : hitMarker / HitMarkerSeconds;
        public bool KillMarker { get; private set; }

        /// <summary>Where the muzzle is now (the body's weapon, in both views: the same rules), the eyes if there is none.</summary>
        public Vector3 MuzzlePosition
        {
            get
            {
                PlayerWeapon? weapon = Weapon;
                Entity? gun = weapon != null && held.TryGetValue(weapon, out var models) ? models.Body : null;
                return gun != null && weapon != null ? Vector3.Transform(weapon.Data.Muzzle, gun.WorldTransform) : lastEyes;
            }
        }

        /// <summary>
        /// A held gun's muzzle and its barrel's way, as placed in the last frame: the first person's arms' (view) or the
        /// body's; null: none.
        /// </summary>
        public (Vector3 Muzzle, Vector3 Forward)? GunMuzzle(bool view)
        {
            PlayerWeapon? weapon = Weapon;
            Entity? gun = weapon != null && held.TryGetValue(weapon, out var models) ? (view ? models.View : models.Body) : null;
            return gun != null && weapon != null ? (Vector3.Transform(weapon.Data.Muzzle, gun.WorldTransform), GunForward(gun)) : null;
        }

        /// <summary>
        /// Commands from elsewhere instead of the input (a bot, a test driver; later a remote player): called each fixed step
        /// with the step's length. Null: the local input.
        /// </summary>
        public Func<float, PlayerCommand>? CommandSource { get; set; }

        /// <summary>Phase 4.2: on a ladder (the climb's state: its ladder, where on it, how it got on).</summary>
        public bool IsClimbing => climb.IsClimbing;
        public PlayerClimb ClimbState => climb;
        /// <summary>Where on the ladder (PlayerClimb.Position) the climb's pose was last set for (each frame; the fixed steps since may have climbed on).</summary>
        public float ClimbPosePosition { get; private set; }

        /// <summary>The motor's state, for what shows it (the HUD, a test).</summary>
        public bool IsCrouched => motor.IsCrouched;
        public bool IsGrounded => motor.IsGrounded;
        public bool IsSprinting => motor.IsSprinting;

        /// <summary>A gamepad's or a phone's switch between walking and running stands on running.</summary>
        public bool RunsOn => input.RunsOn;
        public float CurrentHeight => character.Height;
        /// <summary>Its speed over the ground (meters per second: what the guards' aim allows for, Phase 5.2).</summary>
        public float GroundSpeed
        {
            get
            {
                Vector3 v = character.Velocity - character.GroundVelocity;
                return new Vector2(v.X, v.Z).Length();
            }
        }

        /// <summary>The view (V switches it) and the shoulder (X): kept in the settings.</summary>
        public ViewMode View
        {
            get => view.Mode;
            set
            {
                view.Mode = value;
                Settings.SetBool(ThirdPersonSetting, value == ViewMode.ThirdPerson);
            }
        }

        public bool LeftShoulder
        {
            get => view.LeftShoulder;
            set
            {
                view.LeftShoulder = value;
                Settings.SetBool(LeftShoulderSetting, value);
            }
        }

        /// <summary>The body's state (Player.manim's), its heading, and where the camera is: for what shows them (a test).</summary>
        public string BodyState => body?.State ?? "";
        public string BodyUpperState => body?.UpperState ?? "";
        public string BodyClip => body?.Clip ?? "";              // (the animator's base state: RifleSprint running with the rifle)
        public float BodyUpperWeight => body?.UpperWeight ?? 1.0f; // (the UpperBody layer's weight: 0 then)
        public float BodyHeading => body?.Heading ?? 0.0f;
        public float BodyMoveAngle => body?.MoveAngle ?? 0.0f;
        public bool BodyHidden => body?.HiddenInMainView ?? false;
        public Vector3 CameraPosition => IsDead ? lastCamera : view.Position; // (dead: the death camera's)
        /// <summary>Degrees the view faces, positive to the left (0: north, along -Z): the HUD's map turns with it.</summary>
        public float Yaw => CommandSource != null ? lastCommand.Yaw : input.Yaw;
        public bool ViewModelShown => viewModelArms != null && !viewModelArms.HiddenInMainView;
        public string ViewModelState => viewModelAnimator?.GetLayerState("") ?? "";

        /// <summary>The model of a weapon on the body's hand and on the view model's (a test reads them).</summary>
        public (Entity? Body, Entity? View) ModelsOf(PlayerWeapon weapon) => held.TryGetValue(weapon, out var models) ? models : (null, null);

        const string ThirdPersonSetting = "ThirdPerson", LeftShoulderSetting = "LeftShoulder";

        protected override void OnCreate()
        {
            character = GetComponent<CharacterController>() ??
                throw new InvalidOperationException($"{Name} needs a Character (Inspector: Physics) for Player");
            PlayerMotorSettings settings = new PlayerMotorSettings
            {
                MoveSpeed = MoveSpeed, SprintSpeed = SprintSpeed, WalkSpeed = WalkSpeed, CrouchSpeed = CrouchSpeed, JumpHeight = JumpHeight, CrouchHeight = CrouchHeight,
            };
            motor = new PlayerMotor(character, settings);
            foreach (string clip in new[] { HurtSound, DeathSound, JumpSound, LandSound, ScopeSound, HitMarkerSound })
                Audio.Preload(clip); // (a sound's first time doesn't hold up its frame)
            Audio.Preload(FootstepSound, FootstepVariants);
            Audio.Preload(LadderStepSound, LadderStepVariants);
            motor.Jumped += () => PlaySound(JumpSound, 0.5f);
            motor.Jumped += () => body?.OnJumped();
            motor.Landed += OnLanded;
            climb.Ended += OnClimbEnded;

            if (Body != null)
                body = new PlayerBody(Body, new PlayerBodySettings(), BodyGun);
            else
                Log.Warn($"{Name}: no Body, the player has no model (and no shadow)");
            viewModelArms = ViewModel?.GetComponent<Model>();
            viewModelAnimator = ViewModel?.GetComponent<Animator>();
            bodyAnimator = Body?.GetComponent<Animator>();
            camera = Camera?.GetComponent<Morava.Camera>();
            GameOptions.ApplyAtStart(); // (the level played directly: no main menu put the saved options in place)
            if (camera != null)
            {
                baseViewModelFieldOfView = camera.ViewModelFieldOfView;
                camera.FieldOfView = GameOptions.FieldOfView;
            }
            ApplyOptions();
            effects = Effects as WeaponEffects;
            if (Effects != null && effects == null)
                Log.Warn($"{Name}: Effects has no WeaponEffects script: the shots show nothing");

            health = new PlayerHealth(MaxHealth, MaxArmor);
            health.Reset(StartArmor);
            health.Hurt += OnHurt;
            health.Died += OnDied;

            CreateArsenal();
            viewSettings = new PlayerViewSettings { Distance = ThirdPersonDistance, ShoulderOffset = ShoulderOffset };
            view = new PlayerView(viewSettings, Settings.GetBool(ThirdPersonSetting) ? ViewMode.ThirdPerson : ViewMode.FirstPerson,
                Settings.GetBool(LeftShoulderSetting));

            // The look starts as the camera was placed in the scene
            Vector3 angles = Camera != null ? Camera.EulerAngles : EulerAngles;
            input = new LocalPlayerInput(angles.Y, angles.X) { Sensitivity = Sensitivity * GameOptions.MouseSensitivity };
            // The player's own entity stays unturned: the body under it faces the look by its own yaw, so a turned player
            // turned the body, its gun and the muzzle the shots are checked from away from the look (11.2: a scene's start
            // facing turned the night's player 90 degrees: shots by a wall struck it)
            if (EulerAngles.LengthSquared() > 1e-6f)
            {
                Log.Warn($"{Name}: its own rotation {EulerAngles} reset (the start look comes from the camera)");
                EulerAngles = Vector3.Zero;
            }
            Input.CursorLocked = true;
            lastFeet = WorldPosition;
            StartFlashlight();
            StartLight();
            lastEyes = lastCamera = WorldPosition + new Vector3(0.0f, EyeHeight, 0.0f);
            spawnFeet = WorldPosition;
            spawnYaw = angles.Y;
            List<string> carried = new();
            foreach (PlayerWeapon w in arsenal.Weapons)
                carried.Add($"{w.Data.Slot} {w.Data.Name}");
            Log.Info($"{Name}: the player, {character.StandingHeight:0.00} m tall ({CrouchHeight:0.00} m crouched), {view.Mode}; " +
                $"{string.Join(", ", carried)}; V the view, X the shoulder, F2 the fly camera");
        }

        // The weapons by their names, each with its models (the scene's, by the weapon's name), the first one out
        void CreateArsenal()
        {
            Dictionary<string, (Entity? Body, Entity? View)> models = new()
            {
                ["Rifle"] = (BodyGun, ViewModelGun), ["Sniper"] = (BodySniper, ViewModelSniper),
                ["Pistol"] = (BodyPistol, ViewModelPistol), ["Knife"] = (BodyKnife, ViewModelKnife),
            };
            List<PlayerWeapon> carried = new();
            foreach (string name in WeaponNames.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
            {
                WeaponData? data = WeaponData.Load(name);
                if (data == null)
                    continue;
                data.PreloadSounds();
                PlayerWeapon weapon = new PlayerWeapon(data, this);
                weapon.Fired += OnFired;
                weapon.DryFired += () => PlaySound(data.EmptySound, 0.6f);
                weapon.FireModeChanged += mode => { PlaySound(data.FireModeSound, 0.5f); Log.Info($"{Name}: {data.Name} {mode}"); };
                weapon.ReloadStarted += () => { reloadSounds = 0; body?.Reloading(true); PlayView(data.ViewReload, 0.1f); };
                weapon.ReloadFinished += () => { body?.Reloading(false); PlayView(data.ViewAim, 0.15f); };
                weapon.Swung += () => OnSwung(weapon);
                weapon.Struck += OnStruck;
                weapon.AttackEnded += () => { body?.Attack(null); PlayView(data.ViewAim, 0.15f); };
                weapon.BoltStarted += () => { boltSounds = 0; body?.Attack(data.BodyBolt); PlayView(data.ViewBolt, 0.08f); };
                weapon.BoltFinished += () => { body?.Attack(null); PlayView(data.ViewAim, 0.12f); };
                weapon.ZoomStepped += zoom => PlaySound(ScopeSound, ScopeVolume);
                carried.Add(weapon);
                if (!models.TryGetValue(data.Models, out var pair))
                    Log.Warn($"{Name}: no models for the weapon {data.Name}");
                held[weapon] = pair;
                if (data.Name == "Sniper")
                {
                    heldLeft[weapon] = (BodySniperLeft, ViewModelSniperLeft);
                    if (BodySniperLeft == null || ViewModelSniperLeft == null)
                        Log.Warn($"{Name}: no left-hand models for the {data.Name}: it moves with the right hand on the bolt");
                }
            }
            arsenal = new PlayerArsenal(carried);
            arsenal.Holstering += weapon => PlayView(weapon.Data.ViewAim, 0.1f);
            arsenal.Switched += (from, to) => ShowWeapon(to);
            arsenal.Drawn += weapon => Log.Info($"{Name}: {weapon.Data.Name} out");
            // The first weapon named is out at the start (the arsenal sorts them by slot)
            if (carried.Count > 0)
                arsenal.Choose(arsenal.IndexOfSlot(carried[0].Data.Slot));
            // Only the one out: the others' models hidden everywhere (nothing of them, not even a shadow)
            foreach (var (weapon, pair) in held)
                SetVisible(pair, weapon == arsenal.Current);
            foreach (var pair in heldLeft.Values)
                SetVisible(pair, false);
            if (arsenal.Current != null)
                ShowWeapon(arsenal.Current, quiet: true);
        }

        // A weapon comes out: its models shown, the other ones' hidden, the body's and the view model's states its own
        void ShowWeapon(PlayerWeapon weapon, bool quiet = false)
        {
            foreach (var (other, pair) in held)
                SetVisible(pair, other == weapon);
            foreach (var pair in heldLeft.Values)
                SetVisible(pair, false);
            inLeftHand = false;
            Entity? bodyModel = held.TryGetValue(weapon, out var models) ? models.Body : null;
            WeaponData data = weapon.Data;
            body?.SetWeapon(bodyModel, data.BodyAim, data.BodyReady, data.BodyReload, data.BodySprint);
            PlayView(data.ViewAim, 0.0f);
            if (!quiet)
                PlaySound(data.DrawSound, 0.5f);
        }

        static void SetVisible((Entity? Body, Entity? View) pair, bool visible)
        {
            foreach (Entity? e in new[] { pair.Body, pair.View })
                if (e?.GetComponent<Model>() is Model model && model.Visible != visible)
                    model.Visible = visible;
        }

        void PlayView(string state, float fade)
        {
            if (!string.IsNullOrEmpty(state))
                viewModelAnimator?.Play(state, fade);
        }

        protected override void OnFixedUpdate(float dt)
        {
            PlayerCommand command = CommandSource != null ? CommandSource(dt) :
                Flying ? new PlayerCommand { Yaw = input.Yaw, Pitch = input.Pitch } : input.Sample();
            if (IsDead)
            {
                // Lying: the character only falls (no move, no weapon); Fire or Jump starts again once RespawnDelay passed
                deadSeconds += dt;
                motor.Step(new PlayerCommand { Yaw = command.Yaw, Pitch = command.Pitch }, dt);
                lastCommand = new PlayerCommand { Yaw = command.Yaw, Pitch = command.Pitch };
                sinceStep = 0.0f;
                if (CanRespawn && (command.FirePressed || command.Jump))
                    Respawn();
                return;
            }
            // On a ladder (Phase 4.2): only the climb (no weapon, no Use)
            if (climb.IsClimbing)
            {
                climbEnded = false;
                motor.StepClimb(climb.Step(command, WorldPosition, dt));
                if (climbEnded)
                    motor.EndClimb(climbEndVelocity);
                lastCommand = command;
                sinceStep = 0.0f;
                return;
            }
            // Use: the door (or whatever can be used) looked at within its reach (Phase 4.1); held: a Station's work (7.2).
            // Dragging a body: Use lets it go, whatever is looked at (Phase 11.3), but on a lift, where Drag does
            UseHeld = command.UseHeld;
            if (command.Use || command.Drag)
            {
                IUsable? use = FindUse(lastEyes, PlayerWeapon.LookDirection(command.Yaw, command.Pitch), out Guard? near);
                if (command.Drag && near != null)
                    ToggleDrag(near);
                else if (command.Use)
                    use?.Use(this);
            }
            StepDrag(command); // (Phase 11.3: let go when the weapon is wanted or the body can't come along)
            arsenal.Step(command, dt);
            PlayerWeapon? weapon = arsenal.Current;
            // Aiming down the sights slows the walk and stops the sprint: Aim held wins over Shift (with a weapon that can
            // aim, not reloading, not switching). A scope: while its zoom is wanted (Aim pressed it), also during the bolt
            bool aiming = weapon != null && !weapon.IsReloading && !arsenal.IsSwitching && dragged == null &&
                (weapon.Data.HasScope ? weapon.Zoom > 0.0f || command.AimPressed : command.Aim && weapon.Data.CanAimDownSights);
            motor.AimSpeedScale = aiming ? weapon!.Data.AimSpeedScale : 1.0f;
            motor.CarrySpeedScale = (weapon?.Data.MoveSpeedScale ?? 1.0f) * (dragged != null ? DragSpeedScale : 1.0f);
            // Fire stops the sprint (Fire held, a press waiting for the weapon to come up, just after a shot)
            bool canFire = weapon != null && !weapon.IsReloading && !arsenal.IsSwitching;
            if (!canFire)
                firePending = false;
            sinceShot += dt;
            motor.SprintBlocked = dragged != null || canFire && (command.Fire || command.FirePressed || firePending || sinceShot < SprintAfterShot);
            motor.Step(command, dt);
            lastCommand = command;
            sinceStep = 0.0f;
            // The weapon down while sprinting, and for RaiseSeconds after it, coming up
            raiseLeft = motor.IsWeaponLowered ? RaiseSeconds : MathF.Max(raiseLeft - dt, 0.0f);
            bool lowered = motor.IsWeaponLowered || raiseLeft > 0.0f || dragged != null || dragLower > 0.0f;
            if (weapon != null)
            {
                Vector3 velocity = motor.Velocity;
                // While a switch is under way the weapon doesn't fire (nor aims): no buttons for it
                PlayerCommand forWeapon = command;
                if (arsenal.IsSwitching || dragged != null)
                {
                    firePending = false;
                    forWeapon.Fire = forWeapon.FirePressed = forWeapon.Reload = forWeapon.FireMode = forWeapon.Aim = forWeapon.AimPressed = false;
                    forWeapon.Zoom = 0.0f;
                }
                // A press while the weapon is down: kept, and fired as soon as it is up
                else if (lowered && command.FirePressed)
                    firePending = true;
                else if (!lowered && firePending)
                {
                    forWeapon.Fire = forWeapon.FirePressed = true;
                    firePending = false;
                }
                weapon.Step(forWeapon, new AimContext
                {
                    Camera = lastCamera, Eyes = lastEyes, Muzzle = MuzzlePosition, FromEyes = cameraAtEyes,
                    Speed = new Vector2(velocity.X, velocity.Z).Length(),
                    Grounded = motor.IsGrounded, Crouched = motor.IsCrouched, Sprinting = lowered,
                }, dt);
            }
        }

        void OnFired(ShotResult shot)
        {
            LastShot = shot;
            ShotsFired++;
            sinceShot = 0.0f;
            if (shot.Dealt && shot.Target is Guard)
                ShotsHit++;
            WeaponData data = Weapon!.Data;
            if (data.ShotVariants > 0 && !string.IsNullOrEmpty(data.ShotSound))
                Audio.PlayOneShot(string.Format(data.ShotSound, random.Next(1, data.ShotVariants + 1)), shot.From, ShotVolume,
                    AudioBus.Effects, 0.97f + 0.06f * (float)random.NextDouble());
            // Heard (Phase 5.2: the guards): the shot far, where it struck near it
            Noise.Make(shot.From, data.NoiseRadius, this, NoiseKind.Shot);
            if (shot.Hit)
                Noise.Make(shot.Point, ImpactNoiseRadius, this, NoiseKind.Impact);
            // Phase 11.1: a light's head shot out
            if (shot.Hit && shot.Entity is IBreakable breakable)
                breakable.Break(shot.Point, this);
            if (CommandSource == null)
                input.Kick(shot.KickUp, shot.KickLeft); // the local player's look (a bot's or a test's commands bring their own)
            shake.Push(0.0f, 0.0f, ShakeShotRoll * shot.KickUp * (ShotsFired % 2 == 0 ? 1.0f : -1.0f));
            PlayView(data.ViewFire, 0.02f);
            shotsToShow.Add(shot); // its flash and its hit: in the frame, where the view model is then
            if (shot.Dealt)
                ShowHitMarker(shot.Target);
        }

        // The knife: the strike starts (its clip on the body and the arms, the swish), its blade arrives (what it struck)
        void OnSwung(PlayerWeapon weapon)
        {
            WeaponData data = weapon.Data;
            body?.Attack(data.BodyAttack);
            PlayView(data.ViewAttack, 0.05f);
            if (data.SwingVariants > 0 && !string.IsNullOrEmpty(data.SwingSound))
                Audio.PlayOneShot(string.Format(data.SwingSound, random.Next(1, data.SwingVariants + 1)), lastEyes, KnifeVolume * 0.7f,
                    AudioBus.Effects, 0.95f + 0.1f * (float)random.NextDouble());
        }

        void OnStruck(ShotResult strike)
        {
            LastStrike = strike;
            if (!strike.Hit)
                return;
            WeaponData data = Weapon!.Data;
            bool flesh = WeaponEffects.SurfaceOf(strike) == Surface.Flesh;
            string sound = flesh ? data.HitFleshSound : data.HitHardSound;
            if (!string.IsNullOrEmpty(sound))
                Audio.PlayOneShot(sound, strike.Point, KnifeVolume, AudioBus.Effects, 0.95f + 0.1f * (float)random.NextDouble());
            effects?.Strike(strike);
            if (strike.Dealt)
                ShowHitMarker(strike.Target);
            if (strike.Behind && strike.Dealt)
                Log.Info($"{Name}: a takedown ({strike.Target?.Name})");
        }

        void ShowHitMarker(Entity? target)
        {
            bool kill = (target is Dummy dummy && dummy.IsDown) || (target is Guard guard && guard.IsDead);
            KillMarker = kill || (KillMarker && hitMarker > 0.0f);
            hitMarker = KillMarker ? KillMarkerSeconds : HitMarkerSeconds;
            PlaySound(HitMarkerSound, HitMarkerVolume * (kill ? 1.3f : 1.0f));
        }

        // The shots fired since the last frame: their flashes at the muzzle (in first person the view model's, placed this
        // frame), their tracers and hits
        void ShowShots(bool firstPerson)
        {
            if (shotsToShow.Count == 0)
                return;
            PlayerWeapon? weapon = Weapon;
            if (effects != null && weapon != null && held.TryGetValue(weapon, out var models))
            {
                Vector3 muzzle = MuzzlePosition;
                Vector3 direction = models.Body != null ? GunForward(models.Body) : shotsToShow[^1].Direction;
                Vector3 viewMuzzle = models.View != null ? Vector3.Transform(weapon.Data.Muzzle, models.View.WorldTransform) : muzzle;
                Vector3 viewDirection = models.View != null ? GunForward(models.View) : direction;
                // The tracer from the barrel one sees: in first person the arms' (drawn with their own field of view: their
                // muzzle where it shows), else the body's
                Vector3 tracerFrom = firstPerson && models.View != null ? AsSeen(viewMuzzle) : muzzle;
                foreach (ShotResult shot in shotsToShow)
                    effects.Shot(shot, muzzle, direction, firstPerson, viewMuzzle, viewDirection, tracerFrom, weapon.Data.Suppressed);
            }
            shotsToShow.Clear();
        }

        // A point of the view model (drawn with ViewModelFieldOfView) moved to where it shows in the world's view (the camera's
        // field of view): at the same depth, out from the view's middle by the ratio of the two lenses
        Vector3 AsSeen(Vector3 point)
        {
            if (camera == null || Camera == null)
                return point;
            Matrix4x4 m = Camera.WorldTransform;
            Vector3 position = new Vector3(m.M41, m.M42, m.M43);
            Vector3 right = Vector3.Normalize(new Vector3(m.M11, m.M12, m.M13)), up = Vector3.Normalize(new Vector3(m.M21, m.M22, m.M23));
            Vector3 forward = -Vector3.Normalize(new Vector3(m.M31, m.M32, m.M33));
            Vector3 q = point - position;
            float lens = MathF.Tan(camera.FieldOfView * MathF.PI / 360.0f) / MathF.Tan(camera.ViewModelFieldOfView * MathF.PI / 360.0f);
            return position + forward * Vector3.Dot(q, forward) + (right * Vector3.Dot(q, right) + up * Vector3.Dot(q, up)) * lens;
        }

        // A gun model's barrel points along its own +X
        static Vector3 GunForward(Entity gun)
        {
            Matrix4x4 m = gun.WorldTransform;
            Vector3 x = new Vector3(m.M11, m.M12, m.M13);
            return x.LengthSquared() > 1e-10f ? Vector3.Normalize(x) : Vector3.UnitZ;
        }

        // The options (GameOptions) as they are now: the pause menu's Settings change them while the game stands still
        void ApplyOptions()
        {
            baseFieldOfView = GameOptions.FieldOfView;
            // The levels of detail are meant for the normal view: zoomed in, far things keep the detail of their size (E10)
            if (camera != null && MathF.Abs(camera.NormalFieldOfView - baseFieldOfView) > 0.01f)
                camera.NormalFieldOfView = baseFieldOfView;
            if (input != null)
                input.Sensitivity = Sensitivity * GameOptions.MouseSensitivity;
        }

        protected override void OnUpdate(float dt)
        {
            ApplyOptions();
            // Paused (and a moment after: the click on Resume), the game's keys wait; the look neither turns nor reads the wheel
            bool blocked = PauseMenu.BlocksGame;
            input.Blocked = blocked;
            if (!blocked && Input.WasPressed("DebugFly") && Camera is FlyCamera fly)
                fly.IsActive = !fly.IsActive;
            if (Flying)
            {
                body?.Update(dt, Vector3.Zero, motor.IsGrounded, motor.IsCrouched, false, false, lastCommand.Yaw, lastCommand.Pitch);
                if (body != null)
                    body.HiddenInMainView = false; // the fly camera sees the player standing there
                ShowViewModel(false);
                ShowShots(false);
                return;
            }
            hurtFlash = MathF.Max(0.0f, hurtFlash - dt / 0.6f);
            messageLeft = MathF.Max(0.0f, messageLeft - dt);
            AgeHitDirections(dt);
            UpdateLight(dt);
            sinceHurtSound += dt;
            if (IsDead)
            {
                SetFlashlight(false);
                UpdateDeathCamInput();
                UpdateDeathView(dt);
                return;
            }
            GuardTrails.Record(); // (the death cam's: the killer's way)
            if (!blocked && Input.WasPressed("SwitchView"))
                View = View == ViewMode.FirstPerson ? ViewMode.ThirdPerson : ViewMode.FirstPerson;
            if (!blocked && Input.WasPressed("SwapShoulder"))
                LeftShoulder = !LeftShoulder;
            if (!blocked && Input.WasPressed("Flashlight"))
                SetFlashlight(!FlashlightOn);
            if (climb.IsClimbing)
            {
                UpdateClimbView(dt);
                return;
            }

            PlayerWeapon? weapon = Weapon;
            sinceStep += dt;
            UpdateScope(weapon, dt);
            if (CommandSource == null)
            {
                input.UpdateLook(dt);
                if (weapon != null && !weapon.IsMelee)
                    input.RecoverKick(dt, weapon.Data.RecoilRecovery, weapon.Data.RecoilRecoveryDelay);
            }
            ReloadSounds();
            BoltSounds();
            float yaw = CommandSource != null ? lastCommand.Yaw : input.Yaw;
            float pitch = CommandSource != null ? lastCommand.Pitch : input.Pitch;

            // Down the sights: eased in the weapon's time, the view and the view model narrowed, the third person's camera
            // closer. A scope: the view model up to the eye in the first half of its coming up, then the scope's view
            float aimSeconds = weapon != null ? MathF.Max(0.01f, weapon.Data.AimSeconds) : 0.2f;
            bool aiming = weapon != null && weapon.IsAiming && !arsenal.IsSwitching;
            aimBlend = Math.Clamp(aimBlend + (aiming ? dt : -dt) / aimSeconds, 0.0f, 1.0f);
            float aimEase = aimBlend * aimBlend * (3.0f - 2.0f * aimBlend);
            float ads = 0.0f;
            if (weapon != null)
            {
                WeaponData data = weapon.Data;
                float raise = Math.Clamp(scopeBlend * 2.0f, 0.0f, 1.0f);
                ads = data.HasScope ? raise * raise * (3.0f - 2.0f * raise) : data.CanAimDownSights ? aimEase : 0.0f;
                if (camera != null)
                {
                    // The sights narrow the view as much as from the default (70) to the weapon's AimFieldOfView, from whatever
                    // the player chose (as a lens: by the tangents of the halves)
                    float sightsFov = data.HasScope ? baseFieldOfView : ZoomedFieldOfView(
                        MathF.Tan(GameOptions.DefaultFieldOfView * MathF.PI / 360.0f) / MathF.Tan(data.AimFieldOfView * MathF.PI / 360.0f));
                    float fov = ScopeShown ? ZoomedFieldOfView(shownZoom) : baseFieldOfView + (sightsFov - baseFieldOfView) * ads;
                    float viewFov = baseViewModelFieldOfView + (data.AimViewModelFieldOfView - baseViewModelFieldOfView) * ads;
                    if (MathF.Abs(camera.FieldOfView - fov) > 0.01f || MathF.Abs(camera.ViewModelFieldOfView - viewFov) > 0.01f)
                    {
                        camera.FieldOfView = fov;
                        camera.ViewModelFieldOfView = viewFov;
                    }
                }
                viewSettings.Distance = ThirdPersonDistance + (data.AimDistance - ThirdPersonDistance) * ads;
            }

            // The body shows what the motor does (the same in both views)
            body?.Update(dt, motor.Velocity, motor.IsGrounded, motor.IsCrouched, motor.IsWalking, motor.IsSprinting, yaw, pitch);

            // The eyes: down with the capsule when crouched, eased so the view doesn't jump; the camera there or over the shoulder
            float crouchDrop = character.StandingHeight - character.Height;
            eyeOffset += (crouchDrop - eyeOffset) * MathF.Min(1.0f, 14.0f * dt);
            Vector3 eyes = WorldPosition + new Vector3(0.0f, EyeHeight - eyeOffset, 0.0f);
            Vector3 cameraPosition = view.Update(dt, eyes, yaw, pitch, this);
            lastEyes = eyes;
            lastCamera = cameraPosition;
            UpdateDrag(dt); // (Phase 11.3: the body dragged after the feet)
            PlaceFlashlight(eyes, yaw, pitch);
            // (Dragging a body: it is what Use is for, the HUD's prompt says so; on a lift both have a prompt)
            Guard? dragTarget = null;
            UseTarget = IsDead || Flying ? null : FindUse(eyes, PlayerWeapon.LookDirection(yaw, pitch), out dragTarget);
            DragTarget = dragTarget;
            input.UseOrDrag = DragTarget != null && !ReferenceEquals(UseTarget, DragTarget);
            if (body != null)
                body.HiddenInMainView = view.HidesBody;
            UpdateHand(weapon);
            // The view model in first person (scoping in third person too), once the camera is at the eyes (not while a
            // switch glides); the scope's view (from halfway up) hides it
            bool atEyes = Vector3.DistanceSquared(cameraPosition, eyes) < 0.0001f;
            cameraAtEyes = atEyes;
            bool firstPerson = (view.Mode == ViewMode.FirstPerson || view.AtEyes) && atEyes;
            ScopeShown = weapon != null && weapon.Data.HasScope && scopeBlend >= 0.5f && atEyes;
            ScopeDarkness = ScopeShown ? 0.85f * Math.Clamp(1.0f - (scopeBlend - 0.5f) / 0.5f, 0.0f, 1.0f) : 0.0f;
            // The shake (Phase 8.3): on the camera and the arms with it, not on the look the shots go by (lastCamera, the
            // command's yaw and pitch). Zoomed in as many pixels as without the zoom, not as many degrees
            shake.Update(dt);
            float shaken = GameOptions.CameraShake * (firstPerson ? 1.0f : ShakeThirdPerson);
            float zoomed = camera != null ? MathF.Tan(camera.FieldOfView * MathF.PI / 360.0f) / MathF.Tan(baseFieldOfView * MathF.PI / 360.0f) : 1.0f;
            Vector3 shown = shake.Angles * shaken * new Vector3(zoomed, zoomed, 1.0f);
            ShownShake = shown;
            Vector3 shownPosition = cameraPosition - Vector3.UnitY * (shake.Drop * shaken);
            if (Camera != null)
            {
                // Scoped, the look sways with the breathing (the weapon's, as the shots aim)
                Vector2 sway = ScopeShown && weapon != null ? weapon.SwayAt(sinceStep) : Vector2.Zero;
                Camera.Translation = shownPosition;
                Camera.EulerAngles = new Vector3(pitch + sway.Y + shown.X, yaw + sway.X + shown.Y, shown.Z);
            }
            ShowViewModel(firstPerson && !ScopeShown);
            if (firstPerson && weapon != null)
                PlaceViewModel(shownPosition, yaw + shown.Y, pitch + shown.X, shown.Z, weapon.Data, ads);
            ShowShots(firstPerson && !ScopeShown);
            hitMarker = MathF.Max(0.0f, hitMarker - dt);

            // The steps: one each stride walked on the ground, louder sprinting, quieter walking, none crouched
            Vector3 feet = WorldPosition;
            Vector3 moved = feet - lastFeet;
            lastFeet = feet;
            if (!motor.IsGrounded || motor.IsCrouched)
            {
                stepDistance = 0.0f;
                return;
            }
            stepDistance += new Vector2(moved.X, moved.Z).Length();
            float stride = motor.IsWalking ? StrideWalk : motor.IsSprinting ? StrideSprint : StrideMove;
            if (!motor.IsSprinting && body != null)
            {
                float angle = MathF.Abs(body.MoveAngle);
                float side = (angle <= 90.0f ? angle : 180.0f - angle) / 90.0f;
                stride *= 1.0f + (StrideSideScale - 1.0f) * side;
            }
            if (stepDistance >= stride)
            {
                stepDistance = 0.0f;
                PlayFootstep(motor.IsWalking ? WalkVolume : motor.IsSprinting ? SprintVolume : MoveVolume);
            }
        }

        // The view model's model faces +Z (the camera looks along -Z): turned half round, then by the look. Its eye at the
        // camera, moved by the offset in the camera's space (the model's X is the camera's left, its Z the camera's forward);
        // down the sights the eye is the weapon's AimEye (on the sight line) and nothing is moved. Switching, it drops below
        // the view, turned down
        void PlaceViewModel(Vector3 cameraPosition, float yaw, float pitch, float roll, WeaponData data, float ads)
        {
            if (ViewModel == null)
                return;
            Vector3 eye = Vector3.Lerp(data.ViewModelEye, data.AimEye, ads);
            Vector3 offset = Vector3.Lerp(data.ViewModelOffset, Vector3.Zero, ads);
            // (switching, or dragging a body: Phase 11.3)
            float lowered = MathF.Max(arsenal.Lowered, dragLower * dragLower * (3.0f - 2.0f * dragLower));
            lowered = lowered * lowered * (3.0f - 2.0f * lowered);
            offset.Y -= LoweredDrop * lowered;
            // (the roll about its own Z, the camera's forward: the camera rolls left about its back)
            Quaternion rotation = Quaternion.CreateFromYawPitchRoll((yaw + 180.0f) * MathF.PI / 180.0f, pitch * MathF.PI / 180.0f, -roll * MathF.PI / 180.0f);
            // (turned down about the model's X, the camera's side, while it is lowered)
            Quaternion tilt = Quaternion.CreateFromAxisAngle(Vector3.UnitX, LoweredTilt * lowered * MathF.PI / 180.0f);
            // Down the sights the sight line looks along the view (the front sight's tip on the crosshair): the model turned
            // by the little turn from the weapon's SightDirection to its forward, as far as the sights are up
            tilt *= Quaternion.Slerp(Quaternion.Identity, SightTurn(data), ads);
            Vector3 local = new Vector3(-offset.X, offset.Y, offset.Z);
            ViewModel.Rotation = rotation * tilt;
            ViewModel.Translation = cameraPosition + Vector3.Transform(local, rotation) - Vector3.Transform(eye, rotation * tilt);
        }

        // The turn of the arms' model that brings a weapon's sight line onto the model's forward (+Z: the view's)
        static Quaternion SightTurn(WeaponData data)
        {
            if (data.SightDirection.LengthSquared() < 1e-8f)
                return Quaternion.Identity;
            Vector3 from = Vector3.Normalize(data.SightDirection);
            Vector3 axis = Vector3.Cross(from, Vector3.UnitZ);
            float sine = axis.Length();
            if (sine < 1e-6f)
                return Quaternion.Identity;
            float angle = MathF.Atan2(sine, Vector3.Dot(from, Vector3.UnitZ));
            return Quaternion.CreateFromAxisAngle(axis / sine, angle);
        }

        void ShowViewModel(bool shown)
        {
            Show(viewModelArms, shown);
            foreach (var (_, view) in held.Values)
                Show(view?.GetComponent<Model>(), shown);
            foreach (var (_, view) in heldLeft.Values)
                Show(view?.GetComponent<Model>(), shown);
            ShowSuppressor();
        }

        // Phase 11.2: the suppressor as the gun it is on (shown, hidden from the main view), while a Suppressed weapon is out
        void ShowSuppressor()
        {
            PlayerWeapon? weapon = Weapon;
            bool on = weapon != null && weapon.Data.Suppressed && held.ContainsKey(weapon);
            var gun = on ? held[weapon!] : (null, null);
            Mirror(BodySuppressor, gun.Body);
            Mirror(ViewModelSuppressor, gun.View);

            static void Mirror(Entity? suppressor, Entity? gun)
            {
                if (suppressor?.GetComponent<Model>() is not Model model)
                    return;
                Model? of = gun?.GetComponent<Model>();
                bool visible = of != null && of.Visible;
                bool hidden = of != null && of.HiddenInMainView;
                if (model.Visible != visible)
                    model.Visible = visible;
                if (model.HiddenInMainView != hidden)
                    model.HiddenInMainView = hidden;
            }
        }

        // The hand that holds the weapon (Phase 2.5): the sniper rifle is in the left hand while the right works the bolt
        // (its LeftHand windows, by the bolt's or the reload's time): the left hand's models shown, placed for that clip,
        // the right hand's hidden; otherwise the other way round. The body's left model hidden from the main view with it
        void UpdateHand(PlayerWeapon? weapon)
        {
            if (weapon == null || !heldLeft.TryGetValue(weapon, out var left))
                return;
            WeaponData data = weapon.Data;
            WeaponData.LeftHold? hold = null;
            // The clip's own time when the arms play it (the pose shown: the weapon's clock runs in the fixed step, ahead of
            // the animation by up to a frame, more after a slow one; a crossfade into the clip still mixes the last pose),
            // else the weapon's clock
            float ClipTime(string state, float clock)
            {
                if (viewModelAnimator == null || string.IsNullOrEmpty(state) || viewModelAnimator.CurrentState != state)
                    return clock;
                return viewModelAnimator.IsInTransition ? -1.0f : viewModelAnimator.StateTime;
            }
            if (arsenal.IsSwitching)
                hold = null; // (put away or taken out in the right hand)
            else if (weapon.IsWorkingBolt && weapon.BoltSeconds >= 0.0f && data.LeftInBolt != null &&
                data.LeftInBolt.Holds(ClipTime(data.ViewBolt, weapon.BoltSeconds)))
                hold = data.LeftInBolt;
            else if (weapon.IsReloading && data.LeftInReload != null &&
                data.LeftInReload.Holds(ClipTime(data.ViewReload, weapon.ReloadProgress * data.ReloadSeconds)))
                hold = data.LeftInReload;
            if (hold != null && hold != leftPlaced)
            {
                foreach (Entity? e in new[] { left.Body, left.View })
                    if (e != null)
                    {
                        e.Translation = hold.Translation;
                        e.Rotation = hold.Rotation;
                    }
                leftPlaced = hold;
            }
            bool wanted = hold != null;
            if (wanted != inLeftHand)
            {
                inLeftHand = wanted;
                SetVisible(left, wanted);
                SetVisible(held[weapon], !wanted);
            }
            if (body != null && left.Body?.GetComponent<Model>() is Model leftModel && leftModel.HiddenInMainView != body.HiddenInMainView)
                leftModel.HiddenInMainView = body.HiddenInMainView;
        }

        /// <summary>Health and armor points now (Phase 3.1), and their most.</summary>
        public float Health => health.Health;
        public float Armor => health.Armor;
        public PlayerHealth Vitals => health;

        /// <summary>Dead: lying, the death camera's view, until a respawn. Since how long, and whether Fire starts again now.</summary>
        public bool IsDead => health.IsDead;
        public float DeadSeconds => IsDead ? deadSeconds : 0.0f;
        public bool CanRespawn => IsDead && deadSeconds >= RespawnDelay && !DeathCamHoldsRespawn;

        /// <summary>Deaths and respawns so far, and the checkpoint the next respawn is at (null: where it started). A test reads them.</summary>
        public int Deaths { get; private set; }
        public int Respawns { get; private set; }
        public Checkpoint? LastCheckpoint { get; private set; }

        /// <summary>The guns' shots fired, and those that hit a guard (Phase 7.1: the mission's accuracy; not the knife).</summary>
        public int ShotsFired { get; private set; }
        public int ShotsHit { get; private set; }

        /// <summary>The HUD's red at the screen's edges after a hit: 1 at the hit, 0 gone (stronger the more it took).</summary>
        public float HurtFlash => hurtFlash;

        /// <summary>The HUD's message (a pickup's "+25 HEALTH", "CHECKPOINT"), and how much of it still shows (1 to 0).</summary>
        public string Message { get; private set; } = "";
        public float MessageShown => Math.Clamp(messageLeft / 0.6f, 0.0f, 1.0f);

        /// <summary>
        /// Phase 3.2: where the recent hits came from, for the HUD's arcs round the crosshair (at most MaxHitDirections, the
        /// oldest replaced): the point it came from (the source's place while it exists, so the arc follows it), how much
        /// of the arc still shows (1 to 0) and how strong it was.
        /// </summary>
        public IReadOnlyList<HitDirection> HitDirections => hitDirections;

        /// <summary>Seconds a hit's direction shows (fading over the last part), and how many show at once.</summary>
        public float HitDirectionSeconds = 1.6f;
        public const int MaxHitDirections = 4;

        /// <summary>Phase 4.1: what Use would use now (the door looked at within reach; null nothing), for the HUD's prompt.</summary>
        public IUsable? UseTarget { get; private set; }

        /// <summary>Use held in the last fixed step (Phase 7.2: a Station's work goes on while it is).</summary>
        public bool UseHeld { get; private set; }

        /// <summary>The look's yaw now (degrees: 0 along -Z, positive turning left), the command's or the input's.</summary>
        public float LookYaw => CommandSource != null ? lastCommand.Yaw : input.Yaw;

        /// <summary>The weapon is held in the left hand now (the sniper's bolt, a test reads it).</summary>
        public bool InLeftHand => inLeftHand;

        static void Show(Model? model, bool shown)
        {
            if (model != null && model.HiddenInMainView == shown)
                model.HiddenInMainView = !shown;
        }

        /// <summary>
        /// Phase 4.2: onto a ladder (its Use): the weapon put away (a reload or the scope stopped, its models hidden), the
        /// glide to the ladder's foot or, near its top, to the landing to back onto it; the body and the arms play the
        /// climb from where it gets on.
        /// </summary>
        public void Climb(Ladder ladder)
        {
            if (IsDead || climb.IsClimbing)
                return;
            arsenal.Current?.Holster();
            foreach (var pair in held.Values)
                SetVisible(pair, false);
            foreach (var pair in heldLeft.Values)
                SetVisible(pair, false);
            inLeftHand = false;
            climb.Start(ladder, WorldPosition, body?.Heading ?? 0.0f);
            // Getting on from the landing: the view turns with the body, round to the wall and down to the hands
            lookTurning = climb.FromTop && CommandSource == null;
            lookFromYaw = input.Yaw;
            lookFromPitch = input.Pitch;
            var (state, time) = climb.Clip;
            body?.StartClimb(state, time, climb.Heading, climb.MountSeconds);
            if (viewModelAnimator != null)
            {
                viewModelAnimator.SetFloat("ClimbTime", time);
                viewModelAnimator.Play(state, climb.MountSeconds);
            }
            climbStepIndex = Ladder.StepIndex(time);
            Log.Info($"{Name}: on {ladder.Name} at its {(climb.FromTop ? "top" : "foot")}");
        }

        // Off the ladder (from the fixed step): at the top on the landing, at the foot, or let go; the weapon out again
        void OnClimbEnded(ClimbEnd end, Vector3 velocity)
        {
            climbEnded = true;
            climbEndVelocity = velocity;
            // (Climb_Top ends in Idle's first frame: a short fade)
            body?.EndClimb(end == ClimbEnd.Top ? 0.1f : 0.25f);
            if (arsenal.Current != null)
                ShowWeapon(arsenal.Current);
            Log.Info($"{Name}: off the ladder ({end})");
        }

        // On a ladder, each frame: the look turns freely, the body and the arms show the climb at its time, the eyes at the
        // head (eased there over the glide onto it); in first person the arms are where the body is, drawn with the
        // world's field of view, so their hands are on the rungs the world shows
        void UpdateClimbView(float dt)
        {
            sinceStep += dt;
            hitMarker = MathF.Max(0.0f, hitMarker - dt);
            if (CommandSource == null)
                input.UpdateLook(dt);
            if (lookTurning && climb.Ladder != null)
            {
                // (the camera's yaw is the body's heading turned round: 0 looks along -Z, the body's 0 faces +Z)
                float t = climb.TurnBlend;
                t = t * t * (3.0f - 2.0f * t);
                float toYaw = climb.Ladder.ClimbHeading + 180.0f;
                input.SetLook(lookFromYaw + PlayerBody.DeltaAngle(lookFromYaw, toYaw) * t, lookFromPitch + (ClimbDownPitch - lookFromPitch) * t);
                if (climb.TurnBlend >= 1.0f)
                    lookTurning = false;
            }
            float yaw = CommandSource != null ? lastCommand.Yaw : input.Yaw;
            float pitch = CommandSource != null ? lastCommand.Pitch : input.Pitch;
            var (state, time) = climb.Clip;
            ClimbPosePosition = climb.Position;
            float heading = climb.Heading;
            body?.UpdateClimb(state, time, heading);
            if (viewModelAnimator != null)
            {
                viewModelAnimator.SetFloat("ClimbTime", time);
                if (viewModelAnimator.CurrentState != state)
                    viewModelAnimator.Play(state, 0.0f);
            }

            eyeOffset += (0.0f - eyeOffset) * MathF.Min(1.0f, 14.0f * dt);
            Vector3 standing = WorldPosition + new Vector3(0.0f, EyeHeight - eyeOffset, 0.0f);
            Vector3 eyes = standing;
            if (bodyAnimator != null)
            {
                Vector3 head = bodyAnimator.GetBoneTransform("Head").Translation;
                if (head != Vector3.Zero)
                {
                    float radians = heading * MathF.PI / 180.0f;
                    Vector3 facing = new Vector3(MathF.Sin(radians), 0.0f, MathF.Cos(radians));
                    Vector3 atHead = head + facing * ClimbEyeForward + Vector3.UnitY * ClimbEyeUp;
                    // The eyes over the shoulders, never ahead of them (the user, 2026-11-29: at the head's place, leaning
                    // in and in the hop's crouch, the eyes went out in front of the first-person arms, their cut ends in
                    // view): the head's height, the shoulders' middle across and in and out
                    Vector3 shoulderL = bodyAnimator.GetBoneTransform("upperarm_l").Translation;
                    Vector3 shoulderR = bodyAnimator.GetBoneTransform("upperarm_r").Translation;
                    if (shoulderL != Vector3.Zero && shoulderR != Vector3.Zero)
                    {
                        Vector3 shoulders = (shoulderL + shoulderR) * 0.5f;
                        atHead = new Vector3(shoulders.X, MathF.Max(atHead.Y, shoulders.Y + ClimbEyeOverShoulders), shoulders.Z);
                    }
                    if (view.Mode != ViewMode.FirstPerson)
                    {
                        // Third person: the camera's pivot goes up and down with the head, sideways only a little of the
                        // body's sway (the user, 2026-11-29: ClimbCameraSway): from the climb's straight line
                        Vector3 right = new Vector3(facing.Z, 0.0f, -facing.X);
                        Vector3 line = WorldPosition + Vector3.Dot(atHead - WorldPosition, facing) * facing;
                        line.Y = atHead.Y;
                        atHead = line + right * (Vector3.Dot(atHead - WorldPosition, right) * ClimbCameraSway);
                    }
                    eyes = Vector3.Lerp(standing, atHead, climb.MountBlend);
                }
            }
            Vector3 cameraPosition = view.Update(dt, eyes, yaw, pitch, this);
            lastEyes = eyes;
            lastCamera = cameraPosition;
            PlaceFlashlight(eyes, yaw, pitch);
            UseTarget = null;
            DragTarget = null;
            input.UseOrDrag = false;
            ScopeShown = false;
            ScopeDarkness = 0.0f;
            aimBlend = 0.0f;
            if (body != null)
                body.HiddenInMainView = view.HidesBody;
            bool atEyes = Vector3.DistanceSquared(cameraPosition, eyes) < 0.0001f;
            bool firstPerson = (view.Mode == ViewMode.FirstPerson || view.AtEyes) && atEyes;
            if (Camera != null)
            {
                Camera.Translation = cameraPosition;
                Camera.EulerAngles = new Vector3(pitch, yaw, 0.0f);
            }
            if (camera != null && (MathF.Abs(camera.FieldOfView - baseFieldOfView) > 0.01f || MathF.Abs(camera.ViewModelFieldOfView - baseFieldOfView) > 0.01f))
            {
                camera.FieldOfView = baseFieldOfView;
                camera.ViewModelFieldOfView = baseFieldOfView;
            }
            // (the arms only while the hands hold the ladder: in the step out, once they let go, they would hang under the eyes)
            bool handsOn = state == "ClimbTop" ? time < ClimbTopHandsOff : state != "ClimbOn" || time > ClimbOnHandsOn;
            ShowViewModel(firstPerson && handsOn);
            if (firstPerson && handsOn && ViewModel != null && Body != null &&
                Matrix4x4.Decompose(Body.WorldTransform, out _, out Quaternion rotation, out Vector3 at))
            {
                ViewModel.Rotation = rotation;
                ViewModel.Translation = at;
            }
            ShowShots(false);

            // A foot stepping up (and the hands with it): the swoosh as each move starts, up or down
            int index = state == "Climb" ? Ladder.StepIndex(time) : climbStepIndex;
            if (index != climbStepIndex && climb.Phase == ClimbPhase.Climbing && !climb.Hopping)
            {
                climbStepIndex = index;
                Audio.PlayOneShot(string.Format(LadderStepSound, 1 + random.Next(Math.Max(1, LadderStepVariants))), WorldPosition, LadderStepVolume, AudioBus.Effects,
                    0.95f + 0.1f * (float)random.NextDouble());
            }
        }

        /// <summary>On a ladder, the eyes this far ahead of the head's bone and over it (meters): where the face's eyes are.</summary>
        public float ClimbEyeForward = 0.10f, ClimbEyeUp = 0.07f;

        /// <summary>Getting on a ladder from its landing: the view's pitch the turn ends at (degrees down: the hands on the ladder).</summary>
        public float ClimbDownPitch = 35.0f;

        bool lookTurning;              // getting on from the landing: the view turning round with the body (Climb)
        float lookFromYaw, lookFromPitch;

        /// <summary>On a ladder, the eyes at least this far over the shoulders' joints (meters), right over their middle.</summary>
        public float ClimbEyeOverShoulders = 0.24f;

        /// <summary>Climb_Top's time (0 to 1) from which the hands let go of the rails (the step out): the first-person arms hidden.</summary>
        public float ClimbTopHandsOff = 0.72f;

        /// <summary>Climb_On's time (0 to 1) from which a hand holds a rung (getting on at the foot): the first-person arms shown.</summary>
        public float ClimbOnHandsOn = 0.3f;

        /// <summary>On a ladder in third person: how much of the head's sideways sway the camera follows (0 none, 1 all).</summary>
        public float ClimbCameraSway = 0.2f;

        /// <summary>
        /// Shakes the view (Phase 10.2: a far explosion's rumble): degrees down, to the left and rolled to the left at its
        /// peak, and meters down; as the hits' shake, Settings' Camera shake times it.
        /// </summary>
        public void ShakeView(float down, float left, float roll, float drop = 0.0f) => shake.Push(down, left, roll, drop);

        void OnLanded(float speed, float damage)
        {
            PlaySound(LandSound, Math.Clamp(speed / 12.0f, 0.15f, 1.0f));
            Noise.Make(WorldPosition, Math.Clamp(speed / 12.0f, 0.15f, 1.0f) * StepNoisePerVolume, this, NoiseKind.Step);
            body?.OnLanded(speed);
            // (Phase 8.3: a dip, from a small step down's 3 m/s on)
            float hard = Math.Clamp((speed - 3.0f) / 7.0f, 0.0f, 1.5f);
            shake.Push(ShakeLandPitch * hard, 0.0f, 0.0f, ShakeLandDrop * hard);
            stepDistance = 0.0f;
            if (damage > 0.0f)
                Damage.Apply(this, new DamageInfo { Amount = damage, Point = WorldPosition, Direction = -Vector3.UnitY, Kind = "Fall" });
        }

        public void TakeDamage(in DamageInfo damage) => health.TakeDamage(damage);

        // A hit taken (Phase 3.1): the screen's edges red for a moment (more for more), a grunt (not one per tick of a
        // hazard), the log
        void OnHurt(DamageInfo damage, float healthLost, float armorLost)
        {
            float taken = healthLost + armorLost;
            hurtFlash = MathF.Max(hurtFlash, Math.Clamp(0.35f + taken / 40.0f, 0.0f, 1.0f));
            AddHitDirection(damage, taken);
            if (!health.IsDead)
                ShakeFromHit(damage, taken);
            if (!health.IsDead && sinceHurtSound >= HurtSoundEvery)
            {
                sinceHurtSound = 0.0f;
                Audio.PlayOneShot(HurtSound, WorldPosition, HurtVolume, AudioBus.Effects, 0.94f + 0.12f * (float)random.NextDouble());
            }
            Log.Info($"{Name}: {damage.Amount:0.#} damage ({damage.Kind}): {healthLost:0.#} health, {armorLost:0.#} armor; {health.Health:0.#} health, {health.Armor:0.#} armor left");
        }

        // Phase 8.3: the view thrown the way the hit went (from the right: rolled and turned to the left; from the front: back,
        // up), the body flinching with it. A hit from no side (the electric floor) jolts it, a fall is the landing's
        void ShakeFromHit(in DamageInfo damage, float taken)
        {
            float hard = Math.Clamp(taken / MathF.Max(1.0f, ShakeFullDamage), 0.3f, 1.0f);
            float yaw = LookYaw * MathF.PI / 180.0f;
            if (HitReaction.Side(damage, new Vector3(-MathF.Sin(yaw), 0.0f, -MathF.Cos(yaw)), out Vector2 from))
            {
                shake.Push(-ShakeHitPitch * from.Y * hard, ShakeHitYaw * from.X * hard, ShakeHitRoll * from.X * hard);
                LastFlinch = body?.Flinch(damage, 0.6f + 0.4f * hard) ?? "";
            }
            else if (damage.Kind != "Fall")
            {
                shake.Push(0.5f * ShakeHitPitch * hard, 0.0f, 0.4f * ShakeHitRoll * hard * (random.Next(2) == 0 ? 1.0f : -1.0f));
            }
        }

        // The last of the health gone: the body falls (in both views: the death camera looks at it), the weapon's put away
        // and its models hidden (dropping it is for later), the sights and the scope down
        void OnDied(DamageInfo damage)
        {
            StopDrag("dead");
            Deaths++;
            deadSeconds = 0.0f;
            deathYaw = CommandSource != null ? lastCommand.Yaw : input.Yaw;
            if (climb.IsClimbing)
            {
                // (off the ladder: the body falls from it)
                climb.Cancel();
                motor.EndClimb(Vector3.Zero);
            }
            arsenal.Current?.Holster();
            foreach (var pair in held.Values)
                SetVisible(pair, false);
            foreach (var pair in heldLeft.Values)
                SetVisible(pair, false);
            inLeftHand = false;
            shake.Clear();
            body?.Die();
            ShowViewModel(false);
            aimBlend = scopeBlend = 0.0f;
            ScopeShown = false;
            ScopeDarkness = 0.0f;
            shownZoom = 1.0f;
            view.AtEyes = false;
            input.WheelZooms = false;
            input.LookScale = 1.0f;
            shotsToShow.Clear();
            if (camera != null)
            {
                camera.FieldOfView = baseFieldOfView;
                camera.ViewModelFieldOfView = baseViewModelFieldOfView;
            }
            Audio.PlayOneShot(DeathSound, WorldPosition, HurtVolume);
            StartDeathCam(damage); // (a guard's shot: PlayerDeathCam.cs)
            string from = damage.Source != null && damage.Source.Exists ? $" by {damage.Source.Name}" : "";
            Log.Info($"{Name}: dead ({damage.Kind}{from}); Fire starts again in {RespawnDelay:0.#} s at {(LastCheckpoint != null ? LastCheckpoint.Name : "the start")}");
        }

        // Dead, each frame: the camera above the body looking down at its chest, rising and turning slowly round it, kept out
        // of walls as the third person's is
        void UpdateDeathView(float dt)
        {
            if (body != null)
                body.HiddenInMainView = false;
            ShowViewModel(false);
            hitMarker = MathF.Max(0.0f, hitMarker - dt);
            Vector3 pivot = WorldPosition + new Vector3(0.0f, 0.3f, 0.0f);
            if (bodyAnimator != null)
            {
                Vector3 chest = bodyAnimator.GetBoneTransform("spine_03").Translation;
                if (chest != Vector3.Zero)
                    pivot = chest;
            }
            float t = Math.Clamp(deadSeconds / 2.5f, 0.0f, 1.0f);
            t = t * t * (3.0f - 2.0f * t);
            float yaw = deathYaw + DeathCameraTurn * deadSeconds;
            float pitch = DeathCameraPitch;
            float yawRadians = yaw * MathF.PI / 180.0f, pitchRadians = pitch * MathF.PI / 180.0f;
            Vector3 look = new Vector3(-MathF.Sin(yawRadians) * MathF.Cos(pitchRadians), -MathF.Sin(pitchRadians), -MathF.Cos(yawRadians) * MathF.Cos(pitchRadians));
            float distance = DeathCameraDistance + (DeathCameraRise - DeathCameraDistance) * t;
            if (Physics.SphereCast(pivot, viewSettings.Radius, -look, distance, out RaycastHit hit, PhysicsLayers.Solid, this))
                distance = MathF.Max(0.3f, hit.Distance - 0.05f);
            Vector3 position = pivot - look * distance;
            ApplyDeathCam(ref position, ref pitch, ref yaw, pivot); // (killed by a guard: turned to him)
            lastCamera = position;
            if (Camera != null)
            {
                Camera.Translation = position;
                Camera.EulerAngles = new Vector3(pitch, yaw, 0.0f);
            }
        }

        /// <summary>
        /// Starts again (Phase 3.1; Fire or Jump once dead RespawnDelay seconds, or a test): at the last checkpoint (or
        /// where it started) facing its way, full health and StartArmor, every weapon as at the start with the first one out.
        /// </summary>
        public void Respawn()
        {
            StopDrag("started again");
            EndDeathCam(keepKiller: false);
            health.Reset(StartArmor);
            foreach (PlayerWeapon weapon in arsenal.Weapons)
                weapon.Restock();
            // (the first weapon named is out, as at the start)
            string[] names = WeaponNames.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
            int first = names.Length > 0 ? IndexOfName(names[0]) : -1;
            arsenal.Choose(Math.Max(0, first));
            Teleport(spawnFeet, spawnYaw, 0.0f);
            body?.Revive(spawnYaw + 180.0f);
            if (arsenal.Current != null)
            {
                foreach (var (weapon, pair) in held)
                    SetVisible(pair, weapon == arsenal.Current);
                ShowWeapon(arsenal.Current, quiet: true);
            }
            deadSeconds = 0.0f;
            hurtFlash = 0.0f;
            shake.Clear();
            hitDirections.Clear();
            hitMarker = 0.0f;
            eyeOffset = 0.0f;
            Respawns++;
            Log.Info($"{Name}: started again at {(LastCheckpoint != null ? LastCheckpoint.Name : "the start")} ({Fmt(spawnFeet)})");
        }

        int IndexOfName(string name)
        {
            for (int i = 0; i < arsenal.Weapons.Count; i++)
                if (string.Equals(arsenal.Weapons[i].Data.Name, name, StringComparison.OrdinalIgnoreCase))
                    return i;
            return -1;
        }

        /// <summary>
        /// Puts the player's feet here (the character follows at the next physics step), looking this way (degrees: yaw 0
        /// along -Z, pitch positive down); the view and the steps start from there.
        /// </summary>
        public void Teleport(Vector3 feet, float yaw, float pitch)
        {
            StopDrag("put elsewhere");
            if (climb.IsClimbing)
            {
                climb.Cancel();
                motor.EndClimb(Vector3.Zero);
                body?.EndClimb(0.0f);
            }
            Translation = feet;
            input.SetLook(yaw, pitch);
            lastCommand = new PlayerCommand { Yaw = yaw, Pitch = pitch };
            lastFeet = feet;
            lastEyes = lastCamera = feet + new Vector3(0.0f, EyeHeight, 0.0f);
            stepDistance = 0.0f;
        }

        /// <summary>The respawn from now on (a Checkpoint the player passed): its feet and its facing (Y rotation).</summary>
        public void SetCheckpoint(Checkpoint point)
        {
            if (IsDead || point == LastCheckpoint)
                return;
            LastCheckpoint = point;
            spawnFeet = point.WorldPosition;
            spawnYaw = point.EulerAngles.Y;
            if (point.Message.Length > 0)
                ShowMessage(point.Message);
            Log.Info($"{Name}: checkpoint {point.Name} ({Fmt(spawnFeet)})");
        }

        /// <summary>
        /// A pickup reached (from its fixed step): what it gives taken, if anything (false: nothing to take, the pickup
        /// stays): health and armor up to their most, ammo Amount magazines for each gun up to its most spare.
        /// </summary>
        public bool TryPickUp(Pickup pickup)
        {
            if (IsDead)
                return false;
            string text;
            switch (pickup.Kind)
            {
                case PickupKind.Health:
                {
                    float added = health.Heal(pickup.Amount);
                    if (added <= 0.0f)
                        return false;
                    text = $"+{added:0} {pickup.DisplayName}";
                    break;
                }
                case PickupKind.Armor:
                {
                    float added = health.AddArmor(pickup.Amount);
                    if (added <= 0.0f)
                        return false;
                    text = $"+{added:0} {pickup.DisplayName}";
                    break;
                }
                case PickupKind.Item:
                    text = pickup.DisplayName; // (always taken: a mission's item)
                    break;
                default:
                {
                    int total = 0;
                    foreach (PlayerWeapon weapon in arsenal.Weapons)
                        total += weapon.AddReserve((int)MathF.Round(pickup.Amount * weapon.Data.Magazine));
                    if (total <= 0)
                        return false;
                    text = $"+{pickup.DisplayName}";
                    break;
                }
            }
            ShowMessage(text);
            Log.Info($"{Name}: picked up {pickup.Name} ({text}): {health.Health:0} health, {health.Armor:0} armor");
            return true;
        }

        // A hit with a way it came along the ground (a shot; not a fall, nor a floor's current from below) shows from where:
        // the source's place (an arc already showing for it is renewed), else back along its direction from where it hit
        void AddHitDirection(in DamageInfo damage, float taken)
        {
            Vector3 along = new Vector3(damage.Direction.X, 0.0f, damage.Direction.Z);
            if (along.Length() < 0.3f * MathF.Max(1e-4f, damage.Direction.Length()))
                return;
            Entity? source = damage.Source != null && damage.Source.Exists && damage.Source != this ? damage.Source : null;
            Vector3 from = source?.WorldPosition ?? damage.Point - Vector3.Normalize(along) * 10.0f;
            float strength = Math.Clamp(0.4f + taken / 30.0f, 0.4f, 1.0f);
            int index = source != null ? hitDirections.FindIndex(h => h.Source == source) : -1;
            if (index < 0 && hitDirections.Count >= MaxHitDirections)
            {
                index = 0; // (the oldest: they're added at the end)
                for (int i = 1; i < hitDirections.Count; i++)
                    if (hitDirections[i].Left < hitDirections[index].Left)
                        index = i;
            }
            HitDirection hit = new HitDirection { Source = source, From = from, Left = 1.0f, Strength = strength };
            if (index >= 0)
                hitDirections[index] = hit with { Strength = MathF.Max(strength, hitDirections[index].Strength * hitDirections[index].Left) };
            else
                hitDirections.Add(hit);
        }

        void AgeHitDirections(float dt)
        {
            for (int i = hitDirections.Count - 1; i >= 0; i--)
            {
                HitDirection h = hitDirections[i];
                h.Left -= dt / MathF.Max(0.05f, HitDirectionSeconds);
                if (h.Source != null && h.Source.Exists)
                    h.From = h.Source.WorldPosition;
                if (h.Left <= 0.0f || IsDead)
                    hitDirections.RemoveAt(i);
                else
                    hitDirections[i] = h;
            }
        }

        /// <summary>The HUD's message above health (a pickup's, a checkpoint's, an objective's) for 2 s.</summary>
        public void ShowMessage(string text)
        {
            Message = text;
            messageLeft = 2.0f;
        }

        static string Fmt(Vector3 v) => $"{v.X:0.00}, {v.Y:0.00}, {v.Z:0.00}";

        void PlayFootstep(float volume)
        {
            if (FootstepVariants <= 0 || string.IsNullOrEmpty(FootstepSound))
                return;
            int variant = random.Next(1, FootstepVariants + 1);
            if (variant == lastVariant && FootstepVariants > 1)
                variant = variant % FootstepVariants + 1; // not the same twice in a row
            lastVariant = variant;
            Audio.PlayOneShot(string.Format(FootstepSound, variant), WorldPosition, volume, AudioBus.Effects, 0.95f + 0.1f * (float)random.NextDouble());
            Noise.Make(WorldPosition, volume * StepNoisePerVolume, this, NoiseKind.Step);
        }

        // The reload's sounds at their moments in the clip (its cues: the magazine out, then a new one in; the sniper's
        // bolt open, the rounds in, the bolt shut)
        void ReloadSounds()
        {
            PlayerWeapon? weapon = Weapon;
            if (weapon == null || !weapon.IsReloading)
                return;
            float seconds = weapon.ReloadProgress * weapon.Data.ReloadSeconds;
            var cues = weapon.Data.ReloadCues;
            while (reloadSounds < cues.Count && seconds >= cues[reloadSounds].At)
            {
                PlaySound(cues[reloadSounds].Sound, cues[reloadSounds].Volume);
                reloadSounds++;
            }
        }

        // The bolt's sounds at their moments (open, shut) while it is worked
        void BoltSounds()
        {
            PlayerWeapon? weapon = Weapon;
            if (weapon == null || !weapon.IsWorkingBolt)
                return;
            float seconds = weapon.BoltSeconds;
            var cues = weapon.Data.BoltCues;
            while (boltSounds < cues.Count && seconds >= 0.0f && seconds >= cues[boltSounds].At)
            {
                PlaySound(cues[boltSounds].Sound, cues[boltSounds].Volume);
                boltSounds++;
            }
        }

        // The scope (Phase 2.5): coming up while the weapon is scoped (its ScopeSeconds), down at once (halfway: the
        // overlay goes, the view model comes back down); the zoom shown eased to the wanted one (in proportion: as fast
        // from 4x to 10x as from 2x to 5x); the camera at the eyes meanwhile, the wheel zooms, the look turns slower
        void UpdateScope(PlayerWeapon? weapon, float dt)
        {
            bool scope = weapon != null && weapon.Data.HasScope;
            bool scoped = scope && weapon!.IsAiming && !arsenal.IsSwitching;
            float seconds = scope ? MathF.Max(0.01f, weapon!.Data.ScopeSeconds) : 0.25f;
            if (scoped)
                scopeBlend = MathF.Min(1.0f, scopeBlend + dt / seconds);
            else
                scopeBlend = MathF.Max(0.0f, MathF.Min(scopeBlend, 0.49f) - dt / seconds);
            float wanted = scoped ? MathF.Max(1.0f, weapon!.Zoom) : 1.0f;
            shownZoom = ScopeShown && scopeBlend < 1.0f ? wanted // (coming up: the darkening hides the jump)
                : MathF.Exp(MathF.Log(shownZoom) + (MathF.Log(wanted) - MathF.Log(shownZoom)) * MathF.Min(1.0f, 12.0f * dt));
            view.AtEyes = scope && (scoped || scopeBlend > 0.0f);
            input.WheelZooms = scope && weapon!.Zoom > 0.0f;
            input.NeedsReload = weapon != null && weapon.NeedsReload;
            input.LookScale = ScopeShown ? MathF.Tan(ZoomedFieldOfView(shownZoom) * MathF.PI / 360.0f) /
                MathF.Tan(baseFieldOfView * MathF.PI / 360.0f) * GameOptions.ScopeSensitivity : 1.0f;
        }

        // The field of view zoom times as narrow as the normal one (as a lens: the tangent of half of it)
        float ZoomedFieldOfView(float zoom) =>
            2.0f * MathF.Atan(MathF.Tan(baseFieldOfView * MathF.PI / 360.0f) / MathF.Max(1.0f, zoom)) * 180.0f / MathF.PI;

        void PlaySound(string clip, float volume)
        {
            if (!string.IsNullOrEmpty(clip))
                Audio.PlayOneShot(clip, WorldPosition, volume);
        }
    }
}
