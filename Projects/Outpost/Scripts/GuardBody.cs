using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    // Phase 11.3: bodies hidden. A dead guard is something the player can drag (Use or Drag on it takes it, again lets it
    // go: Player.ToggleDrag), also off a lift's platform and onto one, and
    // how lit it lies counts for the other guards finding it by night (GuardTactics.LookForBodies)
    public partial class Guard : IUsable
    {
        /// <summary>Meters along the lying body from its feet to where it is taken (the shoulders, under the head).</summary>
        public const float GripAlong = 1.3f;

        /// <summary>Seconds after the death before the body can be taken (it is down by then).</summary>
        const float DragAfter = 1.3f;

        /// <summary>A player is dragging it (Player.ToggleDrag).</summary>
        public bool IsDragged { get; internal set; }

        /// <summary>Dead, down, and not on a lift's platform on its way.</summary>
        public bool CanDrag => IsDead && (IsRagdoll ? RagdollTime >= DragAfter : fallTime >= DragAfter) && !RidesLift;

        /// <summary>It lies on a lift's platform that moves.</summary>
        bool RidesLift
        {
            get
            {
                if (deadLift != null && deadLift.IsAlive)
                    return deadLift.Moving;
                foreach (Lift lift in Lift.All)
                    if (lift.Moving && (lift.IsStoodOn(WorldPosition) || lift.IsStoodOn(Grip - new Vector3(0.0f, 0.25f, 0.0f))))
                        return true;
                return false;
            }
        }

        Lift? gunLift; // the platform its gun stays on once the body is taken off it

        /// <summary>
        /// Taken by a player: one that died on a lift's platform (it plays the Death clip there and is kept in its place on
        /// it) comes loose, limp as the other bodies, so it is pulled past the platform's railings.
        /// </summary>
        internal void Loosen()
        {
            if (deadLift == null)
                return;
            gunLift = deadLift;
            deadLift = null;
            if (!Ragdolls || Body == null || !Ragdoll.Start(Body, Vector3.Zero, BodyCenter, RagdollGravity, 0.0f, 0.0f))
                return; // (dragged as it lies: DragTo)
            IsRagdoll = true;
            RagdollTime = MathF.Max(fallTime, DragAfter);
            RagdollResting = false;
            ragdollGunDropped = true;
            FallTurn = 0.0f;
            FallShift = Vector3.Zero;
            FallTilt = 0.0f;
            FollowRagdoll();
        }

        /// <summary>Let go: a body that isn't limp stays on the platform it lies on (a limp one is physics' own).</summary>
        internal void Settle()
        {
            if (IsRagdoll || LiftUnder(WorldPosition) is not Lift lift || !Matrix4x4.Invert(lift.WorldTransform, out Matrix4x4 toLocal))
                return;
            deadLift = lift;
            deadLocal = Vector3.Transform(fallFrom, toLocal);
        }

        /// <summary>The lying body's shoulders (where it is taken): from the feet along the body, a little over the floor.</summary>
        public Vector3 Grip
        {
            get
            {
                if (IsRagdoll)
                    return RagdollGrip;
                float h = heading * MathF.PI / 180.0f;
                float tilt = FallTilt * MathF.PI / 180.0f;
                Vector3 back = new(MathF.Sin(h), 0.0f, MathF.Cos(h)); // (behind it: the way it lies from the feet)
                return WorldPosition + back * (GripAlong * MathF.Cos(tilt)) + new Vector3(0.0f, 0.25f - GripAlong * MathF.Sin(tilt), 0.0f);
            }
        }

        // IUsable: a dead body, taken by its shoulders; while dragged, Use lets it go (the player's use target is the body)
        public Vector3 UsePoint(Vector3 eyes) => Grip;
        public float UseReach => 2.4f;
        public string UseText => !IsDead ? "" : IsDragged ? "DROP" : CanDrag ? "DRAG" : "";
        public bool CanUse => IsDragged || CanDrag;
        public void Use(Player player) => player.ToggleDrag(this);

        /// <summary>
        /// Dragged: the shoulders to grip (on the floor there), the feet trailing toward trail (flat, from the shoulders);
        /// of a few turns of that way, the nearest where the floor is under the feet, the hips and the shoulders, not
        /// steeper than stairs, and nothing of the level between the shoulders and the feet. False: none (it snags; it
        /// stays where it lay).
        /// </summary>
        public bool DragTo(Vector3 grip, Vector3 trail)
        {
            if (IsRagdoll)
                return RagdollDragTo(grip); // (Phase 12: pulled by its shoulders, the rest trailing as it will)
            trail.Y = 0.0f;
            if (trail.LengthSquared() < 1e-6f)
                return false;
            trail = Vector3.Normalize(trail);
            float[] turns = { 0.0f, 20.0f, -20.0f, 40.0f, -40.0f, 65.0f, -65.0f, 90.0f, -90.0f };
            foreach (float turn in turns)
            {
                Vector3 way = Vector3.Transform(trail, Quaternion.CreateFromAxisAngle(Vector3.UnitY, turn * MathF.PI / 180.0f));
                Vector3 feet = grip + way * GripAlong;
                float from = MathF.Max(grip.Y, WorldPosition.Y);
                if (!LevelFloor(grip, from, out float gripFloor) || !LevelFloor(feet, from, out float feetFloor) ||
                    !LevelFloor(grip + way * (GripAlong * 0.5f), from, out float middleFloor))
                    continue;
                float slope = (gripFloor - feetFloor) / GripAlong; // (the rise from the feet to the shoulders)
                if (MathF.Abs(slope) > 0.75f || MathF.Abs(middleFloor - (feetFloor + gripFloor) * 0.5f) > 0.3f)
                    continue;
                Vector3 shoulders = new(grip.X, gripFloor + 0.3f, grip.Z), lowFeet = new(feet.X, feetFloor + 0.3f, feet.Z);
                Vector3 along = lowFeet - shoulders;
                if (Physics.Raycast(shoulders, Vector3.Normalize(along), along.Length(), out _, PhysicsLayers.Static))
                    continue;
                Lay(new Vector3(feet.X, feetFloor, feet.Z), MathF.Atan2(-way.X, -way.Z) * 180.0f / MathF.PI,
                    -MathF.Atan(slope) * 180.0f / MathF.PI);
                return true;
            }
            return false;
        }

        // The body put down there, lying that way (the fall's own fields: BodyCenter and the fall's play follow them)
        void Lay(Vector3 feet, float headingDegrees, float tiltDegrees)
        {
            fallTime = MathF.Max(fallTime, 3.1f); // (the fall played: UpdateFall leaves it)
            fallFrom = feet;
            FallShift = Vector3.Zero;
            FallTurn = 0.0f;
            fallHeading = heading = headingDegrees;
            FallTilt = tiltDegrees;
            Translation = feet;
            Rotation = Quaternion.CreateFromYawPitchRoll(heading * MathF.PI / 180.0f, FallTilt * MathF.PI / 180.0f, 0.0f);
            bodyLightAt = -1.0; // (measured again where it lies now)
        }

        // The level's floor under a point (not a body), or a lift's platform over it: from a little over fromY down
        static bool LevelFloor(Vector3 at, float fromY, out float height)
        {
            bool level = Physics.Raycast(new Vector3(at.X, fromY + 1.0f, at.Z), -Vector3.UnitY, 2.5f, out RaycastHit hit, PhysicsLayers.Static);
            height = level ? hit.Point.Y : fromY;
            if (!Lift.FloorUnder(at, level ? height : fromY - 1.5f, fromY + 1.0f, out float platform))
                return level;
            height = platform;
            return true;
        }

        float bodyLight = 1.0f;
        double bodyLightAt = -1.0;

        /// <summary>
        /// How lit the dead body lies, 0 (dark) to 1 (lit), as the player is measured (Player.LightArrivingAt: the base's
        /// lights, the guards' flashlights, the moon outdoors); measured at most every BodyLightInterval seconds.
        /// </summary>
        public float BodyLightLevel(Player player)
        {
            if (bodyLightAt < 0.0 || Time.GameTime - bodyLightAt >= BodyLightInterval)
            {
                float arriving = player.LightArrivingAt(BodyCenter);
                bodyLight = arriving / (arriving + player.HalfLight);
                bodyLightAt = Time.GameTime;
            }
            return bodyLight;
        }

        const double BodyLightInterval = 0.3;
    }
}
