using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>The gun a guard carries (Phase 5.1: the user, most the rifle, some the pistol).</summary>
    public enum GuardWeapon
    {
        Rifle,
        Pistol,
    }

    /// <summary>What a guard is doing (Phase 5.1: its patrol; 5.2: what it noticed and the fight, GuardBrain.cs).</summary>
    public enum GuardState
    {
        /// <summary>Walking to its route's next point.</summary>
        Patrol,
        /// <summary>Standing at a point (its wait), looking around.</summary>
        Waiting,
        /// <summary>Taking a lift to another floor: to it, calling it, on, up or down, off.</summary>
        Lift,
        /// <summary>Noticed something (a glimpse, a step): stops and looks there.</summary>
        Suspicious,
        /// <summary>Walks over to see what it noticed, looks round there.</summary>
        Investigate,
        /// <summary>Lost the player, or heard shots: runs to the place, looks round, walks about it.</summary>
        Search,
        /// <summary>Sure of the player: aims, shoots, closes in, chases.</summary>
        Combat,
        Dead,
    }

    /// <summary>
    /// A guard (docs/games/Shooter_Plan.html, Phase 5.1), made from the Guard prefab: the player's body in the guards'
    /// colors (Body: Soldier_Guard, Guard.manim), its gun in the right hand (BodyRifle, BodyPistol: Weapon picks), hitboxes
    /// on its bones (Hitbox scripts, Owner this) and a Character with a Nav Agent. It walks its Route's points in turn
    /// (back and forth unless the route loops), stands at each for the point's wait looking left and right, opens the doors
    /// its path goes through (Door.OpenAlong) and takes a lift where its path does: to the lift's door, calling it when it
    /// is away, onto the platform and off at the other end as the player does (the agent hands its character over:
    /// NavAgent.IsControlled; the Nav Link's straight carry up the wall is never used). Out of health it falls (Death), its
    /// capsule leaves the world (the body lies where it fell; the hitboxes stay), and its gun drops (DroppedRifle,
    /// DroppedPistol: an ammo pickup with the gun). Phase 5.2: its senses and the fight (GuardBrain.cs).
    /// </summary>
    public partial class Guard : Entity, IDamageable
    {
        public Entity? Body;
        public Entity? Route;
        public GuardWeapon Weapon = GuardWeapon.Rifle;
        public Entity? BodyRifle, BodyPistol;
        public Prefab? DroppedRifle, DroppedPistol;

        public float MaxHealth = 100.0f;

        /// <summary>
        /// Walking its route (true), or standing where it is, looking around (off duty: the mission's quiet guards until the
        /// alarm, Phase 7; the test player's sections that aren't about the guards). Changes at any time.
        /// </summary>
        public bool OnDuty = true;

        /// <summary>Meters per second on its patrol, and the walk clip's own (Walk_Loop's feet).</summary>
        public float WalkSpeed = 1.1f, WalkClipSpeed = 0.86f;

        /// <summary>Degrees per second it turns.</summary>
        public float TurnSpeed = 300.0f;

        /// <summary>At a point with a wait: degrees it looks to each side, and the seconds of a look left and right.</summary>
        public float LookAround = 55.0f, LookSeconds = 6.0f;

        /// <summary>Seconds between tries when it can't reach a point (the way shut).</summary>
        public float RetrySeconds = 1.5f;

        /// <summary>Seconds a lift's step may take before it gives up on the lift (someone keeps sending it away).</summary>
        public float LiftPatience = 40.0f;

        static readonly List<Guard> all = new();

        /// <summary>The scene's guards (alive or not).</summary>
        public static IReadOnlyList<Guard> All
        {
            get
            {
                all.RemoveAll(g => !g.IsAlive);
                return all;
            }
        }

        public float Health { get; private set; }
        public GuardState State { get; private set; } = GuardState.Patrol;
        public bool IsDead => State == GuardState.Dead;

        /// <summary>The route's point it walks to (or stands at).</summary>
        public int NextPoint => next;

        /// <summary>Points reached, lift rides made, doors opened since the start (a test reads them).</summary>
        public int PointsReached { get; private set; }
        public int LiftRides { get; private set; }
        public int DoorsOpened { get; private set; }

        /// <summary>Hits taken, and the last one's place on the body (its hitbox's zone).</summary>
        public int Hits { get; private set; }
        public string LastZone { get; private set; } = "";

        /// <summary>The gun it dropped dying (an ammo pickup), null before.</summary>
        public Entity? DroppedGun { get; private set; }

        /// <summary>The lift's step while State is Lift (ToLift, Calling, Boarding, Riding, Leaving), else "".</summary>
        public string LiftStepName => State == GuardState.Lift ? liftStep.ToString() : "";

        /// <summary>The lift it is taking (State Lift), or null.</summary>
        public Lift? RidingLift => State == GuardState.Lift ? lift : null;

        /// <summary>Where its patrol takes it now (the point, or the lift's spot on the way).</summary>
        public Vector3 Goal { get; private set; }

        /// <summary>Its heading (degrees, as EulerAngles.Y).</summary>
        public float Heading => heading;

        enum LiftStep { ToLift, Calling, Boarding, Riding, Leaving }

        NavAgent agent = null!;
        CharacterController character = null!;
        Animator? animator;
        Route? route;
        int next, step = 1;
        bool started, offDuty;
        float waiting, waited, waitTotal, lookBase, retry;
        float heading;
        float doorCheck;
        string gait = "";

        Lift? lift;
        int liftFrom, liftTo;
        LiftStep liftStep;
        Vector3 afterLift;
        float liftTimer;

        protected override void OnCreate()
        {
            agent = GetComponent<NavAgent>() ?? throw new InvalidOperationException($"{Name} needs a Nav Agent for Guard");
            character = GetComponent<CharacterController>() ?? throw new InvalidOperationException($"{Name} needs a Character for Guard");
            animator = Body?.GetComponent<Animator>();
            if (animator == null)
                Log.Warn($"{Name}: no Body with an Animator, the guard won't move its limbs");
            route = Route?.GetComponent<Route>();
            if (Route != null && route == null)
                Log.Warn($"{Name}: its Route has no Route component");
            Health = MaxHealth;
            heading = EulerAngles.Y;
            lookBase = heading;
            all.Add(this);
            MapMarks.Add(this); // (the HUD's map: a guard's mark)
            ShowWeapon();
            StartBrain();
        }

        void ShowWeapon()
        {
            bool rifle = Weapon == GuardWeapon.Rifle;
            SetVisible(BodyRifle, rifle);
            SetVisible(BodyPistol, !rifle);
            upper = rifle ? "Ready" : "PistolReady";
            animator?.Play(upper, 0.0f, "UpperBody");
        }

        protected override void OnUpdate(float dt) => DrawDebug(dt);

        static void SetVisible(Entity? entity, bool visible)
        {
            Model? model = entity?.GetComponent<Model>();
            if (model != null)
                model.Visible = visible;
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (IsDead || !Navigation.IsReady)
                return;
            // Phase 5.2: what it sees and hears, what it makes of it; noticing something it leaves its patrol (on or off duty)
            Sense(dt);
            React();
            if (InAlert)
            {
                Think(dt);
                if (InAlert)
                {
                    OpenDoorsOnWay(dt);
                    Face(dt);
                    Animate();
                    return;
                }
            }
            // Off duty: it stops where it is (a lift's ride is finished first); back on, its route from the point it was going to
            if (!OnDuty && State != GuardState.Lift && !offDuty)
            {
                offDuty = true;
                agent.Stop();
                StandAndLook();
                waiting = waitTotal = float.MaxValue;
            }
            if (offDuty)
            {
                if (!OnDuty)
                {
                    waited += dt;
                    Face(dt);
                    Animate();
                    return;
                }
                offDuty = false;
                if (started && route != null && route.Count > 0)
                    GoTo(route.GetPoint(next));
            }
            if (!started)
            {
                started = true;
                if (route != null && route.Count > 0)
                    GoTo(route.GetPoint(next));
                else
                    State = GuardState.Waiting; // a post: it stands where it was put, looking around
            }

            switch (State)
            {
                case GuardState.Patrol:
                    Patrol(dt);
                    break;
                case GuardState.Waiting:
                    Wait(dt);
                    break;
                case GuardState.Lift:
                    TakeLift(dt);
                    break;
            }

            OpenDoorsOnWay(dt);
            Face(dt);
            Animate();
        }

        // The doors its next meters go through open as it comes (a locked one: its path goes round already)
        void OpenDoorsOnWay(float dt)
        {
            doorCheck -= dt;
            if (doorCheck <= 0.0f && agent.HasPath && !agent.IsControlled)
            {
                doorCheck = 0.25f;
                int before = CountOpenDoors();
                Door.OpenAlong(WorldPosition, agent.Path);
                DoorsOpened += Math.Max(0, CountOpenDoors() - before);
            }
        }

        static int CountOpenDoors()
        {
            int open = 0;
            foreach (Door door in Door.All)
                if (door.IsOpen)
                    open++;
            return open;
        }

        // ------------------------------------------------------------------------------------------------- the patrol

        /// <summary>Walks to a place: by the lift when its way takes one, else along the navmesh.</summary>
        void GoTo(Vector3 point)
        {
            retry = 0.0f;
            Lift? onWay = LiftOnWay(FeetPosition, point, out int from);
            if (onWay != null)
            {
                lift = onWay;
                liftFrom = from;
                liftTo = 1 - from;
                afterLift = point;
                liftStep = LiftStep.ToLift;
                liftTimer = 0.0f;
                State = GuardState.Lift;
                Goal = WaitingSpot(onWay, from);
                agent.Speed = WalkSpeed;
                agent.SetDestination(Goal);
                Log.Info($"{Name}: to {onWay.Name} ({(from == 0 ? "up" : "down")})");
                return;
            }
            State = GuardState.Patrol;
            Goal = point;
            agent.Speed = WalkSpeed;
            agent.SetDestination(point);
        }

        Vector3 FeetPosition => WorldPosition;

        void Patrol(float dt)
        {
            // There already (its first point where it was put): the agent has no way to walk
            Vector3 left = Goal - FeetPosition;
            if (Flat(left).Length() < 0.35f && MathF.Abs(left.Y) < 0.6f && agent.HasPath)
                agent.Stop();
            if (agent.HasPath || agent.IsPathPending)
                return;
            // As near as it got: a closed way (a door locked after the path was made). Wait, then again
            if (agent.IsPathPartial && Flat(Goal - FeetPosition).Length() > 1.0f)
            {
                retry += dt;
                if (retry >= RetrySeconds)
                    GoTo(Goal);
                return;
            }
            PointsReached++;
            StandAndLook();
            waitTotal = route != null && route.Count > 0 ? route.GetWait(next) : 0.0f;
            waiting = waitTotal;
            Advance();
        }

        void StandAndLook()
        {
            State = GuardState.Waiting;
            waited = 0.0f;
            lookBase = heading;
        }

        // The next point: round when the route loops, else back and forth
        void Advance()
        {
            if (route == null || route.Count < 2)
                return;
            int count = route.Count;
            if (route.Loop)
            {
                next = (next + 1) % count;
                return;
            }
            if (next + step < 0 || next + step >= count)
                step = -step;
            next += step;
        }

        void Wait(float dt)
        {
            waited += dt;
            if (route == null || route.Count == 0)
            {
                waitTotal = float.MaxValue; // a post: looks around for good
                return;
            }
            waiting -= dt;
            if (waiting <= 0.0f)
                GoTo(route.GetPoint(next));
        }

        // ------------------------------------------------------------------------------------------------- the lift

        /// <summary>
        /// The lift whose Nav Link a path from here to there takes (two corners at its ends), and the end it gets on at
        /// (0 the foot, 1 the top); null when the path takes none.
        /// </summary>
        static Lift? LiftOnWay(Vector3 from, Vector3 to, out int level)
        {
            level = 0;
            NavPath? path = Navigation.FindPath(from, to);
            if (path == null || path.Corners.Length < 2)
                return null;
            foreach (Lift candidate in Lift.All)
            {
                NavLink? link = candidate.Link?.GetComponent<NavLink>();
                if (link == null)
                    continue;
                Vector3 start = link.Start, end = link.End;
                for (int i = 0; i + 1 < path.Corners.Length; i++)
                {
                    Vector3 a = path.Corners[i], b = path.Corners[i + 1];
                    if ((Near(a, start) && Near(b, end)) || (Near(a, end) && Near(b, start)))
                    {
                        level = a.Y < b.Y ? 0 : 1;
                        return candidate;
                    }
                }
            }
            return null;
        }

        static bool Near(Vector3 a, Vector3 b) => Flat(a - b).Length() < 0.8f && MathF.Abs(a.Y - b.Y) < 0.6f;

        static Vector2 Flat(Vector3 v) => new(v.X, v.Z);

        /// <summary>Where it waits for the lift at an end: in front of the platform's entry at the foot, on the landing at the top.</summary>
        static Vector3 WaitingSpot(Lift lift, int level)
        {
            if (level == 1 && lift.Link?.GetComponent<NavLink>() is NavLink link)
                return link.Start.Y > link.End.Y ? link.Start : link.End;
            return lift.Ground(Lift.EntryOut);
        }

        void TakeLift(float dt)
        {
            if (lift == null)
            {
                GoTo(afterLift);
                return;
            }
            liftTimer += dt;
            if (liftTimer > LiftPatience)
            {
                Log.Warn($"{Name}: gave up on {lift.Name} ({liftStep}): walking on");
                agent.IsControlled = false;
                lift = null;
                return;
            }
            Vector3 feet = FeetPosition;
            switch (liftStep)
            {
                case LiftStep.ToLift:
                    if (agent.HasPath || agent.IsPathPending)
                        return;
                    liftStep = LiftStep.Calling;
                    liftTimer = 0.0f;
                    break;

                case LiftStep.Calling:
                    // As the call panel does: it comes when it is away and idle
                    if (lift.Moving)
                        return;
                    if (lift.Level != liftFrom)
                    {
                        lift.Send(liftFrom);
                        return;
                    }
                    agent.IsControlled = true;
                    liftStep = LiftStep.Boarding;
                    liftTimer = 0.0f;
                    break;

                case LiftStep.Boarding:
                    if (lift.Moving && !lift.IsStoodOn(feet))
                    {
                        // Sent away before it got on (the player): back to waiting for it
                        Halt();
                        agent.IsControlled = false;
                        liftStep = LiftStep.ToLift;
                        agent.SetDestination(WaitingSpot(lift, liftFrom));
                        return;
                    }
                    if (WalkTo(lift.OnPlatform(Lift.Middle), 0.12f, dt))
                    {
                        if (!lift.Moving)
                            lift.Send(liftTo);
                        liftStep = LiftStep.Riding;
                        liftTimer = 0.0f;
                    }
                    break;

                case LiftStep.Riding:
                    Halt();
                    if (lift.Moving)
                        return;
                    if (lift.Level != liftTo)
                    {
                        lift.Send(liftTo); // stopped at the wrong end (sent back): again
                        return;
                    }
                    liftStep = LiftStep.Leaving;
                    liftTimer = 0.0f;
                    break;

                case LiftStep.Leaving:
                    if (WalkTo(WaitingSpot(lift, liftTo), 0.25f, dt))
                    {
                        Halt();
                        agent.IsControlled = false;
                        LiftRides++;
                        Log.Info($"{Name}: off {lift.Name} at the {(liftTo == 1 ? "top" : "foot")}");
                        lift = null;
                        GoTo(afterLift);
                    }
                    break;
            }
        }

        /// <summary>The character walked by the script (the agent handed it over): toward target, true once within reach.</summary>
        bool WalkTo(Vector3 target, float reach, float dt)
        {
            Vector2 offset = Flat(target - FeetPosition);
            float distance = offset.Length();
            if (distance <= reach)
            {
                Halt();
                return true;
            }
            float speed = MathF.Min(WalkSpeed, 0.5f + distance * 2.0f); // slower as it gets there
            Vector2 across = offset / distance * speed;
            character.Move(new Vector3(across.X, Fall(dt), across.Y));
            return false;
        }

        void Halt() => character.Move(new Vector3(0.0f, Fall(dt: Time.FixedDeltaTime), 0.0f));

        // No gravity of its own while the script moves it: on the ground (a platform too) none, in the air the world's
        float Fall(float dt) => character.IsGrounded ? 0.0f : character.Velocity.Y - 9.81f * dt;

        // ------------------------------------------------------------------------------------------------- the body

        // Toward where it walks (over the ground: on a lift, not the lift's motion); standing at a point, left and right
        void Face(float dt)
        {
            Vector3 moving = character.Velocity - character.GroundVelocity;
            Vector2 across = Flat(moving);
            float target = heading;
            Vector3? facePoint = FacePoint();
            Vector2 toPoint = facePoint.HasValue ? Flat(facePoint.Value - WorldPosition) : Vector2.Zero;
            if (toPoint.LengthSquared() > 0.01f)
            {
                target = MathF.Atan2(-toPoint.X, -toPoint.Y) * 180.0f / MathF.PI; // (the player, a clue: Phase 5.2)
                lookBase = target;
            }
            else if (across.LengthSquared() > 0.04f)
            {
                target = MathF.Atan2(-across.X, -across.Y) * 180.0f / MathF.PI; // (the entity faces -Z at 0)
                lookBase = target;
            }
            else if (LookingRound)
            {
                float t = waited / MathF.Max(1.0f, LookSeconds);
                float ease = MathF.Min(1.0f, waited / 1.5f); // from where it looked as it arrived
                target = lookBase + LookAround * ease * MathF.Sin(t * 2.0f * MathF.PI);
            }
            float turn = ((target - heading) % 360.0f + 540.0f) % 360.0f - 180.0f;
            float most = TurnSpeed * dt;
            heading += Math.Clamp(turn, -most, most);
            EulerAngles = new Vector3(0.0f, heading, 0.0f);
        }

        void Animate()
        {
            if (animator == null)
                return;
            float speed = Flat(character.Velocity - character.GroundVelocity).Length();
            string wanted = speed < 0.15f ? "Idle" : speed < 2.0f ? "Walk" : "Run";
            if (wanted != gait)
            {
                animator.Play(wanted, 0.2f);
                gait = wanted;
            }
            if (wanted == "Walk")
                animator.SetFloat("Rate", Math.Clamp(speed / WalkClipSpeed, 0.5f, 2.0f));
            else if (wanted == "Run")
                animator.SetFloat("Rate", Math.Clamp(speed / RunClipSpeed, 0.6f, 1.6f));
            AnimateUpper();
        }

        // ------------------------------------------------------------------------------------------------- damage

        public void TakeDamage(in DamageInfo damage)
        {
            if (IsDead)
                return;
            Hits++;
            LastZone = damage.Zone;
            Health = MathF.Max(0.0f, Health - damage.Amount);
            if (Health <= 0.0f)
                Die(damage);
            else
                Provoked(damage);
        }

        void Die(in DamageInfo damage)
        {
            Log.Info($"{Name}: dead ({damage.Zone} hit, {damage.Amount:0} damage)");
            bool riding = State == GuardState.Lift && lift != null && lift.IsStoodOn(FeetPosition);
            State = GuardState.Dead;
            agent.Stop();
            agent.IsControlled = false;
            animator?.Play("Death", 0.1f);
            animator?.Play("Death", 0.1f, "UpperBody");
            // Its capsule out of the world: nothing walks into where it stood (on a lift's platform it stays on it)
            if (!riding)
                character.Enabled = false;
            else
                Halt();
            DropGun();
        }

        void DropGun()
        {
            bool rifle = Weapon == GuardWeapon.Rifle;
            Entity? held = rifle ? BodyRifle : BodyPistol;
            Prefab? dropped = rifle ? DroppedRifle : DroppedPistol;
            SetVisible(held, false);
            if (dropped == null)
                return;
            // On the floor beside it, on the gun's side, turned across its way; the first of a few places and turns where all
            // of the gun lies clear of the walls (Phase 5.2, the user: a dropped rifle lay half in a wall)
            float back = rifle ? 0.40f : 0.08f, ahead = rifle ? 0.70f : 0.22f; // (the model's length behind and before its origin)
            (Vector3 Offset, float Turn)[] tries =
            {
                (new(0.45f, 0.0f, -0.3f), 70.0f), (new(0.45f, 0.0f, -0.3f), -20.0f), (new(-0.45f, 0.0f, -0.3f), 70.0f),
                (new(0.0f, 0.0f, -0.6f), 90.0f), (new(0.0f, 0.0f, 0.5f), 90.0f), (new(0.45f, 0.0f, 0.3f), 160.0f),
                (new(-0.45f, 0.0f, 0.3f), -20.0f), (new(0.0f, 0.0f, 0.0f), 0.0f),
            };
            Quaternion facing = Quaternion.CreateFromYawPitchRoll(heading * MathF.PI / 180.0f, 0.0f, 0.0f);
            Vector3 feet = FeetPosition;
            Vector3 at = feet;
            float yaw = heading + 70.0f;
            foreach (var (offset, turn) in tries)
            {
                Vector3 spot = feet + Vector3.Transform(offset, facing);
                float spotYaw = heading + turn;
                if (GunFits(feet, spot, spotYaw, back, ahead))
                {
                    at = spot;
                    yaw = spotYaw;
                    break;
                }
            }
            if (Physics.Raycast(at + new Vector3(0.0f, 0.8f, 0.0f), -Vector3.UnitY, 3.0f, out RaycastHit floor, PhysicsLayers.Static | PhysicsLayers.Dynamic))
                at = floor.Point;
            DroppedGun = Scene.Instantiate(dropped, at, Quaternion.CreateFromYawPitchRoll(yaw * MathF.PI / 180.0f, 0.0f, 0.0f));
        }

        // The way from its feet to the spot is clear, and the gun's length there (its model's X turned by yaw, from back
        // behind its origin to ahead before it), a little over the floor, touches no wall
        bool GunFits(Vector3 feet, Vector3 spot, float yawDegrees, float back, float ahead)
        {
            Vector3 up = new(0.0f, 0.15f, 0.0f);
            Vector3 toSpot = spot - feet;
            float reach = toSpot.Length();
            if (reach > 0.01f && Physics.Raycast(feet + up, toSpot / reach, reach, out _, PhysicsLayers.Static, this))
                return false;
            Vector3 along = Vector3.Transform(Vector3.UnitX, Quaternion.CreateFromYawPitchRoll(yawDegrees * MathF.PI / 180.0f, 0.0f, 0.0f));
            const float Margin = 0.05f;
            return !Physics.Raycast(spot + up, along, ahead + Margin, out _, PhysicsLayers.Static, this) &&
                   !Physics.Raycast(spot + up, -along, back + Margin, out _, PhysicsLayers.Static, this);
        }
    }
}
