using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    // Phase 12: ragdolls. A guard killed goes limp (Morava.Ragdoll: its hitboxes become bodies joined at its bones), pushed
    // the way the shot went, instead of the Death clip played where Phase 5.3's fall chose. Ragdolls off (the Guard
    // prefab's field, or a guard's), or a death on a lift's platform: the Phase 5.3 fall as before. Everything a dead guard
    // is to the rest of the game (its body found, dragged, lit, its gun beside it) reads the fall's fields, which the
    // ragdoll keeps: the feet where its feet are, the heading the way from them to the head.
    public partial class Guard
    {
        /// <summary>
        /// Phase 12: a killed guard goes limp (true) or plays its Death clip (false: the way before, kept for a
        /// comparison; set it on the Guard prefab to switch every guard).
        /// </summary>
        public bool Ragdolls = true;

        /// <summary>The push of the killing shot (N s) per point of its damage, at least and at most.</summary>
        public float RagdollPushPerDamage = 1.2f, RagdollPushLeast = 25.0f, RagdollPushMost = 110.0f;

        /// <summary>
        /// How fast it falls. RagdollGravity: of the world's (1: as a dropped body falls; below: slower, as in slow motion).
        /// RagdollSlump: seconds its legs and back hold it up, giving way, at most RagdollMuscle N m (0 s: limp at once;
        /// about 250 N m stands it up at first).
        /// </summary>
        public float RagdollGravity = 0.7f, RagdollSlump = 1.2f, RagdollMuscle = 250.0f;

        /// <summary>Seconds of the fall after which the gun is let go of at the latest (it is at once when the body rests).</summary>
        const float RagdollDropGunAfter = 2.0f;

        /// <summary>The bone a dragged body is pulled by, how high over the floor (m), how fast at most (m/s).</summary>
        const string RagdollGripBone = "spine_03";
        const float RagdollGripHeight = 0.45f, RagdollPullSpeed = 3.0f;

        /// <summary>It died limp (a ragdoll), not by the Death clip.</summary>
        public bool IsRagdoll { get; private set; }

        /// <summary>Seconds since it went limp; whether it has come to rest (a test reads them).</summary>
        public float RagdollTime { get; private set; }
        public bool RagdollResting { get; private set; }

        bool ragdollGunDropped;

        // Die: limp, pushed where it was hit. False: it can't be (Ragdolls off, no body, too few hitboxes): it falls the old way
        bool StartRagdoll(in DamageInfo damage)
        {
            if (!Ragdolls || Body == null)
                return false;
            Vector3 way = damage.Direction.LengthSquared() > 1e-8f ? Vector3.Normalize(damage.Direction) : -Facing;
            float push = Math.Clamp(damage.Amount * RagdollPushPerDamage, RagdollPushLeast, RagdollPushMost);
            Vector3 at = damage.Point.LengthSquared() > 0.0f ? damage.Point : BodyCenter;
            if (!Ragdoll.Start(Body, way * push, at, RagdollGravity, RagdollSlump, RagdollMuscle))
            {
                Log.Warn($"{Name}: no ragdoll (no hitboxes on its bones?): it falls the old way");
                return false;
            }
            IsRagdoll = true;
            RagdollTime = 0.0f;
            RagdollResting = false;
            ragdollGunDropped = false;
            // The fall's fields as the ragdoll has them (UpdateRagdoll keeps them)
            FallTurn = 0.0f;
            FallShift = Vector3.Zero;
            FallTilt = 0.0f;
            fallHeading = heading;
            fallFrom = FeetPosition;
            return true;
        }

        // Each frame while it falls: the guard's place at its feet, its heading toward its head; the gun let go once it rests
        void UpdateRagdoll(float dt)
        {
            RagdollTime += dt;
            if (RagdollResting && ragdollGunDropped && !RidesLift)
                return; // (still: nothing moves it until it is dragged, which wakes it, or a lift it lies on goes)
            RagdollResting = Body != null && Ragdoll.IsResting(Body);
            FollowRagdoll();
            if (!ragdollGunDropped && (RagdollResting || RagdollTime >= RagdollDropGunAfter))
            {
                ragdollGunDropped = true;
                DropGun();
            }
        }

        // The feet (between the two, on the floor under them) and the way from them to the head, where the bones are
        void FollowRagdoll()
        {
            if (animator == null)
                return;
            Vector3 head = animator.GetBoneTransform("Head").Translation;
            Vector3 feet = (animator.GetBoneTransform("foot_l").Translation + animator.GetBoneTransform("foot_r").Translation) * 0.5f;
            if (LevelFloor(feet, feet.Y + 0.3f, out float floor) && feet.Y - floor < 0.5f) // (not hanging over an edge)
                feet.Y = floor;
            Vector2 back = new(head.X - feet.X, head.Z - feet.Z);
            if (back.LengthSquared() > 0.01f)
                heading = MathF.Atan2(back.X, back.Y) * 180.0f / MathF.PI; // (behind it is (sin, cos) of its heading)
            fallHeading = heading;
            fallFrom = feet;
            Translation = feet;
        }

        /// <summary>A limp body's shoulders, where they are.</summary>
        Vector3 RagdollGrip => animator != null ? animator.GetBoneTransform(RagdollGripBone).Translation : BodyCenter;

        /// <summary>A limp body's shoulders pulled to a place on a floor (a lift's platform on its way). False: it isn't limp.</summary>
        internal bool HoldAt(Vector3 at)
        {
            if (!IsRagdoll || Body == null)
                return false;
            RagdollResting = false;
            return Ragdoll.Pull(Body, RagdollGripBone, at + new Vector3(0.0f, RagdollGripHeight, 0.0f), RagdollPullSpeed);
        }

        // Dragged (Player.UpdateDrag): its shoulders pulled toward grip, a little over the floor there; the rest of it trails
        bool RagdollDragTo(Vector3 grip)
        {
            if (Body == null)
                return false;
            float height = LevelFloor(grip, MathF.Max(grip.Y, WorldPosition.Y), out float floor) ? floor + RagdollGripHeight : grip.Y;
            RagdollResting = false; // (it moves again: followed until it rests)
            return Ragdoll.Pull(Body, RagdollGripBone, new Vector3(grip.X, height, grip.Z), RagdollPullSpeed);
        }
    }
}
