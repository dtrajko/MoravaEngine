using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A guard's tactics (docs/games/Shooter_Plan.html, Phase 5.3). <b>Groups</b>: the guards of one Group come when one of
    /// them calls on its radio (it spots the player, finds a body) or fights, each to its own spot round the place; the
    /// others near enough to hear it only look (the user: each guard its own path). <b>Bodies</b>: a dead guard seen is a
    /// find: it searches there, calls its group and, a few seconds later, raises the alarm. <b>The alarm</b> (Alarm.cs): by
    /// its radio after fighting the player AlarmAfterFighting seconds (the call takes a moment: killed before it ends, no
    /// alarm). <b>Cover</b>: spots next to something solid that hides it from the player's eyes, found round it on the
    /// navmesh: low cover (the player sees over it what stands, not what crouches: it ducks, rises to fire a burst, ducks
    /// again), full cover (hidden standing: it reloads there, then goes back out). It takes cover to reload in the
    /// player's sight, when hurt in the open, and at a fight's start when low cover is near; leaves it when the player
    /// sees round it (flanked) or after a while.
    /// </summary>
    public partial class Guard
    {
        /// <summary>Its group (the same word: they help each other); "" alone.</summary>
        public string Group = "";

        const string RadioCallSound = "Assets/Audio/Radio_Call.wav", RadioAlarmSound = "Assets/Audio/Radio_Alarm.wav";

        /// <summary>Meters its voice carries for the guards not in its group (the group hears its radio anywhere).</summary>
        public float CallRadius = 15.0f;

        /// <summary>Seconds of fighting before it raises the alarm, after finding a body, and its radio call's length.</summary>
        public float AlarmAfterFighting = 6.0f, AlarmAfterBody = 3.0f, AlarmCallSeconds = 1.8f;

        /// <summary>Under the alarm it sees the player this much quicker.</summary>
        public float AlarmSightScale = 1.5f;

        /// <summary>Meters from the feet to the eyes crouched (in low cover).</summary>
        public float CrouchEyeHeight = 0.95f;

        /// <summary>Meters round it it looks for cover; hurt below this share of its health, it takes cover.</summary>
        public float CoverRadius = 9.0f, HurtCoverAt = 0.75f;

        /// <summary>In low cover: seconds ducked (at least, at most), seconds up for a burst; seconds in cover at most.</summary>
        public float CoverDuckMin = 1.2f, CoverDuckMax = 2.4f, CoverPeekSeconds = 2.0f, CoverMaxSeconds = 14.0f;

        /// <summary>Dead guards found, calls made, alarms raised, helps answered, covers taken (a test reads them).</summary>
        public int BodiesFound { get; private set; }
        public int Calls { get; private set; }
        public int AlarmsRaised { get; private set; }
        public int Helped { get; private set; }
        public int CoversTaken { get; private set; }

        /// <summary>Calling the alarm in on its radio now (killed before it ends: no alarm).</summary>
        public bool CallingAlarm => alarmCountdown >= 0.0f;

        /// <summary>
        /// Phase 7.1.1 (the user: the alarm came "all of a sudden"): on its radio now, its last AlarmCallSeconds (the HUD's
        /// GUARD CALLING FOR BACKUP, its mark on the map); before that, a body found, the call coming (A GUARD FOUND A BODY).
        /// </summary>
        public bool RadioCalling => alarmCountdown >= 0.0f && alarmCountdown <= AlarmCallSeconds;
        public bool CallComing => alarmCountdown > AlarmCallSeconds;

        /// <summary>Has a cover spot (going to it or in it), in it, going to it, crouched there; the spot, and if it is low cover.</summary>
        public bool HasCover { get; private set; }
        public bool InCover => HasCover && !MovingToCover;
        public bool MovingToCover { get; private set; }
        public bool Crouched { get; private set; }
        public Vector3 CoverSpot { get; private set; }
        public bool CoverIsLow { get; private set; }

        readonly HashSet<ulong> knownBodies = new();
        string alarmWhy = ""; // (why its call raises the alarm: the Mission Failed screen says)
        float alarmCountdown = -1.0f, combatTime, coverTime, coverCheck, coverRetry, duckLeft, peekLeft;
        bool openingCoverTried;
        Vector3 coverFrom;

        bool SameGroup(Guard other) => Group.Length > 0 && other.Group == Group && !ReferenceEquals(other, this);

        // ------------------------------------------------------------------------------------------------- calls, help

        /// <summary>Its group told on the radio (each comes), the ones near enough to hear its voice look.</summary>
        void Call()
        {
            Calls++;
            Audio.PlayOneShot(RadioCallSound, Eyes, 0.6f, AudioBus.Effects);
            Noise.Make(Eyes, CallRadius, this, NoiseKind.Call);
            foreach (Guard g in All)
                if (SameGroup(g) && !g.IsDead)
                    g.Come(LastKnown);
        }

        /// <summary>
        /// Called by its group to a place: it searches there (its own spot round it), unless it is fighting; a place out of
        /// its section's reach (Phase 7.2.2), it only looks that way.
        /// </summary>
        void Come(Vector3 place)
        {
            if (IsDead || !Senses || BrainState == GuardState.Combat)
                return;
            if (!InReach(place))
            {
                if (!InBrain)
                    LookToward(place);
                return;
            }
            Helped++;
            Suspicion = MathF.Max(Suspicion, 0.9f);
            Clue(place);
            alarmed = true;
            lookOnly = false;
        }

        // ------------------------------------------------------------------------------------------------- bodies

        /// <summary>Where its body lies (dead: the middle of the lying body), its chest standing.</summary>
        public Vector3 BodyCenter
        {
            get
            {
                if (!IsDead)
                    return WorldPosition + new Vector3(0.0f, 1.1f, 0.0f);
                float h = heading * MathF.PI / 180.0f;
                return fallFrom + FallShift + new Vector3(MathF.Sin(h), 0.0f, MathF.Cos(h)) * 0.6f + new Vector3(0.0f, 0.25f, 0.0f);
            }
        }

        // The dead it sees (with its look at the player): within most of its sight, in the middle of its view, its rays
        // reaching the body (or its hitboxes). By night (Phase 11.3) as lit as the body lies: in the dark only within
        // BodyDarkSightDistance, lit as far as by day
        void LookForBodies(Vector3 eyes)
        {
            float full = SightDistance * 0.6f;
            foreach (Guard g in All)
            {
                if (!g.IsDead || ReferenceEquals(g, this) || knownBodies.Contains(g.Id))
                    continue;
                Vector3 to = g.BodyCenter - eyes;
                float distance = to.Length();
                if (distance > full || distance < 0.01f || FlatAngle(Facing, to) > SightAngle)
                    continue;
                if (target != null && target.ByNight && distance > BodyDarkSightDistance &&
                    distance > BodyDarkSightDistance + (full - BodyDarkSightDistance) * g.BodyLightLevel(target))
                    continue;
                if (Physics.Raycast(eyes, to / distance, distance, out RaycastHit hit, Hitbox.ShotLayers, this) &&
                    Hitbox.Resolve(hit.Entity, out _, out _).Id != g.Id)
                    continue;
                FoundBody(g);
            }
        }

        void FoundBody(Guard body)
        {
            knownBodies.Add(body.Id);
            BodiesFound++;
            Log.Info($"{Name}: found {body.Name} dead");
            if (BrainState == GuardState.Combat)
                return;
            Suspicion = MathF.Max(Suspicion, 0.9f);
            Clue(body.WorldPosition);
            alarmed = true;
            lookOnly = false;
            Call();
            if (!Alarm.IsRaised && alarmCountdown < 0.0f)
            {
                alarmCountdown = AlarmAfterBody + AlarmCallSeconds;
                alarmWhy = $"{Spoken(Name)} found {Spoken(body.Name)} dead";
            }
        }

        // ------------------------------------------------------------------------------------------------- the alarm

        // Its call counted down (each step with its senses): the radio's words in its last seconds, the alarm at the end
        void TickAlarm(float dt)
        {
            if (alarmCountdown < 0.0f)
                return;
            float before = alarmCountdown;
            alarmCountdown -= dt;
            if (before > AlarmCallSeconds && alarmCountdown <= AlarmCallSeconds)
                Audio.PlayOneShot(RadioAlarmSound, Eyes, 1.0f, AudioBus.Effects); // (7.1.1: louder, was 0.75)
            if (alarmCountdown > 0.0f)
                return;
            alarmCountdown = -1.0f;
            if (Alarm.IsRaised)
                return;
            AlarmsRaised++;
            Alarm.Raise(LastKnown, this, alarmWhy);
        }

        /// <summary>
        /// The alarm raised (Alarm.Raise): on duty; to search the place when it responds (Phase 7.2.2: the place's section's
        /// guards and the nearest of the neighbors'; the others stay in their sections, on the alert), not while fighting,
        /// not without its senses.
        /// </summary>
        public void OnAlarm(Vector3 place, bool respond = true)
        {
            if (IsDead || !Senses)
                return;
            OnDuty = true;
            if (!respond || BrainState == GuardState.Combat || ReferenceEquals(Alarm.RaisedBy, this))
                return;
            Suspicion = MathF.Max(Suspicion, 0.9f);
            Clue(place);
            alarmed = true;
            lookOnly = false;
        }

        /// <summary>An entity's name as the screens say it ("Guard_Yard": "Guard Yard").</summary>
        static string Spoken(string name) => name.Replace('_', ' ');

        // ------------------------------------------------------------------------------------------------- the fight's

        /// <summary>A fight starts (EnterCombat): its group called, its clock for the alarm from 0.</summary>
        void StartTactics()
        {
            combatTime = 0.0f;
            openingCoverTried = false;
            Call();
        }

        /// <summary>Calm: no cover, no alarm on its way (the bodies it found stay found).</summary>
        void CalmTactics()
        {
            LeaveCover();
            alarmCountdown = -1.0f;
            combatTime = 0.0f;
            coverRetry = 0.0f;
        }

        void FightTactics(float dt)
        {
            combatTime += dt;
            if (combatTime >= AlarmAfterFighting && alarmCountdown < 0.0f && !Alarm.IsRaised && AlarmsRaised == 0)
            {
                alarmCountdown = AlarmCallSeconds; // (on the radio now)
                alarmWhy = $"{Spoken(Name)} called for backup in a fight";
            }
            coverRetry -= dt;

            if (!HasCover)
            {
                // At the fight's start, low cover near: there to fight from
                if (!openingCoverTried && reactionLeft <= 0.0f && SeesPlayer)
                {
                    openingCoverTried = true;
                    TakeCover(false, true, CoverRadius * 0.7f);
                }
                return;
            }
            coverTime += dt;
            if (MovingToCover)
            {
                Vector2 left = Flat(CoverSpot - FeetPosition);
                if (left.Length() < 0.35f || (Arrived && left.Length() < 1.0f))
                {
                    agent.Stop();
                    MovingToCover = false;
                    coverTime = 0.0f;
                    coverCheck = 0.5f;
                    Crouched = CoverIsLow;
                    duckLeft = CoverDuckMin;
                    Log.Info($"{Name}: in {(CoverIsLow ? "low" : "full")} cover");
                }
                else if (coverTime > 6.0f || (Arrived && left.Length() >= 1.0f))
                {
                    LeaveCover(); // (it can't get there)
                    coverRetry = 3.0f;
                }
                return;
            }

            // Seen round its cover (the player moved): out, to another
            coverCheck -= dt;
            if (coverCheck <= 0.0f && target != null)
            {
                coverCheck = 0.5f;
                if (!Blocked(PlayerEyes, CoverSpot + new Vector3(0.0f, CrouchEyeHeight - 0.1f, 0.0f)))
                {
                    Log.Info($"{Name}: flanked in its cover");
                    LeaveCover();
                    coverRetry = 1.5f;
                    TakeCover(IsReloading, false, CoverRadius);
                    return;
                }
            }
            if (CoverIsLow)
            {
                // Ducked while it reloads and for a while; up for a burst; down again
                if (IsReloading)
                {
                    Crouched = true;
                    duckLeft = MathF.Max(duckLeft, CoverDuckMin);
                }
                else if (Crouched)
                {
                    duckLeft -= dt;
                    if (duckLeft <= 0.0f)
                    {
                        Crouched = false;
                        peekLeft = CoverPeekSeconds;
                        settleTime = MathF.Min(settleTime, AimSettleSeconds * 0.5f); // (its aim taken again, up)
                    }
                }
                else
                {
                    peekLeft -= dt;
                    if (peekLeft <= 0.0f && burstLeft <= 0)
                    {
                        Crouched = true;
                        duckLeft = CoverDuckMin + (CoverDuckMax - CoverDuckMin) * (float)aimRandom.NextDouble();
                    }
                }
            }
            else if (!IsReloading)
            {
                // Full cover: reloaded, back out to where it fought from
                Vector3 back = coverFrom;
                LeaveCover();
                coverRetry = 4.0f;
                GoBy(back, RunSpeed);
                return;
            }
            if (coverTime > CoverMaxSeconds && !IsReloading)
            {
                LeaveCover(); // (on: it chases, or searches)
                coverRetry = 6.0f;
            }
        }

        Vector3 PlayerEyes => target != null ? target.WorldPosition + new Vector3(0.0f, target.CurrentHeight * 0.92f, 0.0f) : Eyes;

        /// <summary>Something solid between a and b (the level, its cover: not bodies).</summary>
        static bool Blocked(Vector3 a, Vector3 b)
        {
            Vector3 to = b - a;
            float distance = to.Length();
            return distance > 0.2f && Physics.Raycast(a, to / distance, distance - 0.1f, out _, PhysicsLayers.Static);
        }

        /// <summary>To cover near it (preferFull: hidden standing, to reload; lowOnly: only low, to fight from). False: none.</summary>
        bool TakeCover(bool preferFull, bool lowOnly = false, float within = -1.0f)
        {
            if (coverRetry > 0.0f || target == null || IsDead)
                return false;
            if (!FindCover(preferFull, lowOnly, within > 0.0f ? within : CoverRadius, out Vector3 spot, out bool low))
            {
                coverRetry = 2.0f;
                return false;
            }
            HasCover = true;
            MovingToCover = true;
            Crouched = false;
            CoverSpot = spot;
            CoverIsLow = low;
            coverTime = 0.0f;
            coverFrom = FeetPosition;
            CoversTaken++;
            agent.IsControlled = false;
            agent.Speed = RunSpeed;
            agent.SetDestination(spot);
            Goal = spot;
            Log.Info($"{Name}: to {(low ? "low" : "full")} cover ({spot.X:0.0}, {spot.Y:0.0}, {spot.Z:0.0}){(IsReloading ? ", to reload" : "")}");
            return true;
        }

        void LeaveCover()
        {
            HasCover = false;
            MovingToCover = false;
            Crouched = false;
        }

        /// <summary>
        /// Of points round it (rings of 2 to 8 m) on its floor, each moved up close behind what stands between it and the
        /// player (a crate, a low wall, a corner: cover hugs something), the ones the player's eyes can't see crouched;
        /// low: seen standing, full: not; not near the player, nor another guard's spot; the nearest, the preferred kind
        /// first.
        /// </summary>
        bool FindCover(bool preferFull, bool lowOnly, float within, out Vector3 best, out bool bestLow)
        {
            best = Vector3.Zero;
            bestLow = false;
            if (target == null)
                return false;
            Vector3 enemy = PlayerEyes, feet = FeetPosition;
            float bestScore = float.MaxValue;
            for (int i = 0; i < 24; i++)
            {
                float angle = i * 15.0f * MathF.PI / 180.0f * 1.618f; // (round about, not in rows)
                float r = 2.0f + (within - 2.0f) * ((i * 7) % 24) / 23.0f;
                Vector3 around = feet + new Vector3(MathF.Sin(angle), 0.0f, MathF.Cos(angle)) * r;
                if (!Navigation.NearestPoint(around, 1.5f, out Vector3 p) || MathF.Abs(p.Y - feet.Y) > 1.0f)
                    continue;
                // Up close behind what is between it and the player
                Vector3 toEnemy = enemy - p;
                toEnemy.Y = 0.0f;
                float far = toEnemy.Length();
                if (far < 4.0f)
                    continue;
                toEnemy /= far;
                if (!Physics.Raycast(p + new Vector3(0.0f, 0.5f, 0.0f), toEnemy, 1.8f, out RaycastHit wall, PhysicsLayers.Static))
                    continue;
                Vector3 snug = wall.Point - toEnemy * 0.5f;
                if (!Navigation.NearestPoint(new Vector3(snug.X, p.Y, snug.Z), 0.6f, out p) || MathF.Abs(p.Y - feet.Y) > 1.0f ||
                    !InReach(p))
                    continue; // (Phase 7.2.2: in its section's reach)
                if (!Blocked(enemy, p + new Vector3(0.0f, CrouchEyeHeight - 0.1f, 0.0f)))
                    continue; // (seen even crouched)
                bool low = !Blocked(enemy, p + new Vector3(0.0f, EyeHeight, 0.0f));
                if (lowOnly && !low)
                    continue;
                bool taken = false;
                foreach (Guard g in All)
                    taken |= !ReferenceEquals(g, this) && !g.IsDead && g.HasCover && Vector3.Distance(g.CoverSpot, p) < 1.5f;
                if (taken)
                    continue;
                float score = Vector3.Distance(feet, p) + (preferFull ? (low ? 4.0f : 0.0f) : (low ? 0.0f : 3.0f));
                if (score >= bestScore)
                    continue;
                NavPath? path = Navigation.FindPath(feet, p);
                if (path == null || path.Corners.Length == 0 || Vector3.Distance(path.Corners[^1], p) > 0.5f)
                    continue;
                if (LiftOnPath(path.Corners, out _, out _) != null)
                    continue; // (Phase 7.3.2: no cover by a lift's way: the agent would take its link as a ladder)
                bestScore = score;
                best = p;
                bestLow = low;
            }
            return bestScore < float.MaxValue;
        }

        /// <summary>The debug views' part: its cover spot (green low, blue full), a ring while it calls the alarm in.</summary>
        void DrawTactics()
        {
            if (HasCover)
            {
                Vector4 color = CoverIsLow ? new Vector4(0.3f, 1.0f, 0.4f, 0.9f) : new Vector4(0.3f, 0.6f, 1.0f, 0.9f);
                Debug.DrawCircle(CoverSpot + new Vector3(0.0f, 0.05f, 0.0f), 0.4f, color, 2.0f, 16);
                if (MovingToCover)
                    Debug.DrawLine(WorldPosition + new Vector3(0.0f, 0.1f, 0.0f), CoverSpot + new Vector3(0.0f, 0.1f, 0.0f), color, 1.5f);
            }
            if (CallingAlarm)
                Debug.DrawCircle(WorldPosition + new Vector3(0.0f, 2.3f, 0.0f), 0.3f + 0.1f * MathF.Sin((float)Time.GameTime * 12.0f), new Vector4(1.0f, 0.1f, 0.1f, 1.0f), 3.0f, 16);
        }
    }
}
