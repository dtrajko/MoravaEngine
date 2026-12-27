using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A door's leaf on its hinge (docs/games/Shooter_Plan.html, Phase 4.1), made by the level builder from an opening with
    /// a Leaf (Tools/LevelBuilder): the entity is at the hinge, the leaf along its +X, Width long. Use opens and closes it; a
    /// double door's two leaves (Partner) go together. A Kinematic body, so the navmesh's bake leaves it out and it pushes
    /// what it swings into.
    ///
    /// It always opens to the same side, as a real door (the user, 2026-12-26; before, away from whoever opened it): whoever
    /// stands where the leaf would swing (InSwing) can't open it ("STEP BACK"). A leaf that comes to somebody on its way
    /// waits there; opening, only for ForceAfter seconds, then it pushes, so nobody can hold a door shut for good.
    ///
    /// The navmesh: its Area (a Nav Area, Door) is closed only while the door is Locked. A closed door that isn't locked
    /// is on the paths: whoever walks one opens it on arriving (OpenFor: the guards, Phase 5), so nobody behind a shut door
    /// is stuck there. A locked door's paths go round by another way; Unlock (the mission, Phase 7) opens them.
    /// </summary>
    public class Door : Entity, IUsable
    {
        /// <summary>The Nav Area (Type: Door) in the doorway (a double door's leaves share it).</summary>
        public Entity? Area;

        /// <summary>A double door's other leaf: it opens and closes with this one.</summary>
        public Entity? Partner;

        /// <summary>Locked: Use only rattles it, the navmesh's paths go round.</summary>
        public bool Locked;

        /// <summary>Meters from the hinge to the leaf's free end.</summary>
        public float Width = 1.0f;

        /// <summary>Degrees it swings open (negative: it turns the other way, to the other side); degrees per second it swings.</summary>
        public float OpenAngle = 100.0f, Speed = 160.0f;

        /// <summary>Meters from the eyes to the doorway it is used from.</summary>
        public float Reach = 2.2f;

        /// <summary>Seconds an opening leaf waits for somebody in its way, then it pushes them.</summary>
        public float ForceAfter = 1.0f;

        public string OpenSound = "Assets/Audio/Door_Open.wav";
        public string CloseSound = "Assets/Audio/Door_Close.wav";
        public string LockedSound = "Assets/Audio/Door_Locked.wav";
        public float Volume = 0.7f;

        /// <summary>
        /// Phase 7.2.4: the card reader beside it (CardReader sets it): while it is locked, Use on the door tries the
        /// keycard (unlocked, it opens) and the HUD says what the reader would.
        /// </summary>
        public CardReader? Reader { get; internal set; }

        static readonly List<Door> all = new();

        NavArea? navArea;
        Door? partner;
        float closedYaw;
        float angle;      // degrees from closed, now
        float target;     // degrees from closed it swings to (0: closed)
        float held;       // seconds the leaf has waited for somebody in its way
        bool closeSound;  // swinging shut, the leaf that was used: the close sound when it gets there

        /// <summary>The doors in the scene.</summary>
        public static IReadOnlyList<Door> All
        {
            get
            {
                all.RemoveAll(d => !d.IsAlive);
                return all;
            }
        }

        /// <summary>Open (or opening); false closed or closing.</summary>
        public bool IsOpen => target != 0.0f;

        /// <summary>Degrees it is open now (0 closed; positive or negative by the way it swung).</summary>
        public float Angle => angle;

        /// <summary>Where the hinge is, and the leaf's direction closed (along the doorway).</summary>
        public Vector3 Hinge => WorldPosition;
        public Vector3 Along => new Vector3(MathF.Cos(closedYaw * MathF.PI / 180.0f), 0.0f, -MathF.Sin(closedYaw * MathF.PI / 180.0f));

        /// <summary>The middle of the doorway (a double door: of its own half), at the floor.</summary>
        public Vector3 Middle => Hinge + Along * (Width * 0.5f);

        protected override void OnCreate()
        {
            closedYaw = EulerAngles.Y;
            navArea = Area?.GetComponent<NavArea>();
            if (navArea == null)
                Log.Warn($"{Name}: its Area has no Nav Area: the navmesh doesn't know when it is locked");
            partner = Partner as Door;
            if (Partner != null && partner == null)
                Log.Warn($"{Name}: its Partner has no Door script");
            all.RemoveAll(d => !d.IsAlive);
            all.Add(this);
            Usables.Add(this);
            UpdateArea();
        }

        void UpdateArea()
        {
            if (navArea != null && navArea.IsOpen == Locked)
                navArea.IsOpen = !Locked;
        }

        // --- IUsable

        public float UseReach => Reach;

        public string UseText => Locked ? (Reader != null ? Reader.UseText : "LOCKED") : IsOpen ? "CLOSE" :
            InWay(Usables.Feet) ? "STEP BACK" : "OPEN";

        public bool CanUse => Locked ? Reader != null && Reader.CanUse : IsOpen || !InWay(Usables.Feet);

        /// <summary>
        /// The nearest point of the doorway (the leaf's line closed) at the eyes' height (within the doorway's: 0.3 to 1.9 m).
        /// Phase 5.2, the user: close to the door "E  OPEN" went away, as the point was at the height of a hand: from half a
        /// meter a level look was 50 degrees above it (Usables.MaxAngle: 35).
        /// </summary>
        public Vector3 UsePoint(Vector3 eyes)
        {
            Vector3 start = Hinge + new Vector3(0.0f, Math.Clamp(eyes.Y - Hinge.Y, 0.3f, 1.9f), 0.0f);
            float along = Math.Clamp(Vector3.Dot(eyes - start, Along), 0.0f, Width);
            return start + Along * along;
        }

        public void Use(Player player)
        {
            if (Locked && Reader != null && Reader.TryUnlock(player))
            {
                if (!InWay(player.WorldPosition))
                    SetOpen(true); // (too close: unlocked now, "STEP BACK")
                return;
            }
            if (Locked)
            {
                Audio.PlayOneShot(LockedSound, Middle + new Vector3(0, 1, 0), Volume);
                Log.Info($"{Name}: locked");
                return;
            }
            if (!IsOpen && InWay(player.WorldPosition))
                return;
            SetOpen(!IsOpen);
        }

        // ---

        /// <summary>A body's radius (the player's and the guards' character: 0.35 m), a little less: touching isn't in the way.</summary>
        const float BodyRadius = 0.33f;

        /// <summary>
        /// Where a place is as the leaf turns: meters from the hinge, and the degrees the leaf has turned when it points
        /// there (0 closed, OpenAngle's size open; under 0 on the side it doesn't open to). reach: the degrees on either side
        /// of it where the leaf touches a body standing there (0: out of the leaf's reach, or on another floor).
        /// </summary>
        void OnSwing(Vector3 feet, out float degrees, out float reach)
        {
            Vector3 to = feet - Hinge;
            float yaw = closedYaw * MathF.PI / 180.0f;
            Vector3 along = Along, side = new Vector3(-MathF.Sin(yaw), 0.0f, -MathF.Cos(yaw)) * MathF.Sign(OpenAngle);
            float a = Vector3.Dot(to, along), n = Vector3.Dot(to, side), distance = MathF.Sqrt(a * a + n * n);
            degrees = MathF.Atan2(n, a) * 180.0f / MathF.PI;
            reach = 0.0f;
            if (to.Y > -1.5f && to.Y < 1.8f && distance < Width + BodyRadius)
                reach = distance <= BodyRadius ? 90.0f : MathF.Asin(BodyRadius / distance) * 180.0f / MathF.PI;
        }

        /// <summary>
        /// Somebody standing there is where this leaf would swing as it opens (on the side it opens to, as far from the hinge
        /// as the leaf is long): too close to open it.
        /// </summary>
        public bool InSwing(Vector3 feet)
        {
            OnSwing(feet, out float degrees, out float reach);
            return reach > 0.0f && degrees > 0.0f && degrees < MathF.Abs(OpenAngle) + reach;
        }

        /// <summary>As InSwing, for the door: its leaf, or its partner's.</summary>
        public bool InWay(Vector3 feet) => InSwing(feet) || partner != null && partner.InSwing(feet);

        /// <summary>It opens to the side this place is on (whoever comes from there has to wait until it is open).</summary>
        public bool OpensToward(Vector3 from)
        {
            float yaw = closedYaw * MathF.PI / 180.0f;
            return Vector3.Dot(from - Hinge, new Vector3(-MathF.Sin(yaw), 0.0f, -MathF.Cos(yaw))) * OpenAngle > 0.0f;
        }

        /// <summary>The direction it opens to, across the doorway (length 1).</summary>
        public Vector3 OpenSide
        {
            get
            {
                float yaw = closedYaw * MathF.PI / 180.0f;
                return new Vector3(-MathF.Sin(yaw), 0.0f, -MathF.Cos(yaw)) * MathF.Sign(OpenAngle);
            }
        }

        static Player? player;

        // Somebody alive whom the leaf would touch on its next step, on the way it turns (degrees as OnSwing's)
        bool SomebodyAhead(float now, float next)
        {
            if (player == null || !player.IsAlive)
                player = Scene.FindEntityByName("Player") as Player;
            if (player != null && !player.IsDead && Meets(player.WorldPosition, now, next))
                return true;
            foreach (Guard guard in Guard.All)
                if (!guard.IsDead && Meets(guard.WorldPosition, now, next))
                    return true;
            return false;
        }

        bool Meets(Vector3 feet, float now, float next)
        {
            OnSwing(feet, out float degrees, out float reach);
            float ahead = next > now ? degrees - now : now - degrees; // (behind the leaf: under 0)
            if (reach <= 0.0f || ahead <= 0.0f)
                return false;
            // Past where it stops, and clear of it there (on the other side of the shut door): not in its way
            float distance = Flat(feet, Hinge), past = next > now ? degrees - MathF.Abs(OpenAngle) : -degrees;
            if (past > 0.0f && (past >= 90.0f || distance * MathF.Sin(past * MathF.PI / 180.0f) > BodyRadius))
                return false;
            // (sooner than it touches: the leaf's half thickness and the characters' own margin)
            const float Clear = BodyRadius + 0.12f;
            float stop = distance <= Clear ? 90.0f : MathF.Asin(Clear / distance) * 180.0f / MathF.PI;
            return ahead < stop + MathF.Abs(next - now);
        }

        /// <summary>
        /// The most meters per second for somebody who walks a path (a guard) so that they don't walk into a leaf that is
        /// still opening toward them: they reach the place it swings over when it is open. float.MaxValue: no such door in
        /// the next meters.
        /// </summary>
        public static float SpeedFor(Vector3 position, NavPath? path, float ahead = 3.5f)
        {
            float most = float.MaxValue, walked = 0.0f;
            if (path == null)
                return most;
            for (int i = 1; i < path.Corners.Length && walked < ahead; i++)
            {
                Vector3 a = path.Corners[i - 1], b = path.Corners[i];
                foreach (Door door in All)
                {
                    float left = MathF.Abs(door.OpenAngle) - MathF.Abs(door.angle);
                    if (door.Locked || left <= 1.0f || !door.OpensToward(position) || !door.Crosses(a, b))
                        continue;
                    float free = walked + Flat(a, door.Middle) - (door.Width + BodyRadius + 0.05f);
                    most = MathF.Min(most, MathF.Max(0.0f, free) / (left / door.Speed));
                }
                walked += Vector3.Distance(a, b);
            }
            return most;
        }

        /// <summary>
        /// An open leaf stands across the next meters of a path (the navmesh doesn't know the leaves; a path may come along
        /// the wall from the hinge's side): the place past its free end to walk to first. False: none does.
        /// </summary>
        public static bool AroundLeaf(Vector3 position, NavPath? path, float ahead, out Vector3 way)
        {
            way = default;
            if (path == null)
                return false;
            float walked = 0.0f;
            for (int i = 1; i < path.Corners.Length && walked < ahead; i++)
            {
                Vector3 a = i == 1 ? position : path.Corners[i - 1], b = path.Corners[i];
                float length = Flat(a, b);
                if (length > ahead - walked)
                    b = a + (b - a) * ((ahead - walked) / length);
                walked += length;
                foreach (Door door in All)
                {
                    float turned = MathF.Abs(door.angle) * MathF.PI / 180.0f;
                    if (turned < 0.8f || Flat(door.Hinge, a) > ahead + door.Width + 1.0f || MathF.Abs(door.Hinge.Y - a.Y) > 1.5f)
                        continue;
                    Vector3 leaf = door.Along * MathF.Cos(turned) + door.OpenSide * MathF.Sin(turned);
                    if (!Cross(a, b, door.Hinge, door.Hinge + leaf * (door.Width + 0.2f)))
                        continue;
                    way = door.Hinge + leaf * (door.Width + BodyRadius + 0.12f);
                    way.Y = position.Y;
                    return true;
                }
            }
            return false;
        }

        // Two lines on the ground that cross
        static bool Cross(Vector3 a, Vector3 b, Vector3 c, Vector3 d)
        {
            static float Side(Vector3 p, Vector3 q, Vector3 r) => (q.X - p.X) * (r.Z - p.Z) - (q.Z - p.Z) * (r.X - p.X);
            return Side(a, b, c) * Side(a, b, d) < 0.0f && Side(c, d, a) * Side(c, d, b) < 0.0f;
        }

        static float Flat(Vector3 a, Vector3 b) => new Vector2(a.X - b.X, a.Z - b.Z).Length();

        /// <summary>
        /// For whoever walks a path on the navmesh (a guard, Phase 5): opens the shut doors its next meters (ahead) go
        /// through (position: where it is; the path from its feet, NavAgent.Path). Doors it only passes by stay as they are.
        /// True when one of them is locked (it can't go on: the path was made before the lock). tooClose: a shut door it
        /// can't open, as it stands where the leaf would swing: it has to step back.
        /// </summary>
        public static bool OpenAlong(Vector3 position, NavPath? path, out Door? tooClose, float ahead = 2.5f)
        {
            tooClose = null;
            if (path == null || path.Corners.Length < 2)
                return false;
            bool locked = false;
            float left = ahead;
            for (int i = 1; i < path.Corners.Length && left > 0.0f; i++)
            {
                Vector3 a = path.Corners[i - 1], b = path.Corners[i];
                float length = Vector3.Distance(a, b);
                if (length > left)
                    b = a + (b - a) * (left / length);
                left -= length;
                foreach (Door door in All)
                    if (!door.IsOpen && door.Crosses(a, b))
                    {
                        if (door.Locked)
                            locked = true;
                        else if (door.InWay(position))
                            tooClose = door;
                        else
                            door.SetOpen(true);
                    }
            }
            return locked;
        }

        /// <summary>A walk from a to b (on the floor) goes through this leaf's doorway: the lines cross, seen from above.</summary>
        public bool Crosses(Vector3 a, Vector3 b)
        {
            if (MathF.Abs(a.Y - Hinge.Y) > 1.5f && MathF.Abs(b.Y - Hinge.Y) > 1.5f)
                return false; // another floor
            Vector2 p = new(a.X, a.Z), r = new(b.X - a.X, b.Z - a.Z);
            Vector2 q = new(Hinge.X, Hinge.Z), s = new(Along.X * Width, Along.Z * Width);
            float denominator = r.X * s.Y - r.Y * s.X;
            if (MathF.Abs(denominator) < 1e-6f)
                return false; // along the wall
            Vector2 qp = q - p;
            float t = (qp.X * s.Y - qp.Y * s.X) / denominator, u = (qp.X * r.Y - qp.Y * r.X) / denominator;
            return t >= 0.0f && t <= 1.0f && u >= 0.0f && u <= 1.0f;
        }

        /// <summary>Opens or closes it, and its partner.</summary>
        public void SetOpen(bool open)
        {
            if (Locked && open)
                return;
            SwingTo(open, sound: true);
            partner?.SwingTo(open, sound: false);
            Log.Info($"{Name}: {(open ? "open" : "closed")}");
        }

        void SwingTo(bool open, bool sound)
        {
            if (open == IsOpen)
                return;
            held = 0.0f;
            if (open)
            {
                target = OpenAngle;
                closeSound = false;
                if (sound)
                    Audio.PlayOneShot(OpenSound, Middle + new Vector3(0, 1, 0), Volume);
            }
            else
            {
                target = 0.0f;
                closeSound = sound;
            }
        }

        /// <summary>Locks or unlocks it (a locked door shuts first); the navmesh's paths follow at once.</summary>
        public void SetLocked(bool locked)
        {
            if (locked && IsOpen)
                SetOpen(false);
            Locked = locked;
            UpdateArea();
            if (partner != null)
            {
                partner.Locked = locked;
                partner.UpdateArea();
            }
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (angle == target)
                return;
            float step = Speed * dt, side = MathF.Sign(OpenAngle);
            float next = angle + Math.Clamp(target - angle, -step, step);
            // Somebody in its way: it waits for them; opening, not for long
            if (SomebodyAhead(angle * side, next * side) && (!IsOpen || held < ForceAfter))
            {
                held += dt;
                return;
            }
            angle = next;
            EulerAngles = new Vector3(0.0f, closedYaw + angle, 0.0f);
            if (angle == target && closeSound)
            {
                closeSound = false;
                Audio.PlayOneShot(CloseSound, Middle + new Vector3(0, 1, 0), Volume);
            }
        }
    }
}
