using System;
using System.Numerics;

namespace Outpost
{
    /// <summary>
    /// The camera's shake (docs/games/Shooter_Plan.html, Phase 8.3): a hit throws the view the way the shot went, a landing
    /// dips it, a shot of one's own rocks it a little. Each is a push on a damped spring, there within a twentieth of a
    /// second and still again after a third: no random trembling, so the same hit always looks the same. Only what is
    /// seen: the look, the crosshair's aim and where the shots go stay as they are (Player puts it on the camera and on the
    /// arms with it). Mostly a roll, which leaves the middle of the screen where it was. GameOptions.CameraShake scales
    /// it (Settings' Camera shake; 0: none).
    /// </summary>
    public sealed class ViewShake
    {
        // The springs: their rate (radians a second) and damping (1: no swing back), and what a push of 1 a second reaches
        // at its peak times the rate (for this damping)
        const float Rate = 20.0f, Damping = 0.5f, PeakOfPush = 0.546f;

        /// <summary>The most it turns the view (degrees, each way) and drops it (meters), however many hits come at once.</summary>
        public float MaxAngle = 4.0f, MaxDrop = 0.12f;

        Vector3 angles, turning;
        float drop, dropping;

        /// <summary>Degrees to add to the camera's: X down, Y to the left, Z rolled to the left.</summary>
        public Vector3 Angles => angles;

        /// <summary>Meters the view is down by.</summary>
        public float Drop => drop;

        /// <summary>A push that takes the view this far at its peak: degrees down, to the left and rolled to the left, meters down.</summary>
        public void Push(float down, float left, float roll, float drop = 0.0f)
        {
            const float Speed = Rate / PeakOfPush;
            turning += new Vector3(down, left, roll) * Speed;
            dropping += drop * Speed;
        }

        public void Update(float dt)
        {
            // In short steps: a slow frame doesn't throw the springs off
            int steps = Math.Clamp((int)MathF.Ceiling(dt / 0.005f), 1, 40);
            float h = MathF.Min(dt, 0.2f) / steps;
            for (int i = 0; i < steps; i++)
            {
                turning += (-Rate * Rate * angles - 2.0f * Damping * Rate * turning) * h;
                angles += turning * h;
                dropping += (-Rate * Rate * drop - 2.0f * Damping * Rate * dropping) * h;
                drop += dropping * h;
            }
            angles = Vector3.Clamp(angles, new Vector3(-MaxAngle), new Vector3(MaxAngle));
            drop = Math.Clamp(drop, -MaxDrop, MaxDrop);
        }

        /// <summary>Still at once (dying, starting again).</summary>
        public void Clear()
        {
            angles = turning = Vector3.Zero;
            drop = dropping = 0.0f;
        }
    }
}
