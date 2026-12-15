using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A watchtower's searchlight (docs/games/Shooter_Plan.html, Phase 10.1, the night): the pivot the level builder puts on
    /// a tower's roof (Tools/LevelBuilder, the level's "Floodlights" with Searchlight), its head and spot light its
    /// children. It turns round Y, Sweep degrees either way of the way it was placed, there and back in Period seconds,
    /// slower at the ends (a sine), as a guard would swing it. Its light is the head's: off (the day's scene) it still
    /// turns, unseen.
    /// </summary>
    public class Searchlight : Entity
    {
        /// <summary>Degrees either way of its aim.</summary>
        public float Sweep = 45.0f;

        /// <summary>Seconds there and back.</summary>
        public float Period = 16.0f;

        float aim;   // degrees round Y: the way the builder placed it
        float phase; // 0 to 1 over a period

        protected override void OnCreate()
        {
            Vector3 forward = Vector3.Transform(-Vector3.UnitZ, Rotation);
            aim = MathF.Atan2(-forward.X, -forward.Z) * 180.0f / MathF.PI;
            // Each tower's its own: not in step with the other (from where it stands)
            phase = MathF.Abs(MathF.Sin(WorldPosition.X * 0.37f + WorldPosition.Z * 0.71f));
        }

        protected override void OnUpdate(float dt)
        {
            if (Period <= 0.0f)
                return;
            phase = (phase + dt / Period) % 1.0f;
            float yaw = aim + Sweep * MathF.Sin(phase * 2.0f * MathF.PI);
            Rotation = Quaternion.CreateFromYawPitchRoll(yaw * MathF.PI / 180.0f, 0.0f, 0.0f);
        }
    }
}
