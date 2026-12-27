using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    // Phase 11.3: a dead guard dragged by its shoulders (Use or Drag on it; again lets it go), into the dark or out of sight.
    // On a lift Use is the lift's, Drag the body's, both at once (the user, 2026-12-26: a body in a lift had no DRAG)
    public partial class Player
    {
        /// <summary>
        /// Dragging a body: the walk this much slower (no sprint), the weapon lowered (it doesn't fire nor aim); the body's
        /// shoulders kept DragDistance meters from the feet (pulled, never pushed), its feet trailing the way it went. Let
        /// go when Use or Drag is pressed again, or Aim or Fire (the weapon comes up: a Fire press fires once it is up); it slips
        /// from the hands when it snags and the player gets DragSlipDistance from its shoulders, or in the air.
        /// </summary>
        public float DragSpeedScale = 0.45f, DragDistance = 0.8f, DragSlipDistance = 1.8f;

        /// <summary>Seconds the weapon takes to go down when a body is taken and to come up when let go.</summary>
        const float DragLowerSeconds = 0.25f;

        /// <summary>Seconds in the air before the body slips from the hands (a step down, off a lift's platform, is shorter).</summary>
        const float DragAirSeconds = 0.3f;

        Guard? dragged;
        float dragAir;
        float dragLower;

        /// <summary>The body being dragged (null: none).</summary>
        public Guard? Dragging => dragged;

        /// <summary>Bodies taken (a test reads it).</summary>
        public int BodiesDragged { get; private set; }

        /// <summary>
        /// The body Drag takes or lets go now (null: none): the one being dragged, else the one Use would take. Standing on a
        /// lift, whose Use is the lift's: the nearest on its platform wherever the look is, or the one looked at.
        /// </summary>
        public Guard? DragTarget { get; private set; }

        // What Use does, and the body Drag is for
        IUsable? FindUse(Vector3 eyes, Vector3 look, out Guard? body)
        {
            IUsable? use = Usables.Find(eyes, look, WorldPosition);
            if (use is not Lift lift || !lift.IsStoodOn(WorldPosition))
            {
                if (dragged != null)
                    use = dragged;
                body = use as Guard;
                return use;
            }
            body = dragged;
            if (body != null || lift.Moving)
                return use;
            float nearest = float.MaxValue, cone = MathF.Cos(Usables.MaxAngle * MathF.PI / 180.0f);
            foreach (Guard guard in Guard.All)
            {
                if (!guard.CanDrag)
                    continue;
                Vector3 grip = guard.Grip, to = grip - eyes;
                float distance = to.Length();
                if (distance > guard.UseReach || distance >= nearest)
                    continue;
                bool aboard = lift.IsStoodOn(guard.WorldPosition) || lift.IsStoodOn(new Vector3(grip.X, WorldPosition.Y, grip.Z));
                if (!aboard && Vector3.Dot(to, look) < distance * cone)
                    continue;
                nearest = distance;
                body = guard;
            }
            return use;
        }

        /// <summary>Use or Drag pressed on a dead guard (Guard.Use): its shoulders taken; on the one being dragged: let go.</summary>
        internal void ToggleDrag(Guard body)
        {
            if (ReferenceEquals(dragged, body))
                StopDrag("pressed again");
            else
                StartDrag(body);
        }

        void StartDrag(Guard body)
        {
            if (dragged != null || IsDead || climb.IsClimbing || !body.CanDrag || body.IsDragged)
                return;
            dragged = body;
            dragAir = 0.0f;
            body.Loosen();
            body.IsDragged = true;
            BodiesDragged++;
            Log.Info($"{Name}: dragging {body.Name}");
        }

        void StopDrag(string why)
        {
            if (dragged == null)
                return;
            dragged.IsDragged = false;
            if (dragged.IsAlive)
                dragged.Settle();
            Log.Info($"{Name}: let go of {dragged.Name} ({why})");
            dragged = null;
        }

        // The fixed step, before the motor: let go when the weapon is wanted (Aim, Fire), or the body can't come along
        void StepDrag(in PlayerCommand command)
        {
            if (dragged == null)
                return;
            dragAir = motor.IsGrounded ? 0.0f : dragAir + Time.FixedDeltaTime;
            if (!dragged.IsAlive)
                dragged = null;
            else if (command.AimPressed || command.FirePressed)
                StopDrag(command.FirePressed ? "Fire" : "Aim");
            else if (IsDead || climb.IsClimbing)
                StopDrag(IsDead ? "dead" : "climbing");
            else if (dragAir > DragAirSeconds)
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
            // On a lift on its way: pulled in beside the player, its weight on the platform (else it hung over the edge and
            // fell off when it was let go at the top)
            foreach (Lift lift in Lift.All)
                if (lift.Moving && lift.IsStoodOn(feet) && dragged.HoldAt(lift.ShouldersPlace(grip)))
                    return;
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
