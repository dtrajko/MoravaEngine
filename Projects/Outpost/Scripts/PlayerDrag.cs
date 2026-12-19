using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    // Phase 11.3: a dead guard dragged by its shoulders (Use on it; Use again lets it go), into the dark or out of sight
    public partial class Player
    {
        /// <summary>
        /// Dragging a body: the walk this much slower (no sprint), the weapon lowered (it doesn't fire nor aim); the body's
        /// shoulders kept DragDistance meters from the feet (pulled, never pushed), its feet trailing the way it went. Let
        /// go when Use is pressed again, or Aim or Fire (the weapon comes up: a Fire press fires once it is up); it slips
        /// from the hands when it snags and the player gets DragSlipDistance from its shoulders, or in the air.
        /// </summary>
        public float DragSpeedScale = 0.45f, DragDistance = 0.8f, DragSlipDistance = 1.8f;

        /// <summary>Seconds the weapon takes to go down when a body is taken and to come up when let go.</summary>
        const float DragLowerSeconds = 0.25f;

        Guard? dragged;
        float dragLower;

        /// <summary>The body being dragged (null: none).</summary>
        public Guard? Dragging => dragged;

        /// <summary>Bodies taken (a test reads it).</summary>
        public int BodiesDragged { get; private set; }

        /// <summary>Use pressed on a dead guard (Guard.Use): its shoulders taken; on the one being dragged: let go.</summary>
        internal void ToggleDrag(Guard body)
        {
            if (ReferenceEquals(dragged, body))
                StopDrag("Use pressed again");
            else
                StartDrag(body);
        }

        void StartDrag(Guard body)
        {
            if (dragged != null || IsDead || climb.IsClimbing || !body.CanDrag || body.IsDragged)
                return;
            dragged = body;
            body.IsDragged = true;
            BodiesDragged++;
            Log.Info($"{Name}: dragging {body.Name}");
        }

        void StopDrag(string why)
        {
            if (dragged == null)
                return;
            dragged.IsDragged = false;
            Log.Info($"{Name}: let go of {dragged.Name} ({why})");
            dragged = null;
        }

        // The fixed step, before the motor: let go when the weapon is wanted (Aim, Fire), or the body can't come along
        void StepDrag(in PlayerCommand command)
        {
            if (dragged == null)
                return;
            if (!dragged.IsAlive)
                dragged = null;
            else if (command.AimPressed || command.FirePressed)
                StopDrag(command.FirePressed ? "Fire" : "Aim");
            else if (IsDead || climb.IsClimbing)
                StopDrag(IsDead ? "dead" : "climbing");
            else if (!motor.IsGrounded)
                StopDrag("in the air");
            else if (Flat(dragged.Grip - WorldPosition).Length() > DragSlipDistance)
                StopDrag("it caught on something");
        }

        // Each frame: the weapon down while dragging; the body pulled after the feet
        void UpdateDrag(float dt)
        {
            dragLower = Math.Clamp(dragLower + (dragged != null ? dt : -dt) / DragLowerSeconds, 0.0f, 1.0f);
            if (dragged == null)
                return;
            Vector3 feet = WorldPosition, grip = dragged.Grip;
            Vector2 to = Flat(grip - feet);
            float distance = to.Length();
            if (distance <= DragDistance || distance < 1e-4f)
                return;
            Vector2 at = new Vector2(feet.X, feet.Z) + to / distance * DragDistance;
            Vector3 newGrip = new(at.X, grip.Y, at.Y);
            Vector3 trail = dragged.WorldPosition - newGrip;
            if (Flat(trail).LengthSquared() < 1e-6f)
                trail = new Vector3(to.X, 0.0f, to.Y);
            dragged.DragTo(newGrip, trail); // (false: it snags where it is)
        }

        static Vector2 Flat(Vector3 v) => new(v.X, v.Z);
    }
}
