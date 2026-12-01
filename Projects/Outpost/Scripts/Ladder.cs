using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A ladder on a wall's outside (docs/games/Shooter_Plan.html, Phase 4.2), made by the level builder from a building's
    /// Ladders (Tools/LevelBuilder): the entity at its foot on the wall's face, its +Z out from the wall, Height from the
    /// ground to the roof, its rails bent over the wall at the top (a pool's ladder). Use climbs it (the player:
    /// PlayerClimb), from its foot or from the landing at its top; climbing on up at the top steps out onto the landing
    /// as in GTA V (Climb_Top, played by itself: the hands onto the rails, a foot on the wall's top; backward, getting on
    /// from the landing). Its Nav
    /// Link (Link: Ladder, both ways) takes the guards' paths up and down it (the engine carries them along it).
    ///
    /// The climb's clips (Tools/CharacterPoses/make_climb.py: Soldier_Climb.glb) are made for its numbers: rungs Rung
    /// apart (the ground rung 0, the roof the last), the body's origin ClimbOut from the wall, and the step out at the top
    /// (ExitOrigin). Their times are pinned to where the climber is (the animator's ClimbTime), so the hands and the feet
    /// stay on the rungs at any ClimbSpeed.
    /// </summary>
    public class Ladder : Entity, IUsable
    {
        /// <summary>Meters from its foot to the landing at its top (a whole number of Cycle).</summary>
        public float Height = 6.0f;

        /// <summary>Its Nav Link (Ladder): the guards' way up and down.</summary>
        public Entity? Link;

        /// <summary>Meters per second the player climbs (the clips are timed for ClipSpeed: faster, they play faster).</summary>
        public float ClimbSpeed = 0.8f;

        /// <summary>Meters from the eyes to the ladder it is used from.</summary>
        public float Reach = 1.6f;

        // The clips' numbers (make_climb.py prints them: "For Ladder.cs")
        public const float Rung = 0.3f, Cycle = 1.2f, ClipSpeed = 0.9f, Standoff = 0.18f;  // (a cycle: each hand and foot four rungs up)
        public const float ClimbOut = 0.66f;     // the climber's origin from the wall's face
        public const float TopStart = 2.7f;      // Climb_Top starts this far under the top (a cycle's start)
        public const float TopSeconds = 3.9333f; // Climb_Top: the climb on, the hands onto the rails, up onto the wall's top, onto the roof
        public const float StepOn = 2.25f;       // its seconds of climbing on, at the clips' speed (the left foot on the top rung)
        public const float OnSeconds = 1.6f;     // Climb_On: from standing at the foot onto the first and the third rung
        public const float OnRise = Rung;        // how far up Climb_On ends (the loop goes on from there)
        public const float PhaseShift = Rung;    // the loop's time is (height + PhaseShift) / Cycle: the feet on the odd rungs
        public const float EndIn = -0.7f;        // where it ends: past the wall's outer face (on the landing, past the rails' legs)
        static readonly float[] StepStarts = { 0.02f, 0.52f };  // of a cycle: the feet's moves start (the swooshes; make_climb.py FOOT_MOVES)

        /// <summary>Seconds of a cycle at the clips' own speed.</summary>
        public const float CycleSeconds = Cycle / ClipSpeed;

        static readonly List<Ladder> all = new();

        /// <summary>The ladders in the scene.</summary>
        public static IReadOnlyList<Ladder> All
        {
            get
            {
                all.RemoveAll(l => !l.IsAlive);
                return all;
            }
        }

        protected override void OnCreate()
        {
            all.RemoveAll(l => !l.IsAlive);
            if (!all.Contains(this))
                all.Add(this);
            Usables.Add(this);
            if (MathF.Abs(Height / Cycle - MathF.Round(Height / Cycle)) > 1e-3f)
                Log.Warn($"{Name}: Height {Height:0.##} m isn't a whole number of {Cycle} m: the climb's hands and feet miss the rungs at the top");
        }

        /// <summary>Its foot on the wall's face, and the way out from the wall (level).</summary>
        public Vector3 Foot => WorldPosition;
        public Vector3 Out
        {
            get
            {
                Vector3 z = Vector3.TransformNormal(Vector3.UnitZ, WorldTransform);
                z.Y = 0.0f;
                return z.LengthSquared() > 1e-8f ? Vector3.Normalize(z) : Vector3.UnitZ;
            }
        }

        /// <summary>The climber's body heading on it (degrees, the body model's: 0 faces +Z): facing the wall.</summary>
        public float ClimbHeading
        {
            get
            {
                Vector3 facing = -Out;
                return MathF.Atan2(facing.X, facing.Z) * 180.0f / MathF.PI;
            }
        }

        /// <summary>Meters climbed while the hands are on the rungs (Climb_Loop: the climb stops at its end, the top), then
        /// Climb_Top's at ClipSpeed (the hop: played by itself).</summary>
        public float OnLength => OnSeconds * ClipSpeed;
        public float LoopLength => Height - TopStart - OnRise;
        /// <summary>Meters along the climb where Climb_Top starts (the loop's end: climbing on up from here steps out).</summary>
        public float TopAt => OnLength + LoopLength;
        public float ClimbLength => TopAt + TopSeconds * ClipSpeed;

        /// <summary>Climb_On's way at t seconds: the climber's origin's height (ClimbOut from the wall): up a rung. make_climb.py's on_origin.</summary>
        public static float OnOrigin(float t) => OnRise * Smooth((t - 0.2f) / (OnSeconds - 0.2f));

        /// <summary>
        /// Climb_Top's way at t seconds: the climber's origin out from the wall's face, and its height from the top: climbing
        /// on at the clips' speed until StepOn, then up to a little over the top (easing from that speed), then in onto the
        /// landing, still clear of the wall. make_climb.py's exit_origin, the same.
        /// </summary>
        public static (float Out, float Up) ExitOrigin(float t)
        {
            float z1 = -TopStart + ClipSpeed * StepOn;
            float z;
            if (t <= StepOn)
                z = -TopStart + ClipSpeed * t;
            else if (t <= StepOn + 0.7f)
            {
                float w = (t - StepOn) / 0.7f;
                z = z1 * (2 * w * w * w - 3 * w * w + 1) + 0.7f * ClipSpeed * (w * w * w - 2 * w * w + w) + 0.02f * (-2 * w * w * w + 3 * w * w);
            }
            else
                z = 0.02f - 0.02f * Smooth((t - StepOn - 0.7f) / 0.4f);
            float u = ClimbOut + (EndIn - ClimbOut) * Smooth((t - StepOn - 0.6f) / 1.0f);
            return (u, z);
        }

        /// <summary>How many of the climb's moves (the feet's steps) have started by this loop time (Climb's ClimbTime, cycles): a new one, a swoosh.</summary>
        public static int StepIndex(float cycles)
        {
            float whole = MathF.Floor(cycles);
            int index = (int)whole * StepStarts.Length;
            foreach (float start in StepStarts)
                if (cycles - whole >= start)
                    index++;
            return index;
        }

        static float Smooth(float t)
        {
            t = Math.Clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        /// <summary>Where the climber's feet (the character's origin) are, this far along (0 to ClimbLength).</summary>
        public Vector3 OriginAt(float position)
        {
            if (position <= OnLength)
                return Foot + Out * ClimbOut + Vector3.UnitY * OnOrigin(MathF.Max(0.0f, position) / ClipSpeed);
            if (position <= TopAt)
                return Foot + Out * ClimbOut + Vector3.UnitY * (OnRise + position - OnLength);
            var (u, z) = ExitOrigin((position - TopAt) / ClipSpeed);
            return Foot + Out * u + Vector3.UnitY * (Height + z);
        }

        /// <summary>The clip for this far along, and its ClimbTime (Climb_On and Climb_Top: 0 to 1; Climb_Loop: cycles, looped).</summary>
        public (string State, float Time) ClipAt(float position)
        {
            if (position <= OnLength)
                return ("ClimbOn", Math.Clamp(position / OnLength, 0.0f, 1.0f));
            if (position <= TopAt)
                return ("Climb", (OnRise + position - OnLength + PhaseShift) / Cycle);
            return ("ClimbTop", Math.Clamp((position - TopAt) / (TopSeconds * ClipSpeed), 0.0f, 1.0f));
        }

        // Use: the ladder's line (its rungs' middle) from a little over its foot to over the top, nearest the eyes
        public Vector3 UsePoint(Vector3 eyes)
        {
            Vector3 bottom = Foot + Out * Standoff + Vector3.UnitY * 0.5f;
            float along = Math.Clamp(eyes.Y - bottom.Y, 0.0f, Height + 0.6f);
            return bottom + Vector3.UnitY * along;
        }

        public float UseReach => Reach;
        public string UseText => "CLIMB";
        public bool CanUse => true;

        public void Use(Player player) => player.Climb(this);
    }
}
