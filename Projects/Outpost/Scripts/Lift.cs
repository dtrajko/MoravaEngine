using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A lift's platform (docs/games/Shooter_Plan.html, Phase 4.2: the user, 2026-11-29, a lift instead of the ladder's
    /// climb), made by the level builder from a building's Lifts (Tools/LevelBuilder): an open platform on a wall's
    /// outside, in a frame of guide posts, from the ground (its start) to the roof, Height over it. A Kinematic body: it
    /// carries whoever stands on it (and its railings, its children, go with it). Use on its control panel sends it to the
    /// other end ("E  LIFT UP" / "E  LIFT DOWN"); a call panel at either end (LiftCall) brings it there. It speeds up,
    /// runs at Speed, slows to a stop at the end; its motor sounds while it moves (its AudioSource), a clunk as it starts
    /// and stops. Its Nav Link (Link: Ladder, both ways) takes the guards' paths up and down.
    /// </summary>
    public class Lift : Entity, IUsable, IStandOnUsable
    {
        /// <summary>Meters it travels: from its slab resting on the ground to its top over the roof (the level builder: the roof's height less the slab's).</summary>
        public float Height = 6.0f;

        /// <summary>Its Nav Link: the guards' way up and down.</summary>
        public Entity? Link;

        /// <summary>Meters per second at full speed, and seconds to reach it (and to stop from it).</summary>
        public float Speed = 1.2f, RampSeconds = 0.8f;

        /// <summary>Meters from the eyes to its control panel it can be used from.</summary>
        public float Reach = 1.6f;

        public string StartSound = "Assets/Audio/Lift_Start.wav", StopSound = "Assets/Audio/Lift_Stop.wav";

        /// <summary>The control panel on its right railing, in the platform's space (Tools/LevelBuilder: lift_platform_model).</summary>
        public static readonly Vector3 PanelLocal = new(-0.62f, 1.0f, 1.05f);

        float baseY, height, velocity;
        int target;
        bool moving;
        AudioSource? motor;

        /// <summary>It is on its way to the other end.</summary>
        public bool Moving => moving;

        /// <summary>The end it is at (or last left): 0 the ground, 1 the roof.</summary>
        public int Level => height > Height * 0.5f ? 1 : 0;

        /// <summary>Meters it is over the ground (0 to Height).</summary>
        public float Raised => height;

        protected override void OnCreate()
        {
            baseY = Translation.Y;
            motor = GetComponent<AudioSource>();
            Usables.Add(this);
        }

        /// <summary>Sends it to an end (0 the ground, 1 the roof); nothing while it moves or when it is there.</summary>
        public void Send(int level)
        {
            if (moving || (level == Level && MathF.Abs(height - level * Height) < 0.01f))
                return;
            target = level;
            moving = true;
            velocity = 0.0f;
            Audio.PlayOneShot(StartSound, WorldPosition, 0.8f);
            motor?.Play();
            Log.Info($"{Name}: going {(level == 1 ? "up" : "down")}");
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (!moving)
                return;
            float goal = target * Height;
            float distance = goal - height;
            float acceleration = Speed / MathF.Max(0.05f, RampSeconds);
            // Full speed, or what still stops it at the end (v² = 2 a d)
            float wanted = MathF.Sign(distance) * MathF.Min(Speed, MathF.Sqrt(2.0f * acceleration * MathF.Abs(distance)) + 0.05f);
            velocity += Math.Clamp(wanted - velocity, -acceleration * dt, acceleration * dt);
            float step = velocity * dt;
            if (MathF.Abs(distance) < 0.002f || MathF.Abs(step) >= MathF.Abs(distance))
            {
                height = goal;
                velocity = 0.0f;
                moving = false;
                motor?.Stop();
                Audio.PlayOneShot(StopSound, WorldPosition, 0.9f);
            }
            else
                height += step;
            Translation = new Vector3(Translation.X, baseY + height, Translation.Z);
        }

        /// <summary>The platform's floor in its own space (Tools/LevelBuilder: LIFT_WIDTH, LIFT_STANDOFF, LIFT_DEPTH).</summary>
        public const float HalfWidth = 0.7f, Near = 0.04f, Far = 1.34f;

        /// <summary>Feet on the platform's floor (within its railings, at its height): Use works it wherever the look is.</summary>
        public bool IsStoodOn(Vector3 feet)
        {
            if (!Matrix4x4.Invert(WorldTransform, out Matrix4x4 toLocal))
                return false;
            Vector3 local = Vector3.Transform(feet, toLocal);
            return MathF.Abs(local.X) <= HalfWidth && local.Z >= Near && local.Z <= Far && local.Y > -0.1f && local.Y < 0.4f;
        }

        // Use: standing on it (IStandOnUsable), or looking at its control panel from beside it
        public Vector3 UsePoint(Vector3 eyes) => Vector3.Transform(PanelLocal, WorldTransform);
        public float UseReach => Reach;
        public string UseText => moving ? "MOVING" : Level == 0 ? "LIFT UP" : "LIFT DOWN";
        public bool CanUse => !moving;
        public void Use(Player player) => Send(1 - Level);
    }

    /// <summary>
    /// A lift's call panel at one of its ends (Level: 0 the ground, 1 the roof): Use brings the lift there ("E  CALL
    /// LIFT"); the lift there already, no prompt (nothing to do); on its way, "LIFT MOVING".
    /// </summary>
    public class LiftCall : Entity, IUsable
    {
        public Entity? Lift;
        public int Level;
        public float Reach = 1.6f;

        Lift? lift;

        protected override void OnCreate()
        {
            lift = Lift as Lift;
            if (Lift != null && lift == null)
                Log.Warn($"{Name}: its Lift has no Lift script");
            Usables.Add(this);
        }

        public Vector3 UsePoint(Vector3 eyes) => WorldPosition;
        public float UseReach => Reach;
        // (the lift already at this end: nothing to say, no prompt)
        public string UseText => lift == null ? "OUT OF ORDER" : lift.Moving ? "LIFT MOVING" : lift.Level == Level ? "" : "CALL LIFT";
        public bool CanUse => lift != null && !lift.Moving && lift.Level != Level;
        public void Use(Player player) => lift?.Send(Level);
    }
}
