using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>What a station does when its work is done.</summary>
    public enum StationEffect
    {
        /// <summary>Nothing more (its objective done: the data downloaded).</summary>
        None,
        /// <summary>
        /// The base's power off (the generator sabotaged): indoors, under a roof, the guards see the player slower
        /// (Station.DarkSightScale).
        /// </summary>
        PowerOff,
    }

    /// <summary>
    /// A thing the player works at by holding Use, Seconds in all (docs/games/Shooter_Plan.html, Phase 7.2: the server
    /// room's terminal, "download the data", 10 s; the generator's panel, "sabotage it", optional): looking at it within
    /// Reach with Use held, the work goes on, the HUD's prompt counting ("DOWNLOADING 40 %"); let go or looked away, it
    /// waits where it was, and goes on from there. Done, its Objective (Kind Manual) is complete, the HUD's message says
    /// so, and its Effect happens. Done stays done (a checkpoint's return keeps it, as the objectives).
    /// </summary>
    public class Station : Entity, IUsable
    {
        /// <summary>The HUD's word before the work starts ("DOWNLOAD DATA") and while it goes ("DOWNLOADING").</summary>
        public string Action = "USE";
        public string Working = "WORKING";

        /// <summary>The HUD's message when it is done ("DATA DOWNLOADED").</summary>
        public string DoneMessage = "DONE";

        /// <summary>Seconds of Use held in all.</summary>
        public float Seconds = 10.0f;

        public float Reach = 1.8f;

        /// <summary>Its objective (Kind Manual): complete when the work is done.</summary>
        public Entity? Objective;

        public StationEffect Effect = StationEffect.None;

        /// <summary>Heard while the work goes on (a loop: started and stopped), and when it is done.</summary>
        public string DoneSound = "Assets/Audio/Pickup_Ammo.wav";

        /// <summary>
        /// Phase 7.2.2 (the user sabotaged the generator and "saw nothing"): what it runs (an entity with a looped
        /// AudioSource: the generator's hum), stopped when the work is done; its lever (a model, turned LeverTurn degrees
        /// about its Z in LeverSeconds); how many of the nearest guards come to check (Guard.SendToCheck).
        /// </summary>
        public Entity? Hum;
        public Entity? Lever;
        public float LeverTurn = 180.0f, LeverSeconds = 0.35f;
        public int CheckGuards = 0;

        /// <summary>Phase 10.2: the charge it plants (a Charge, hidden until the work is done: then armed).</summary>
        public Entity? Charge;

        /// <summary>The power is off (a PowerOff station done): the guards indoors see slower.</summary>
        public static bool PowerOff { get; private set; }

        /// <summary>How much slower the guards see the player indoors with the power off.</summary>
        public const float DarkSightScale = 0.5f;

        /// <summary>Done so far, 0 to 1 (a test reads it).</summary>
        public float Progress => Seconds > 0.0f ? Math.Clamp(worked / Seconds, 0.0f, 1.0f) : 1.0f;
        public bool IsDone { get; private set; }

        float worked;
        bool working;
        float leverTime = -1.0f;
        Vector3 leverFrom;
        Objective? objective;
        Player? player;
        AudioSource? loop;

        static double indoorsAt = -1.0;
        static bool indoors;

        protected override void OnCreate()
        {
            PowerOff = false; // (the scripts' statics outlive a Play in the editor)
            objective = Objective as Objective;
            if (Objective != null && objective == null)
                Log.Warn($"{Name}: its Objective has no Objective script");
            loop = GetComponent<AudioSource>();
            Usables.Add(this);
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (IsDone)
                return;
            // (the player's look of the last frame: UseTarget; Use held in this step's command)
            player ??= Scene.FindEntityByName("Player") as Player;
            bool now = player != null && player.Exists && !player.IsDead && player.UseHeld && ReferenceEquals(player.UseTarget, this);
            if (now != working)
            {
                working = now;
                if (loop != null)
                {
                    if (working) loop.Play();
                    else loop.Stop();
                }
            }
            if (!working)
                return;
            worked += dt;
            if (worked < Seconds)
                return;
            IsDone = true;
            working = false;
            loop?.Stop();
            Log.Info($"{Name}: done ({Effect})");
            if (!string.IsNullOrEmpty(DoneSound))
                Audio.PlayOneShot(DoneSound, WorldPosition, 0.7f);
            player?.ShowMessage(DoneMessage);
            objective?.Complete();
            if (Effect == StationEffect.PowerOff)
                PowerOff = true;
            Hum?.GetComponent<AudioSource>()?.Stop();
            if (Lever != null)
            {
                leverFrom = Lever.EulerAngles;
                leverTime = 0.0f;
            }
            if (CheckGuards > 0)
                Guard.SendToCheck(WorldPosition, CheckGuards);
            (Charge as Charge)?.Arm();
        }

        // The lever thrown (eased out: it snaps over, then settles)
        protected override void OnUpdate(float dt)
        {
            if (Lever == null || leverTime < 0.0f)
                return;
            leverTime += dt;
            float t = Math.Clamp(leverTime / MathF.Max(0.01f, LeverSeconds), 0.0f, 1.0f);
            float eased = 1.0f - (1.0f - t) * (1.0f - t);
            Lever.EulerAngles = leverFrom + new Vector3(0.0f, 0.0f, LeverTurn * eased);
            if (t >= 1.0f)
                leverTime = -1.0f;
        }

        public Vector3 UsePoint(Vector3 eyes) => WorldPosition;
        public float UseReach => Reach;
        public string UseText => IsDone ? "" : working ? $"{Working} {Progress * 100.0f:0} %" :
            worked > 0.0f ? $"HOLD: {Action} ({Progress * 100.0f:0} %)" : $"HOLD: {Action}";
        public bool CanUse => !IsDone;
        public void Use(Player player) { } // (held, not pressed: OnFixedUpdate)

        /// <summary>
        /// The guards' sight on the player at this place: slower indoors (a roof over it) with the power off. Once a step
        /// (the guards ask many times).
        /// </summary>
        public static float SightScale(Vector3 feet)
        {
            if (!PowerOff)
                return 1.0f;
            if (indoorsAt != Time.GameTime)
            {
                indoorsAt = Time.GameTime;
                indoors = Physics.Raycast(feet + new Vector3(0.0f, 2.0f, 0.0f), Vector3.UnitY, 30.0f, out _, PhysicsLayers.Static);
            }
            return indoors ? DarkSightScale : 1.0f;
        }
    }
}
