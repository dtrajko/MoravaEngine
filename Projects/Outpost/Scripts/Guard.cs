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

        /// <summary>
        /// The fast walk's speed (Soldier_Locomotion's Walk_Fast_Loop, make_fast_walk.py), and the most a guard walks fast
        /// before it runs (Phase 7.1: so the floaty jog was rare; Phase 7.1.3: under the run's 4.2 m/s, Mixamo's run now).
        /// </summary>
        public float FastWalkClipSpeed = 3.0f, FastWalkMost = 3.6f;

        /// <summary>Degrees per second it turns.</summary>
        public float TurnSpeed = 300.0f;

        /// <summary>At a point with a wait: degrees it looks to each side, and the seconds of a look left and right.</summary>
        public float LookAround = 55.0f, LookSeconds = 6.0f;

        /// <summary>Seconds between tries when it can't reach a point (the way shut).</summary>
        public float RetrySeconds = 1.5f;

        /// <summary>Seconds a lift's step may take before it gives up on the lift (someone keeps sending it away).</summary>
        public float LiftPatience = 40.0f;

        /// <summary>
        /// The easiest difficulty it is there on (Phase 5.4: the difficulty changes the guards' numbers): on an easier one it
        /// leaves the level at its start.
        /// </summary>
        public GameDifficulty MinDifficulty = GameDifficulty.Easy;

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
        bool started, offDuty, absent;
        float waiting, waited, waitTotal, lookBase, retry;
        float heading;
        float doorCheck;
        string gait = "";

        Lift? lift;
        int liftFrom, liftTo;
        LiftStep liftStep;
        Vector3 afterLift;
        float liftTimer, liftSpeed;
        GuardState liftResume = GuardState.Patrol; // (the state it goes on in once off the lift)

        protected override void OnCreate()
        {
            if (Difficulty.Current < MinDifficulty)
            {
                Log.Info($"{Name}: only on {MinDifficulty} and harder, not on {Difficulty.Current}");
                absent = true;
                Destroy();
                return;
            }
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
            Usables.Add(this);  // (Phase 11.3: dead, its body is dragged: GuardBody.cs)
            ShowWeapon();
            StartBrain();
            StartFlashlight();
        }

        void ShowWeapon()
        {
            bool rifle = Weapon == GuardWeapon.Rifle;
            SetVisible(BodyRifle, rifle);
            SetVisible(BodyPistol, !rifle);
            upper = rifle ? "Ready" : "PistolReady";
            animator?.Play(upper, 0.0f, "UpperBody");
        }

        /// <summary>
        /// Seconds the guards' scripts took (OnUpdate and OnFixedUpdate, all guards) since the start of the run (Phase 5.4:
        /// the budget with 25 guards; the test reads it over a while and divides by the frames).
        /// </summary>
        public static double ScriptSeconds => scriptTicks / (double)System.Diagnostics.Stopwatch.Frequency;

        static long scriptTicks;

        /// <summary>
        /// The guards' scripts' seconds by part since the start of the run (Phase 5.4's budget): their senses (the looks'
        /// rays, hearing), the brain (thinking, the fight, cover), the doors on their way, facing and the animator.
        /// </summary>
        public static readonly string[] ScriptParts = { "senses", "brain", "doors", "face and animate" };
        public static double PartSeconds(int part) => partTicks[part] / (double)System.Diagnostics.Stopwatch.Frequency;

        static readonly long[] partTicks = new long[4];

        static long Lap(int part, long since)
        {
            long now = System.Diagnostics.Stopwatch.GetTimestamp();
            partTicks[part] += now - since;
            return now;
        }

        protected override void OnUpdate(float dt)
        {
            if (absent)
                return;
            long start = System.Diagnostics.Stopwatch.GetTimestamp();
            UpdateFall(dt);
            UpdateFlashlight();
            DrawDebug(dt);
            scriptTicks += System.Diagnostics.Stopwatch.GetTimestamp() - start;
        }

        static void SetVisible(Entity? entity, bool visible)
        {
            Model? model = entity?.GetComponent<Model>();
            if (model != null)
                model.Visible = visible;
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (absent || IsDead || !Navigation.IsReady)
                return;
            long start = System.Diagnostics.Stopwatch.GetTimestamp();
            Step(dt);
            scriptTicks += System.Diagnostics.Stopwatch.GetTimestamp() - start;
        }

        void Step(float dt)
        {
            sinceFireHeld += dt;
            // Phase 5.2: what it sees and hears, what it makes of it; noticing something it leaves its patrol (on or off duty)
            long mark = System.Diagnostics.Stopwatch.GetTimestamp();
            Sense(dt);
            mark = Lap(0, mark);
            if (StepBackFromDoor(dt))
            {
                if (aroundLeaf != null)
                    Face(dt);
                Animate();
                return;
            }
            React();
            if (InAlert)
            {
                Think(dt);
                mark = Lap(1, mark);
                if (InAlert)
                {
                    OpenDoorsOnWay(dt);
                    mark = Lap(2, mark);
                    Face(dt);
                    Animate();
                    Lap(3, mark);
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

        // The doors its next meters go through open as it comes (a locked one: its path goes round already). One that opens
        // toward it (the user, 2026-12-26: a door always opens the same way): from a little farther when it runs, and it
        // slows down so that it gets there when the door is open; standing too close to open it, it steps back first
        void OpenDoorsOnWay(float dt)
        {
            if (agent.Speed != doorSpeed)
                ownSpeed = agent.Speed; // (set by what it does now: a walk, a run)
            doorCheck -= dt;
            if ((doorCheck > 0.0f && doorSpeed < 0.0f) || agent.IsControlled)
                return;
            NavPath? path = agent.HasPath ? agent.Path : null;
            float ahead = 2.5f + MathF.Max(0.0f, ownSpeed - 1.5f) * 0.35f;
            if (doorCheck <= 0.0f && path != null)
            {
                doorCheck = 0.25f;
                int before = CountOpenDoors();
                Door.OpenAlong(WorldPosition, path, out Door? tooClose, ahead);
                DoorsOpened += Math.Max(0, CountOpenDoors() - before);
                if (tooClose != null)
                {
                    backFrom = tooClose;
                    backSeconds = 0.0f;
                    backGoal = agent.Destination;
                    agent.IsControlled = true;
                    return;
                }
                // An open leaf across its way: past the leaf's end first
                if (Door.AroundLeaf(WorldPosition, path, 0.8f + ownSpeed * 0.25f, out Vector3 past))
                {
                    aroundLeaf = past;
                    backSeconds = 0.0f;
                    backGoal = agent.Destination;
                    agent.IsControlled = true;
                    return;
                }
            }
            float most = Door.SpeedFor(WorldPosition, path, ahead + 1.0f);
            if (most < ownSpeed)
                agent.Speed = doorSpeed = MathF.Max(most, 0.05f);
            else if (doorSpeed >= 0.0f)
            {
                agent.Speed = ownSpeed;
                doorSpeed = -1.0f;
            }
        }

        float ownSpeed, doorSpeed = -1.0f; // its speed without a door to wait for; the slower one now (under 0: none)
        Door? backFrom;                    // the door it steps back from to open it
        Vector3? aroundLeaf;               // the end of an open leaf it walks round
        float backSeconds;                 // seconds it has done so
        Vector3 backGoal;                  // where it was going

        /// <summary>Times it stepped back from a door to open it, walked round an open one (a test reads them).</summary>
        public int DoorStepsBack { get; private set; }
        public int LeavesRounded { get; private set; }

        // Too close to a door that opens toward it: back, out of its swing (no room behind it: not for long, the door then
        // pushes it aside); then the door opens and it goes on to where it was going. True while it does
        bool StepBackFromDoor(float dt)
        {
            if (aroundLeaf is Vector3 past)
            {
                backSeconds += dt;
                bool going = agent.IsControlled;
                if (going && backSeconds < 2.0f && !WalkTo(past, 0.15f, dt, MathF.Max(ownSpeed, WalkSpeed)))
                    return true;
                aroundLeaf = null;
                if (going)
                {
                    LeavesRounded++;
                    agent.IsControlled = false;
                    agent.SetDestination(backGoal);
                }
                return false;
            }
            if (backFrom == null)
                return false;
            backSeconds += dt;
            bool here = backFrom.IsAlive && !backFrom.IsOpen && agent.IsControlled;
            if (here && backSeconds < 1.5f && backFrom.InWay(WorldPosition))
            {
                Vector3 back = backFrom.OpenSide * WalkSpeed;
                character.Move(new Vector3(back.X, Fall(dt), back.Z));
                return true;
            }
            if (here)
            {
                Halt();
                backFrom.SetOpen(true);
                DoorsOpened++;
                DoorStepsBack++;
                agent.IsControlled = false;
                agent.SetDestination(backGoal);
            }
            backFrom = null;
            return false;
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
            if (StartLift(point, WalkSpeed, GuardState.Patrol, out bool refused))
                return;
            if (refused)
            {
                // (Phase 7.2.2: the lift on its way given up a while ago: it waits where it is, then tries again)
                agent.Stop();
                StandAndLook();
                waiting = waitTotal = 5.0f;
                return;
            }
            State = GuardState.Patrol;
            Goal = point;
            agent.Speed = WalkSpeed;
            agent.SetDestination(point);
        }

        /// <summary>
        /// When the way from here to point takes a lift: off to it (State Lift) at speed, afterwards on to point in the state
        /// it was in (the patrol, or the brain's: Phase 5.3, the user: a searching guard went up the wall by the lift's
        /// link). False: the way takes none, or (refused) it won't take that lift now (Phase 7.2.2: in a search or a fight
        /// another guard takes it already; or it gave the lift up a while ago).
        /// </summary>
        bool StartLift(Vector3 point, float speed, GuardState resume, out bool refused)
        {
            refused = false;
            Lift? onWay = LiftOnWay(FeetPosition, point, out int from, out int to);
            if (onWay == null)
                return false;
            if (Avoids(onWay) || (resume != GuardState.Patrol && OthersAtLift(onWay) > 0))
            {
                refused = true;
                return false;
            }
            lift = onWay;
            liftFrom = from;
            liftTo = to;
            afterLift = point;
            liftSpeed = speed;
            liftResume = resume;
            liftStep = LiftStep.ToLift;
            liftTimer = 0.0f;
            agent.IsControlled = false;
            State = GuardState.Lift;
            Goal = QueueSpot(onWay, from);
            agent.Speed = speed;
            agent.SetDestination(Goal);
            Log.Info($"{Name}: to {onWay.Name} ({(from < to ? "up" : "down")}, stop {from} to {to}{(resume == GuardState.Patrol ? "" : $", {resume}")})");
            return true;
        }

        /// <summary>Off the lift (or given up on it): on to where it was going, as it was (its patrol, its search...).</summary>
        void AfterLift()
        {
            lift = null;
            if (liftResume == GuardState.Patrol)
            {
                GoTo(afterLift);
                return;
            }
            State = liftResume;
            GoBy(afterLift, liftSpeed);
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
        /// The lift whose Nav Links a path from here to there takes, the stop it gets on at and the one it gets off at (0
        /// the foot); null when the path takes none.
        /// </summary>
        static Lift? LiftOnWay(Vector3 from, Vector3 to, out int fromLevel, out int toLevel)
        {
            fromLevel = toLevel = 0;
            NavPath? path = Navigation.FindPath(from, to);
            return path == null ? null : LiftOnPath(path.Corners, out fromLevel, out toLevel);
        }

        /// <summary>
        /// The first lift a path's corners take (two corners at the landings of stops next to each other: one of its Nav
        /// Links), and from which stop to which: its links one after another, one ride (Phase 7.3.2: the user, guards came
        /// up through the floor. Only the lift's first link was known, from the ground to its first stop over it; a way on
        /// up took its links "Link 2", "Link 3"... as ladders, the agent carried up through the slabs between).
        /// </summary>
        static Lift? LiftOnPath(Vector3[] corners, out int fromLevel, out int toLevel)
        {
            fromLevel = toLevel = 0;
            if (corners.Length < 2)
                return null;
            int[] at = new int[corners.Length];
            foreach (Lift candidate in Lift.All)
            {
                Vector3[]? landings = candidate.Landings;
                if (landings == null)
                    continue;
                for (int i = 0; i < corners.Length; i++)
                {
                    at[i] = -1;
                    for (int k = 0; k < landings.Length && at[i] < 0; k++)
                        if (Near(corners[i], landings[k]))
                            at[i] = k;
                }
                for (int i = 0; i + 1 < corners.Length; i++)
                {
                    if (at[i] < 0 || at[i + 1] < 0 || Math.Abs(at[i + 1] - at[i]) != 1)
                        continue;
                    // On along its links the same way (a corner twice at a landing: one link's end, the next one's start)
                    int way = at[i + 1] - at[i], last = i + 1;
                    while (last + 1 < corners.Length && at[last + 1] >= 0 && (at[last + 1] == at[last] || at[last + 1] == at[last] + way))
                        last++;
                    fromLevel = at[i];
                    toLevel = at[last];
                    return candidate;
                }
            }
            return null;
        }

        static bool Near(Vector3 a, Vector3 b) => Flat(a - b).Length() < 0.8f && MathF.Abs(a.Y - b.Y) < 0.6f;

        static Vector2 Flat(Vector3 v) => new(v.X, v.Z);

        /// <summary>Where it waits for the lift at a stop: in front of the platform's entry at the foot, on the landing above.</summary>
        static Vector3 WaitingSpot(Lift lift, int level)
        {
            if (level > 0 && lift.Landings is Vector3[] landings)
                return landings[Math.Min(level, landings.Length - 1)];
            return lift.Ground(Lift.EntryOut);
        }

        void TakeLift(float dt)
        {
            if (lift == null)
            {
                AfterLift();
                return;
            }
            liftTimer += dt;
            if (liftStep == LiftStep.ToLift && (agent.HasPath || agent.IsPathPending))
                liftTimer = 0.0f; // (on its way there: its patience counts at the lift)
            Vector3 feet = FeetPosition;
            // Waited too long (sent away again and again, others before it): it gives the lift up for a while (Phase
            // 7.2.2: not on its platform; before, the guard took the same lift again at once, and the crowd never left)
            float patience = liftResume == GuardState.Patrol ? LiftPatience : BrainLiftPatience;
            if (liftTimer > patience && (liftStep is LiftStep.ToLift or LiftStep.Calling ||
                                         liftStep == LiftStep.Boarding && !lift.IsStoodOn(feet)))
            {
                Log.Warn($"{Name}: gave up on {lift.Name} ({liftStep}) for {LiftAvoidSeconds:0} s");
                if (agent.IsControlled)
                    Halt();
                agent.IsControlled = false;
                GiveUpLift(lift);
                lift = null;
                return;
            }
            switch (liftStep)
            {
                case LiftStep.ToLift:
                    if (agent.HasPath || agent.IsPathPending)
                        return;
                    liftStep = LiftStep.Calling;
                    liftTimer = 0.0f;
                    break;

                case LiftStep.Calling:
                    // As the call panel does: it comes when it is away and idle; another guard getting on it or riding
                    // it: this one waits for the next trip (one rider a trip, Phase 7.2.2)
                    if (lift.Moving || LiftTaken(lift))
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
                        agent.SetDestination(QueueSpot(lift, liftFrom));
                        return;
                    }
                    // (on the platform a while and not quite at its middle: near enough)
                    if (WalkTo(lift.OnPlatform(Lift.Middle), 0.12f, dt) || liftTimer > 3.0f && lift.IsStoodOn(feet))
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
                        Log.Info($"{Name}: off {lift.Name} at {(liftTo == 0 ? "the foot" : liftTo == lift.TopLevel ? "the top" : $"stop {liftTo}")}");
                        AfterLift();
                    }
                    break;
            }
        }

        /// <summary>The character walked by the script (the agent handed it over): toward target, true once within reach.</summary>
        bool WalkTo(Vector3 target, float reach, float dt, float most = 0.0f)
        {
            Vector2 offset = Flat(target - FeetPosition);
            float distance = offset.Length();
            if (distance <= reach)
            {
                Halt();
                return true;
            }
            float speed = MathF.Min(most > 0.0f ? most : WalkSpeed, 0.5f + distance * (most > 0.0f ? 6.0f : 2.0f)); // slower as it gets there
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
            faceHold -= dt;
            if (faceHold > 0.0f)
            {
                // (just put somewhere: Teleport's heading)
            }
            else if (toPoint.LengthSquared() > 0.01f)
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
            // Phase 7.1 (the user: the guards ran "like on the Moon"): the jog's hips rise and fall 23 cm a step, and slowed
            // down to a guard's speed each step hung in the air. Up to its run (RunSpeed 3.4 m/s) a guard walks fast (Move:
            // the fast walk, 3 m/s, no flight), quickened as needed; the jog only above that, never slowed down
            bool jog = speed > (gait == "Run" ? FastWalkMost - 0.2f : FastWalkMost);
            string wanted = speed < 0.15f ? (Crouched ? "Crouch" : "Idle") : speed < 2.0f ? "Walk" : jog ? "Run" : "Move";
            if (wanted != gait)
            {
                animator.Play(wanted, 0.2f);
                gait = wanted;
            }
            if (wanted == "Walk")
                animator.SetFloat("Rate", Math.Clamp(speed / WalkClipSpeed, 0.5f, 2.0f));
            else if (wanted == "Move")
                animator.SetFloat("Rate", Math.Clamp(speed / FastWalkClipSpeed, 0.7f, 1.3f));
            else if (wanted == "Run")
                animator.SetFloat("Rate", Math.Clamp(speed / RunClipSpeed, 0.8f, 1.5f));
            AnimateUpper();
        }

        // ------------------------------------------------------------------------------------------------- damage

        /// <summary>
        /// Phase 8.3: hit and alive it flinches (HitReaction), this hard (0 to 1) at a scratch and fully from FlinchFullDamage
        /// on, and doesn't fire for FlinchSeconds; after that it fires through further hits until FlinchEvery seconds from the
        /// one that stopped it (held down by every bullet of a burst it could never fight back).
        /// </summary>
        public float FlinchLeast = 0.6f, FlinchFullDamage = 35.0f, FlinchSeconds = 0.35f, FlinchEvery = 1.5f;

        /// <summary>Flinches since the start, the last one's state of the Hit layer, and the times one stopped its fire (a test reads them).</summary>
        public int Flinches { get; private set; }
        public string LastFlinch { get; private set; } = "";
        public int FireHeld { get; private set; }

        float sinceFireHeld = 100.0f;

        public void TakeDamage(in DamageInfo damage)
        {
            if (IsDead)
                return;
            Hits++;
            LastZone = damage.Zone;
            Health = MathF.Max(0.0f, Health - damage.Amount);
            if (Health <= 0.0f)
            {
                Die(damage);
                return;
            }
            Flinch(damage);
            Provoked(damage);
        }

        void Flinch(in DamageInfo damage)
        {
            float hard = FlinchLeast + (1.0f - FlinchLeast) * Math.Clamp(damage.Amount / MathF.Max(1.0f, FlinchFullDamage), 0.0f, 1.0f);
            string played = HitReaction.Play(animator, damage, Facing, hard);
            if (played.Length == 0)
                return;
            Flinches++;
            LastFlinch = played;
            if (sinceFireHeld < FlinchEvery)
                return;
            sinceFireHeld = 0.0f;
            FireHeld++;
        }

        /// <summary>It doesn't fire: thrown off its aim by a hit.</summary>
        public bool IsFlinching => sinceFireHeld < FlinchSeconds;

        void Die(in DamageInfo damage)
        {
            Log.Info($"{Name}: dead ({damage.Zone} hit, {damage.Amount:0} damage)");
            Lift? platform = LiftUnder(FeetPosition);
            State = GuardState.Dead;
            agent.Stop();
            agent.IsControlled = false;
            LeaveCover();
            // Phase 12: limp (GuardRagdoll.cs), pushed by the shot; not on a lift's platform (too small to throw it about on)
            bool limp = platform == null && StartRagdoll(damage);
            if (!limp)
            {
                animator?.Play("Death", 0.1f);
                animator?.Play("Death", 0.1f, "UpperBody");
            }
            // Where it falls (Phase 5.3), found while its capsule and hitboxes still are its own to the rays; on a lift's
            // platform (Phase 7.2.2) inside its railings, and it rides with the lift
            if (!limp && platform == null)
                ChooseFall();
            else if (!limp)
                PlatformFall(platform!);
            // Its capsule out of the world: nothing walks into where it stood (Phase 7.2.2: on a lift's platform too; the
            // capsule left standing there held the player up over the platform, the user: "can't get into the cabin")
            character.Enabled = false;
            if (!limp)
                DropGun(platform); // (a limp one lets go of it as it lands: UpdateRagdoll)
        }

        // ------------------------------------------------------------------------------------------------- the fall

        /// <summary>
        /// Death_Back's lying body from the feet (they stay where it stood) backward: the hips 0.55 m, the head about 1.4,
        /// the hands over the head 1.6 (the clip's end pose, measured in Blender), the hands up to 0.5 m to each side.
        /// </summary>
        const float FallLength = 1.75f, FallHalfWidth = 0.45f;

        /// <summary>The fall's turn (degrees), its move (meters), its tilt along the body (degrees, the head end up negative).</summary>
        public float FallTurn { get; private set; }
        public Vector3 FallShift { get; private set; }
        public float FallTilt { get; private set; }

        float fallTime = -1.0f, fallHeading;
        Vector3 fallFrom;

        /// <summary>
        /// Where the body lies (the user, 2026-12-02: dead guards fell into walls, lay level in the air over the stairs, into
        /// each other): of a few turns, the nearest to its heading where the lying body's place behind it is clear of walls
        /// and of other bodies (their hitboxes), with a floor under it all along (under the feet, the hips, the head, the
        /// hands: the body tilted onto it, up or down the stairs, at most a stair's slope, nowhere over a drop). None clear:
        /// it is moved forward out of the wall behind it, as far as needed, when the way ahead is free.
        /// </summary>
        void ChooseFall()
        {
            FallTurn = 0.0f;
            FallShift = Vector3.Zero;
            FallTilt = 0.0f;
            fallFrom = FeetPosition;
            fallHeading = heading;
            fallTime = 0.0f;
            float[] turns = { 0.0f, 25.0f, -25.0f, 50.0f, -50.0f, 80.0f, -80.0f, 120.0f, -120.0f, 180.0f };
            foreach (float turn in turns)
            {
                if (FallFits(fallFrom, heading + turn, out float slope, out _))
                {
                    FallTurn = turn;
                    FallTilt = -MathF.Atan(slope) * 180.0f / MathF.PI;
                    if (turn != 0.0f)
                        Log.Info($"{Name}: falls turned {turn:0} degrees (clear of what is behind it)");
                    return;
                }
            }
            // Out of the wall behind: forward as far as the body needs, the way there clear and the place then clear
            FallFits(fallFrom, heading, out _, out float free);
            Vector3 ahead = Facing;
            float need = FallLength + 0.1f - free;
            Vector3 up = new(0.0f, 0.5f, 0.0f);
            if (need > 0.0f && need < 1.5f &&
                !Physics.Raycast(fallFrom + up, ahead, need + 0.35f, out _, Hitbox.ShotLayers, this) &&
                FallFits(fallFrom + ahead * need, heading, out float shiftedSlope, out _))
            {
                FallShift = ahead * need;
                FallTilt = -MathF.Atan(shiftedSlope) * 180.0f / MathF.PI;
                Log.Info($"{Name}: falls {need:0.00} m forward (a wall behind it)");
                return;
            }
            Log.Warn($"{Name}: no clear place to fall: it falls where it stands");
        }

        /// <summary>
        /// The lying body's place behind feet, the body turned to yawDegrees: clear (rays along it a little over the floor's
        /// line, its middle and both sides), a floor under it everywhere. slope: the floor's rise a meter along the body;
        /// free: the meters clear behind (the shortest ray).
        /// </summary>
        bool FallFits(Vector3 feet, float yawDegrees, out float slope, out float free)
        {
            float h = yawDegrees * MathF.PI / 180.0f;
            Vector3 back = new(MathF.Sin(h), 0.0f, MathF.Cos(h)); // (behind it: it faces -Z at 0)
            Vector3 side = new(back.Z, 0.0f, -back.X);
            slope = 0.0f;
            free = 0.0f;

            // The floor under the body: the feet, the hips, the head, the hands
            float[] along = { 0.0f, 0.55f, 1.1f, 1.6f };
            float[] floor = new float[along.Length];
            for (int i = 0; i < along.Length; i++)
                if (!FloorUnder(feet + back * along[i], feet.Y, out floor[i]))
                    return false;
            // The body's line from the floor at the feet: over every floor point (not through a step)
            slope = float.MinValue;
            for (int i = 1; i < along.Length; i++)
                slope = MathF.Max(slope, (floor[i] - floor[0]) / along[i]);
            if (MathF.Abs(slope) > 0.75f)
                return false; // (steeper than stairs)
            for (int i = 1; i < along.Length; i++)
                if (floor[0] + slope * along[i] - floor[i] > 0.3f)
                    return false; // (over a drop: off an edge, past a flight's foot)

            // Clear along the line: the middle at the hips' and the chest's height, the hands' sides low (over a stair's
            // edge: the line lies on the steps' nosings, up to a riser under it between them)
            Vector3 way = Vector3.Normalize(back + new Vector3(0.0f, slope, 0.0f));
            float length = FallLength * MathF.Sqrt(1.0f + slope * slope);
            Vector3 start = new(feet.X, floor[0], feet.Z);
            free = length;
            bool clear = true;
            (Vector3 Side, float Height, float Length)[] rays =
            {
                (Vector3.Zero, 0.3f, length), (Vector3.Zero, 0.6f, length * 0.8f),
                (side * FallHalfWidth, 0.25f, length * 0.95f), (-side * FallHalfWidth, 0.25f, length * 0.95f),
            };
            foreach (var (sideways, height, rayLength) in rays)
            {
                Vector3 middle = start + new Vector3(0.0f, height, 0.0f);
                float sideLength = sideways.Length();
                // (a side ray: out from the middle to the side first)
                if (sideLength > 0.0f && Physics.Raycast(middle, sideways / sideLength, sideLength, out _, Hitbox.ShotLayers, this))
                {
                    free = 0.0f;
                    return false;
                }
                if (Physics.Raycast(middle + sideways, way, rayLength, out RaycastHit hit, Hitbox.ShotLayers, this))
                {
                    free = MathF.Min(free, hit.Distance);
                    clear = false;
                }
            }
            return clear;
        }

        /// <summary>The floor's height under a point: not another body's hitbox, not deeper than 1.5 m under fromY.</summary>
        bool FloorUnder(Vector3 at, float fromY, out float height)
        {
            height = fromY;
            if (!Physics.Raycast(new Vector3(at.X, fromY + 1.2f, at.Z), -Vector3.UnitY, 2.7f, out RaycastHit hit, Hitbox.ShotLayers, this))
                return false;
            if (hit.Entity is Hitbox)
                return false; // (another body lies there)
            height = hit.Point.Y;
            return true;
        }

        // The fall played: turned in its first moments (as the hit spins it), moved out of the wall as it goes down, laid
        // onto the floor's slope as it lands
        void UpdateFall(float dt)
        {
            if (gunLift != null && gunLift.IsAlive && DroppedGun != null && DroppedGun.IsAlive)
                DroppedGun.Translation = Vector3.Transform(gunLocal, gunLift.WorldTransform);
            if (IsRagdoll)
            {
                UpdateRagdoll(dt);
                return;
            }
            // On a lift's platform: its feet where they lie on it, wherever the lift is, its gun too (a pickup's
            // trigger, not a body the platform would carry)
            if (deadLift != null && deadLift.IsAlive)
            {
                fallFrom = Vector3.Transform(deadLocal, deadLift.WorldTransform);
                if (DroppedGun != null && DroppedGun.IsAlive)
                    DroppedGun.Translation = Vector3.Transform(gunLocal, deadLift.WorldTransform);
                if (fallTime > 3.0f)
                {
                    Translation = fallFrom + FallShift;
                    return;
                }
            }
            if (fallTime < 0.0f || fallTime > 3.0f)
                return;
            fallTime += dt;
            float turn = Smooth(fallTime / 0.4f), shift = Smooth(fallTime / 0.9f), lay = Smooth((fallTime - 0.5f) / 0.7f);
            heading = fallHeading + FallTurn * turn;
            Translation = fallFrom + FallShift * shift;
            Rotation = Quaternion.CreateFromYawPitchRoll(heading * MathF.PI / 180.0f, FallTilt * lay * MathF.PI / 180.0f, 0.0f);
        }

        /// <summary>The lift whose platform those feet are on (any lift: riding it, or standing on it at a stop), null none.</summary>
        static Lift? LiftUnder(Vector3 feet)
        {
            foreach (Lift l in Lift.All)
                if (l.IsStoodOn(feet))
                    return l;
            return null;
        }

        Lift? deadLift;
        Vector3 deadLocal, gunLocal;

        /// <summary>
        /// Phase 7.2.2 (the user: a dead guard lay across a lift's platform, half through its railing): on a platform the
        /// body lies along its diagonal, the feet moved to a corner, the head toward the opposite one (of the four ways,
        /// the one nearest the way it faces): the platform's 1.4 by 1.3 m hold the lying body's 1.75 m only that way.
        /// </summary>
        void PlatformFall(Lift platform)
        {
            FallTurn = 0.0f;
            FallShift = Vector3.Zero;
            FallTilt = 0.0f;
            fallFrom = FeetPosition;
            fallHeading = heading;
            fallTime = 0.0f;
            const float Inset = 0.1f;
            float x = Lift.HalfWidth - Inset, near = Lift.Near + Inset, far = Lift.Far - Inset;
            Vector3[] corners = { new(-x, 0.0f, near), new(x, 0.0f, near), new(x, 0.0f, far), new(-x, 0.0f, far) };
            float bestTurn = float.MaxValue;
            Vector3 bestFeet = fallFrom;
            for (int i = 0; i < 4; i++)
            {
                Vector3 feet = platform.OnPlatform(corners[i]), head = platform.OnPlatform(corners[(i + 2) % 4]);
                Vector2 back = Flat(head - feet);
                float yaw = MathF.Atan2(back.X, back.Y) * 180.0f / MathF.PI; // (behind it is (sin, cos) of its heading)
                float turn = ((yaw - heading) % 360.0f + 540.0f) % 360.0f - 180.0f;
                if (MathF.Abs(turn) < MathF.Abs(bestTurn))
                {
                    bestTurn = turn;
                    bestFeet = feet;
                }
            }
            FallTurn = bestTurn;
            FallShift = new Vector3(bestFeet.X - fallFrom.X, 0.0f, bestFeet.Z - fallFrom.Z);
            if (Matrix4x4.Invert(platform.WorldTransform, out Matrix4x4 toLocal))
            {
                deadLift = platform;
                deadLocal = Vector3.Transform(fallFrom, toLocal);
            }
            Log.Info($"{Name}: falls on {platform.Name}'s platform (turned {bestTurn:0} degrees, along its diagonal)");
        }

        static float Smooth(float t)
        {
            t = Math.Clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        void DropGun(Lift? platform = null)
        {
            bool rifle = Weapon == GuardWeapon.Rifle;
            Entity? held = rifle ? BodyRifle : BodyPistol;
            Prefab? dropped = rifle ? DroppedRifle : DroppedPistol;
            SetVisible(held, false);
            if (dropped == null)
                return;
            if (platform != null)
            {
                // On a lift's platform (Phase 7.2.2): beside the body (it lies along the diagonal), along it, toward a free
                // corner, a little over the floor (it settles on it, and rides with it)
                float laid = (heading + FallTurn) * MathF.PI / 180.0f;
                Vector3 side = new(MathF.Cos(laid), 0.0f, -MathF.Sin(laid)); // (across the body: behind it is (sin, cos))
                GunTilt = 0.0f;
                Vector3 middle = platform.OnPlatform(Lift.Middle);
                DroppedGun = Scene.Instantiate(dropped, middle + side * 0.32f,
                    Quaternion.CreateFromYawPitchRoll(laid + MathF.PI * 0.5f, 0.0f, 0.0f));
                if (Matrix4x4.Invert(platform.WorldTransform, out Matrix4x4 toLocal))
                    gunLocal = Vector3.Transform(middle + side * 0.32f, toLocal);
                return;
            }
            // On the floor beside it, on the gun's side, turned across its way; the first of a few places and turns where all
            // of the gun lies clear of the walls (Phase 5.2, the user: a dropped rifle lay half in a wall). Phase 5.3: beside
            // the lying body, not on it (as its fall was chosen); on one floor's height if a place is near, else along the
            // steps (the user: a gun hung over the lower steps), resting on them, never with an end over a drop
            float back = rifle ? 0.40f : 0.08f, ahead = rifle ? 0.70f : 0.22f; // (the model's length behind and before its origin)
            (Vector3 Offset, float Turn)[] tries =
            {
                (new(0.45f, 0.0f, -0.3f), 70.0f), (new(0.45f, 0.0f, -0.3f), -20.0f), (new(-0.45f, 0.0f, -0.3f), 70.0f),
                (new(0.0f, 0.0f, -0.6f), 90.0f), (new(0.75f, 0.0f, 0.6f), 160.0f), (new(-0.75f, 0.0f, 0.6f), -20.0f),
                (new(0.45f, 0.0f, 0.0f), 0.0f), (new(0.0f, 0.0f, -0.5f), -90.0f), (new(0.4f, 0.0f, 0.7f), 90.0f),
                (new(-0.4f, 0.0f, 0.7f), 90.0f),
            };
            float lying = heading + FallTurn;
            Quaternion facing = Quaternion.CreateFromYawPitchRoll(lying * MathF.PI / 180.0f, 0.0f, 0.0f);
            Vector3 feet = FeetPosition + FallShift;
            Vector3 at = feet;
            float yaw = lying + 70.0f, roll = 0.0f;
            bool found = false;
            for (int pass = 0; pass < 2 && !found; pass++)
            {
                foreach (var (offset, turn) in tries)
                {
                    Vector3 spot = feet + Vector3.Transform(offset, facing);
                    if (GunPlace(feet, spot, lying + turn, back, ahead, pass == 0 ? 0.03f : 0.45f, out Vector3 placed, out float tilt))
                    {
                        at = placed;
                        yaw = lying + turn;
                        roll = tilt;
                        found = true;
                        break;
                    }
                }
            }
            if (!found && GunFloor(at, out float floorY))
                at.Y = floorY;
            GunTilt = roll * 180.0f / MathF.PI;
            DroppedGun = Scene.Instantiate(dropped, at, Quaternion.CreateFromYawPitchRoll(yaw * MathF.PI / 180.0f, 0.0f, roll));
        }

        /// <summary>Degrees the dropped gun lies tilted along its length (0: on one floor's height).</summary>
        public float GunTilt { get; private set; }

        /// <summary>
        /// The gun at spot (its model's X turned by yawDegrees, back behind its origin to ahead before it): a floor under its
        /// ends and its middle, none more than within off the others' height; tilted (roll, about its Z) along the floor
        /// under its ends, raised onto the highest of what is under it (a step's edge between them); the way from the feet
        /// and its length there clear of walls. placed: its origin.
        /// </summary>
        bool GunPlace(Vector3 feet, Vector3 spot, float yawDegrees, float back, float ahead, float within, out Vector3 placed, out float roll)
        {
            placed = spot;
            roll = 0.0f;
            Vector3 along = Vector3.Transform(Vector3.UnitX, Quaternion.CreateFromYawPitchRoll(yawDegrees * MathF.PI / 180.0f, 0.0f, 0.0f));
            if (!GunFloor(spot - along * back, out float a) || !GunFloor(spot, out float m) || !GunFloor(spot + along * ahead, out float b) ||
                MathF.Abs(a - m) > within || MathF.Abs(b - m) > within)
                return false;
            // Its ends' floor where the tilted ends are (nearer across: the length times the tilt's cosine), twice
            for (int i = 0; i < 2 && MathF.Abs(b - a) > 0.01f; i++)
            {
                float cosine = MathF.Cos(MathF.Atan2(b - a, back + ahead));
                if (!GunFloor(spot - along * back * cosine, out a) || !GunFloor(spot + along * ahead * cosine, out b))
                    return false;
            }
            roll = MathF.Atan2(b - a, back + ahead);
            float c = MathF.Cos(roll), slope = MathF.Tan(roll);
            float y = a + (b - a) * back / (back + ahead); // (its origin on the line between its ends' floor)
            // Onto what sticks up between its ends (the steps' edges): raised by the most
            float raise = 0.0f;
            for (int i = 1; i < 6; i++)
            {
                float u = -back + (back + ahead) * i / 6.0f;
                if (GunFloor(spot + along * u * c, out float under))
                    raise = MathF.Max(raise, under - (y + slope * u * c));
            }
            if (raise > 0.2f)
                return false; // (its ends would hang over the steps)
            y += raise;
            placed = new Vector3(spot.X, y, spot.Z);
            // Clear: the way from its feet (over the steps), its length along the tilt a little over the floor
            Vector3 high = new(0.0f, 0.5f, 0.0f), up = new(0.0f, 0.12f, 0.0f);
            Vector3 toSpot = placed + high - (feet + high);
            float reach = toSpot.Length();
            if (reach > 0.01f && Physics.Raycast(feet + high, toSpot / reach, reach, out _, PhysicsLayers.Static, this))
                return false;
            Vector3 tilted = Vector3.Normalize(along * c + new Vector3(0.0f, MathF.Sin(roll), 0.0f));
            const float Margin = 0.05f;
            return !Physics.Raycast(placed + up, tilted, ahead + Margin, out _, PhysicsLayers.Static, this) &&
                   !Physics.Raycast(placed + up, -tilted, back + Margin, out _, PhysicsLayers.Static, this);
        }

        // The floor under a point of the gun (from over the steps up the stairs beside it; a lift's platform too, not a body:
        // its own hitboxes, its capsule out of the world now, aren't left out of the ray by this)
        bool GunFloor(Vector3 point, out float height)
        {
            height = point.Y;
            Vector3 from = point + new Vector3(0.0f, 1.2f, 0.0f);
            if (!Physics.Raycast(from, -Vector3.UnitY, 2.7f, out RaycastHit floor, PhysicsLayers.Static | PhysicsLayers.Dynamic, this))
                return false;
            if (floor.Entity is Hitbox && !Physics.Raycast(from, -Vector3.UnitY, 2.7f, out floor, PhysicsLayers.Static, this))
                return false;
            height = floor.Point.Y;
            return true;
        }
    }
}
