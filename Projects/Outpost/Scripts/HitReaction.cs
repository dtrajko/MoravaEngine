using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A body's flinch when it is hit (docs/games/Shooter_Plan.html, Phase 8.3), the guards' and the player's: the upper body
    /// thrown the way the shot went (Soldier_Hits.glb, Tools/CharacterPoses/make_hit_reactions.py), added by the animator's
    /// Hit layer (Additive) to whatever it does, so it still aims, reloads or walks and both hands stay on the gun.
    /// </summary>
    public static class HitReaction
    {
        public const string Layer = "Hit";

        /// <summary>The layer's weight (a Float parameter): how hard it flinches, 0 to 1.</summary>
        public const string WeightParameter = "HitWeight";

        /// <summary>
        /// Where a hit came from, as the body faces: X from its right (-1 to 1; negative its left), Y from its front (negative
        /// from behind). False: no way along the ground (a fall, the electric floor): no side to flinch from.
        /// </summary>
        public static bool Side(in DamageInfo damage, Vector3 facing, out Vector2 from)
        {
            from = Vector2.Zero;
            Vector3 along = new(damage.Direction.X, 0.0f, damage.Direction.Z);
            if (along.Length() < 0.3f * MathF.Max(1e-4f, damage.Direction.Length()))
                return false;
            Vector3 source = -Vector3.Normalize(along);
            Vector3 forward = Vector3.Normalize(new Vector3(facing.X, 0.0f, facing.Z));
            from = new Vector2(Vector3.Dot(source, new Vector3(-forward.Z, 0.0f, forward.X)), Vector3.Dot(source, forward));
            return true;
        }

        /// <summary>The Hit layer's state for a hit from there, on that part of the body.</summary>
        public static string StateFor(Vector2 from, string zone)
        {
            if (zone == "Head" && from.Y > 0.0f)
                return "HitHead"; // (from behind the head goes forward, with the chest)
            if (MathF.Abs(from.Y) >= MathF.Abs(from.X))
                return from.Y > 0.0f ? "HitFront" : "HitBack";
            return from.X > 0.0f ? "HitRight" : "HitLeft";
        }

        /// <summary>Flinches: the state played ("": none, the hit has no side). strength: 0 to 1.</summary>
        public static string Play(Animator? animator, in DamageInfo damage, Vector3 facing, float strength)
        {
            if (animator == null || !Side(damage, facing, out Vector2 from))
                return "";
            string state = StateFor(from, damage.Zone);
            animator.SetFloat(WeightParameter, Math.Clamp(strength, 0.0f, 1.0f));
            animator.Play(state, 0.03f, Layer); // (again while one plays: from where the body is)
            return state;
        }
    }
}
