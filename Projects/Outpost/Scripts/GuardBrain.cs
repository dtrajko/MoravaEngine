using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A guard's senses and its fight (docs/games/Shooter_Plan.html, Phase 5.2). <b>Sight</b>: a few times a second rays from
    /// its eyes to the player's head, chest and hips, within SightDistance and PeripheralAngle of where it faces, stopped by
    /// the level and by others' bodies; the share that gets through, the distance, the side of the view (straight ahead or
    /// the corner of the eye), the player's stance and speed, and whether it is already on the alert make Suspicion grow
    /// (0 to 1); unseen for a while it falls again. <b>Hearing</b>: the game's noises (Noise: the player's steps, landings,
    /// shots and where they strike, the other guards' shots). <b>What it does</b>: a little suspicious it stops and looks
    /// (Suspicious), more and it walks over to see (Investigate); sure (Suspicion 1, the player in sight), or shot at, it
    /// fights (Combat): after a moment's reaction it aims and fires bursts (the pistol single shots), less wild the longer it
    /// has the player in its sights, wider at a moving target; it reloads; it chases where it last saw the player and, the
    /// player lost for a few seconds, searches there (Search: runs to the place, looks round, walks about it), then goes back
    /// to its patrol. A shot heard or a bullet striking near sends it to search too; a guard shooting sends the others that
    /// hear it to where that one last saw the player. The debug views: Debug.Draw* (the editor's Scripts &gt; Script Drawings).
    /// </summary>
    public partial class Guard
    {
        /// <summary>Sees and hears (false: blind and deaf, the test player's sections that aren't about the fight).</summary>
        public bool Senses = true;

        /// <summary>Meters from the feet to the eyes.</summary>
        public float EyeHeight = 1.6f;

        /// <summary>Meters it sees, the half angle it sees well (degrees) and the half angle of the corner of its eye.</summary>
        public float SightDistance = 40.0f, SightAngle = 60.0f, PeripheralAngle = 100.0f;

        /// <summary>
        /// Phase 10.2, by night (Player.ByNight): meters it sees the player in the dark; lit (Player.LightLevel) up to
        /// SightDistance (a lamp, a floodlight, a flashlight on them, their own flashlight on).
        /// </summary>
        public float DarkSightDistance = 12.0f;

        /// <summary>
        /// Phase 11.3, by night: meters it finds a dead body lying in the dark at (a still shape on the ground: nearer than
        /// the player); lit (Guard.BodyLightLevel) up to its finding distance by day (SightDistance's 0.6).
        /// </summary>
        public float BodyDarkSightDistance = 5.0f;

        /// <summary>Meters it sees the player at just now: SightDistance, by night from DarkSightDistance by the player's light.</summary>
        public float SeeingDistance => target == null || !target.ByNight ? SightDistance :
            DarkSightDistance + (SightDistance - DarkSightDistance) * Math.Clamp(target.LightLevel, 0.0f, 1.0f);

        /// <summary>Seconds between its looks (rays) at the player.</summary>
        public float SightInterval = 0.2f;

        /// <summary>
        /// Suspicion a second at its most (the whole player in plain sight, close, straight ahead), what it loses a second
        /// once it hasn't seen nor heard anything for SuspicionHold seconds, and at what it stops to look (Suspicious) and goes
        /// to see (Investigate).
        /// </summary>
        public float SuspicionRate = 1.1f, SuspicionDecay = 0.1f, SuspicionHold = 3.0f;
        public float SuspiciousAt = 0.12f, InvestigateAt = 0.5f;

        /// <summary>Meters: in front of it this close, the player is seen at once.</summary>
        public float CloseSpot = 3.0f;

        /// <summary>
        /// Meters a second it runs (chasing, searching), and the run clip's own speed (Phase 7.1.3: Mixamo's Rifle Run, the
        /// player's, Tools/CharacterPoses/retarget_rifle_run.py; was the library's floaty jog, 3.2, and the guards hurried at
        /// 3.4 in the fast walk).
        /// </summary>
        public float RunSpeed = 4.2f, RunClipSpeed = 4.6f;

        /// <summary>Seconds from seeing the player for sure to its first shot.</summary>
        public float ReactionSeconds = 0.6f;

        /// <summary>
        /// Its aim: the shots' spread in degrees (a cone's half angle) once it has had the player in its sights for
        /// AimSettleSeconds (at first AimFirstScale times it: the first shots after spotting mostly miss), and more by AimMovingSpread a meter a second the player moves.
        /// </summary>
        public float AimSpread = 2.5f, AimSettleSeconds = 2.5f, AimFirstScale = 2.5f, AimMovingSpread = 0.45f;

        /// <summary>A burst's rounds (the rifle; the pistol: one), and the pause between bursts (seconds, at least and at most).</summary>
        public int BurstMin = 3, BurstMax = 5;
        public float BurstPauseMin = 0.8f, BurstPauseMax = 1.6f;
        public float PistolPauseMin = 0.45f, PistolPauseMax = 0.9f;

        /// <summary>Its gun's damage times this (the player isn't a guard: 0.3, a rifle's hit 7.5), a head's times HeadDamageScale (not the gun's 4).</summary>
        public float DamageScale = 0.3f, HeadDamageScale = 1.5f;

        /// <summary>Meters: farther than this it closes in before shooting.</summary>
        public float CombatRange = 28.0f;

        /// <summary>Seconds without seeing the player before it searches, and how long it searches before going back.</summary>
        public float LoseSeconds = 4.0f, SearchSeconds = 25.0f;

        /// <summary>The meters round the place it searches, and the seconds it looks round at each spot.</summary>
        public float SearchRadius = 9.0f, SearchLookSeconds = 3.0f;

        /// <summary>Its shot's sound (the player's gun keeps the weapon's): a rifle guard's is its own recording (Licenses.md),
        /// as loud as the player's rifle shot; a pistol guard's is the pistol's. The volume is the player's (0.8).</summary>
        public string RifleShotSound = "Assets/Audio/Guard_Shot_{0}.wav";
        public int RifleShotVariants = 3;
        public float ShotVolume = 0.8f;

        /// <summary>0 nothing noticed, 1 sure: the player is there.</summary>
        public float Suspicion { get; private set; }

        /// <summary>The share of the player (head, chest, hips) it saw at its last look: 0 none.</summary>
        public float SightFraction { get; private set; }
        public bool SeesPlayer => SightFraction > 0.0f;

        /// <summary>Where it last saw or heard the player (or a shot): where it looks, goes, searches.</summary>
        public Vector3 LastKnown { get; private set; }

        /// <summary>Its shots, those that hit the player, its rounds in the magazine, reloading (a test reads them).</summary>
        public int ShotsFired { get; private set; }
        public int ShotsHitPlayer { get; private set; }
        public int Rounds { get; private set; }
        public bool IsReloading => reloadLeft > 0.0f;

        /// <summary>Noises it heard since the start (a test reads them).</summary>
        public int NoisesHeard { get; private set; }

        /// <summary>Was in a fight, in a search (since the start: a test reads them).</summary>
        public bool HasFought { get; private set; }

        enum SearchStep { ToSpot, Looking, Roaming }

        Player? target;
        WeaponData? gun;
        readonly Vector3[] sightPoints = new Vector3[3];
        readonly bool[] sightSeen = new bool[3];
        float sightTimer;
        float targetDistance, targetAngle;
        float sinceSeen = 1000.0f, sinceClue = 1000.0f;
        int heardSerial;
        bool alarmed;
        double playerShotAt = -1000.0;

        float stateTime;           // seconds in the brain's state
        float reactionLeft, settleTime, shotCooldown, reloadLeft;
        int burstLeft, reloadCue, shotIndex;
        Vector3 chasing;           // where the chase's path goes
        Vector3 chasedFor;         // the place it was sent to (chasing: that place, or its reach's nearest point)
        float repath;
        SearchStep searchStep;
        bool investigateArrived;
        Random aimRandom = new Random(1);
        string upper = "";
        float upperWeight = 1.0f; // the UpperBody layer's (UpperWeight): 0 running with the rifle at the ready (Phase 7.1.3)

        /// <summary>A brain's state: the patrol waits, the brain moves it.</summary>
        bool InAlert => State is GuardState.Suspicious or GuardState.Investigate or GuardState.Search or GuardState.Combat;

        /// <summary>The brain's state, on a lift's ride too (taking the lift to search, to chase: Phase 5.3).</summary>
        GuardState BrainState => State == GuardState.Lift ? liftResume : State;

        /// <summary>In a brain's state, or on the way to one by the lift.</summary>
        bool InBrain => BrainState is GuardState.Suspicious or GuardState.Investigate or GuardState.Search or GuardState.Combat;

        Vector3 Eyes => WorldPosition + new Vector3(0.0f, Crouched ? CrouchEyeHeight : EyeHeight, 0.0f);

        Vector3 Facing
        {
            get
            {
                float h = heading * MathF.PI / 180.0f;
                return new Vector3(-MathF.Sin(h), 0.0f, -MathF.Cos(h));
            }
        }

        void StartBrain()
        {
            gun = WeaponData.Load(Weapon == GuardWeapon.Rifle ? "Rifle" : "Pistol");
            gun?.PreloadSounds();
            if (Weapon == GuardWeapon.Rifle)
                Audio.Preload(RifleShotSound, RifleShotVariants);
            Audio.Preload(RadioCallSound);
            Audio.Preload(RadioAlarmSound);
            Rounds = gun?.Magazine ?? 0;
            aimRandom = new Random(PlayerWeapon.Seed(Id, 0));
            sightTimer = (Id % 5) * 0.04f; // (the guards' looks spread over the steps)
            heardSerial = Noise.LastSerial;
        }

        // ------------------------------------------------------------------------------------------------- the senses

        void Sense(float dt)
        {
            if (target == null || !target.IsAlive)
                target = Scene.FindEntityByName("Player") as Player;
            sinceSeen += dt;
            sinceClue += dt;
            if (!Senses || target == null)
            {
                SightFraction = 0.0f;
                heardSerial = Noise.LastSerial;
                return;
            }
            sightTimer -= dt;
            if (sightTimer <= 0.0f)
            {
                sightTimer += SightInterval;
                Look();
            }
            if (SeesPlayer)
            {
                Suspicion = MathF.Min(1.0f, Suspicion + SightGain() * dt);
                sinceSeen = 0.0f;
                sinceClue = 0.0f;
                LastKnown = seenAt; // (where its last look saw the player: not where the player went since)
            }
            else if (sinceClue > SuspicionHold && State != GuardState.Combat)
            {
                Suspicion = MathF.Max(0.0f, Suspicion - SuspicionDecay * dt);
            }
            Hear();
            TickAlarm(dt); // (Phase 5.3: its radio call)
        }

        // Rays from the eyes to the player's head, chest and hips: what gets through (the player's own hitboxes count as seen)
        void Look()
        {
            if (target == null || target.IsDead)
            {
                SightFraction = 0.0f;
                LookForBodies(Eyes);
                return;
            }
            Vector3 eyes = Eyes, feet = target.WorldPosition;
            float height = target.CurrentHeight;
            sightPoints[0] = feet + new Vector3(0.0f, height * 0.92f, 0.0f);
            sightPoints[1] = feet + new Vector3(0.0f, height * 0.68f, 0.0f);
            sightPoints[2] = feet + new Vector3(0.0f, height * 0.42f, 0.0f);
            Vector3 toChest = sightPoints[1] - eyes;
            targetDistance = toChest.Length();
            targetAngle = FlatAngle(Facing, toChest);
            int seen = 0;
            for (int i = 0; i < 3; i++)
            {
                sightSeen[i] = CanSee(eyes, sightPoints[i]);
                if (sightSeen[i])
                    seen++;
            }
            SightFraction = seen / 3.0f;
            if (seen > 0)
                seenAt = feet;
            LookForBodies(eyes);
        }

        Vector3 seenAt;

        bool CanSee(Vector3 eyes, Vector3 point)
        {
            Vector3 to = point - eyes;
            float distance = to.Length();
            if (distance > SeeingDistance || distance < 0.01f)
                return false;
            if (FlatAngle(Facing, to) > PeripheralAngle || MathF.Abs(to.Y) / distance > 0.94f) // (not straight up or down)
                return false;
            if (!Physics.Raycast(eyes, to / distance, distance, out RaycastHit hit, Hitbox.ShotLayers, this))
                return true;
            Entity owner = Hitbox.Resolve(hit.Entity, out _, out _);
            return target != null && owner.Id == target.Id;
        }

        static float FlatAngle(Vector3 forward, Vector3 to)
        {
            Vector2 a = Flat(forward), b = Flat(to);
            if (b.LengthSquared() < 1e-6f)
                return 0.0f;
            float cosine = Math.Clamp(Vector2.Dot(Vector2.Normalize(a), Vector2.Normalize(b)), -1.0f, 1.0f);
            return MathF.Acos(cosine) * 180.0f / MathF.PI;
        }

        // Suspicion a second: how much of the player, how far, the side of the view, its stance and speed, the guard's alert
        float SightGain()
        {
            if (target == null)
                return 0.0f;
            if (targetDistance < CloseSpot && targetAngle <= SightAngle)
                return 10.0f; // (right in front of it)
            float distance = Math.Clamp(1.0f - (targetDistance - 4.0f) / MathF.Max(1.0f, SeeingDistance - 4.0f), 0.12f, 1.0f);
            float side = targetAngle <= SightAngle ? 1.0f : 0.3f;
            float stance = target.IsCrouched ? 0.6f : 1.0f;
            float speed = target.GroundSpeed;
            float motion = speed < 0.3f ? 0.7f : speed > 4.5f ? 1.5f : 1.0f;
            float alert = State is GuardState.Investigate or GuardState.Search or GuardState.Combat ? 2.0f : 1.0f;
            float firing = Time.GameTime - playerShotAt < 0.6 ? 3.0f : 1.0f; // (a muzzle flash draws the eye)
            float alarm = Alarm.IsRaised ? AlarmSightScale : 1.0f; // (Phase 5.3: everyone looking for the player)
            // (Phase 7.2: the generator sabotaged, indoors; by night the light counts instead: SeeingDistance)
            float dark = target.ByNight ? 1.0f : Station.SightScale(target.WorldPosition);
            return SuspicionRate * Difficulty.SightScale * SightFraction * distance * side * stance * motion * alert * firing * alarm * dark;
        }

        // The noises since the last step: the player's steps make it suspicious, its shots (heard, or striking near) and
        // another guard's alarm it
        void Hear()
        {
            Vector3 ears = Eyes;
            foreach (NoiseEvent noise in Noise.Recent)
            {
                if (noise.Serial <= heardSerial)
                    continue;
                heardSerial = noise.Serial;
                if (noise.Source != null && noise.Source.Id == Id)
                    continue;
                if (!Noise.Hears(noise, ears, this))
                    continue;
                NoisesHeard++;
                if (noise.Source is Guard other)
                {
                    // A guard firing or calling: its group comes to where it saw the player (each to its own spot round
                    // the place, Phase 5.3); the others stop and look that way, then go on their own ways (the user: each
                    // guard its own path)
                    bool calling = noise.Kind == NoiseKind.Call || (noise.Kind == NoiseKind.Shot && other.State == GuardState.Combat);
                    if (calling && SameGroup(other))
                        Come(other.LastKnown);
                    else if (calling && !InBrain)
                        LookToward(other.LastKnown);
                    continue;
                }
                switch (noise.Kind)
                {
                    case NoiseKind.Step:
                        Suspicion = MathF.Max(Suspicion, MathF.Min(0.9f, Suspicion + 0.3f));
                        if (State != GuardState.Combat)
                            Clue(noise.Position);
                        lookOnly = false;
                        break;
                    case NoiseKind.Shot:
                        playerShotAt = noise.Time;
                        if (State == GuardState.Combat)
                            break;
                        // Near, it goes to see (searching already: the place moves, its time doesn't start again);
                        // farther, it looks that way and goes on
                        if (Vector3.Distance(noise.Position, ears) <= RespondDistance || BrainState == GuardState.Search)
                        {
                            Suspicion = MathF.Max(Suspicion, 0.9f);
                            Clue(noise.Position);
                            alarmed = true;
                        }
                        else if (!InBrain)
                        {
                            LookToward(noise.Position);
                        }
                        break;
                    case NoiseKind.Impact:
                        // Shot at (or near): where the shots come from
                        Suspicion = MathF.Max(Suspicion, 0.9f);
                        if (State != GuardState.Combat)
                        {
                            Clue(noise.Source?.WorldPosition ?? noise.Position);
                            alarmed = true;
                        }
                        break;
                }
            }
        }

        void Clue(Vector3 at)
        {
            LastKnown = at;
            sinceClue = 0.0f;
        }

        /// <summary>A far noise: it stops and looks that way for a few seconds, then back to its way (unless it sees more).</summary>
        void LookToward(Vector3 at)
        {
            Clue(at);
            lookOnly = true;
            Suspicion = MathF.Max(Suspicion, SuspiciousAt + 0.05f);
        }

        bool lookOnly;

        /// <summary>Meters: a shot nearer than this sends it to search the place; farther, it only looks that way.</summary>
        public float RespondDistance = 25.0f;

        // ------------------------------------------------------------------------------------------------- the reactions

        // The lift's steps once on it can't be left halfway: what it noticed waits until it is off
        bool CanReact => State != GuardState.Lift || liftStep is LiftStep.ToLift or LiftStep.Calling;

        void React()
        {
            if (!CanReact)
                return;
            if (Suspicion >= 1.0f && SeesPlayer && State != GuardState.Combat)
            {
                EnterCombat();
                return;
            }
            if (alarmed)
            {
                alarmed = false;
                lookOnly = false;
                // (searching already: Search follows the moved place, its time goes on; by the lift: there after the ride)
                if (BrainState != GuardState.Combat && BrainState != GuardState.Search)
                    EnterSearch();
                return;
            }
            if (!InBrain && Suspicion >= SuspiciousAt && (SeesPlayer || sinceClue < 0.5f))
                EnterState(GuardState.Suspicious);
        }

        void EnterState(GuardState state)
        {
            if (State == GuardState.Lift)
                agent.IsControlled = false; // (on its way to the lift: it stays on the navmesh)
            lift = null;
            liftResume = GuardState.Patrol;
            State = state;
            stateTime = 0.0f;
            waited = 0.0f;
            LeaveCover();
            if (state == GuardState.Suspicious)
            {
                agent.Stop();
                Log.Info($"{Name}: suspicious ({Suspicion:0.00})");
            }
        }

        void EnterCombat()
        {
            bool first = !HasFought;
            EnterState(GuardState.Combat);
            HasFought = true;
            reactionLeft = ReactionSeconds * Difficulty.ReactionScale;
            settleTime = 0.0f;
            burstLeft = 0;
            agent.Stop();
            Log.Info($"{Name}: {(first ? "spotted" : "fighting")} the player ({targetDistance:0.0} m)");
            StartTactics();
        }

        void EnterSearch()
        {
            EnterState(GuardState.Search);
            searchStep = SearchStep.ToSpot;
            // Another searching there already: this one takes its own spot round the place
            if (NearOtherSearcher(LastKnown, 5.0f) && SearchSpot(out Vector3 own))
            {
                GoBy(own, RunSpeed);
                chasedFor = LastKnown;
            }
            else
                GoBy(LastKnown, RunSpeed);
            Log.Info($"{Name}: searching ({LastKnown.X:0.0}, {LastKnown.Y:0.0}, {LastKnown.Z:0.0})");
        }

        void EnterInvestigate()
        {
            EnterState(GuardState.Investigate);
            investigateArrived = false;
            GoBy(LastKnown, WalkSpeed);
            Log.Info($"{Name}: investigating");
        }

        /// <summary>
        /// What it noticed forgotten at once, no fight, no search: it stands where it is looking round (on duty its patrol
        /// goes on; a mission's reset, the test player's sections).
        /// </summary>
        public void Calm()
        {
            if (IsDead)
                return;
            Suspicion = 0.0f;
            SightFraction = 0.0f;
            alarmed = false;
            sinceSeen = sinceClue = 1000.0f;
            heardSerial = Noise.LastSerial;
            reloadLeft = 0.0f;
            CalmTactics();
            Rounds = gun?.Magazine ?? 0;
            if (State == GuardState.Lift)
                agent.IsControlled = false;
            lift = null;
            liftResume = GuardState.Patrol;
            agent.Stop();
            StandAndLook();
            waiting = waitTotal = 2.0f;
            offDuty = false;
            started = true;
        }

        /// <summary>Put at feet (on the navmesh), facing heading degrees (as EulerAngles.Y); it stops what it was walking to.</summary>
        public void Teleport(Vector3 feet, float headingDegrees)
        {
            if (IsDead)
                return;
            agent.Stop();
            Translation = feet;
            heading = lookBase = headingDegrees;
            EulerAngles = new Vector3(0.0f, heading, 0.0f);
            faceHold = 0.1f; // (the character's step there isn't a walk to face along)
        }

        float faceHold;

        /// <summary>Back to its route (or its post) as it was, what it noticed forgotten slowly.</summary>
        void ResumePatrol()
        {
            Log.Info($"{Name}: back to its patrol");
            lookOnly = false;
            LeaveCover();
            State = GuardState.Patrol;
            Suspicion = MathF.Min(Suspicion, SuspiciousAt * 0.5f);
            agent.Speed = WalkSpeed;
            started = true;
            offDuty = false;
            if (!OnDuty)
            {
                agent.Stop();
                StandAndLook(); // (off duty: where it is; the next step stands it there)
                return;
            }
            if (route != null && route.Count > 0)
                GoTo(route.GetPoint(next));
            else
                StandAndLook();
        }

        /// <summary>
        /// Along the navmesh to a place near there (the nearest point on it), at a speed; by the lift when the way takes one
        /// (as the patrol does: not carried up the wall by its link), in the state it is in. Phase 7.2.2: a place beyond
        /// its section's reach, the nearest point of the reach instead (it holds there); a lift another guard takes (or
        /// it gave up), a spot on its own floor near the place instead.
        /// </summary>
        void GoBy(Vector3 place, float speed)
        {
            chasedFor = place;
            place = ClampToReach(place, out _);
            if (Navigation.NearestPoint(place, 3.0f, out Vector3 onMesh) && InReach(onMesh))
                place = onMesh;
            chasing = place;
            if (State != GuardState.Lift)
            {
                if (StartLift(place, speed, State, out bool refused))
                    return;
                if (refused)
                    place = GroundInstead(place);
            }
            agent.IsControlled = false;
            agent.Speed = speed;
            agent.SetDestination(place);
            Goal = place;
            chasing = place;
            repath = 0.5f;
        }

        bool Arrived => !agent.HasPath && !agent.IsPathPending;

        // Near enough, and it stands: another guard is at the place already (two sent to the same one waited there for good)
        bool BlockedNearby => stateTime > 1.0f && agent.HasPath && !agent.IsPathPending && agent.RemainingDistance < 1.5f &&
                              Flat(character.Velocity).Length() < 0.1f;

        // The brain's states: each step
        void Think(float dt)
        {
            stateTime += dt;
            switch (State)
            {
                case GuardState.Suspicious:
                    // Stops and looks; more, it goes to see; nothing more, back to its way
                    // (a far noise only looked at: back to its way after the look)
                    if (Suspicion >= InvestigateAt && stateTime > 0.8f || !lookOnly && stateTime > 3.0f && Suspicion >= SuspiciousAt)
                        EnterInvestigate();
                    else if (Suspicion <= 0.0f || stateTime > 3.0f)
                        ResumePatrol();
                    break;

                case GuardState.Investigate:
                    if ((LastKnown - chasedFor).Length() > 2.0f)
                        GoBy(LastKnown, WalkSpeed); // (a newer clue)
                    if (!investigateArrived && (Arrived || BlockedNearby))
                    {
                        investigateArrived = true;
                        agent.Stop();
                        StartLooking(5.0f);
                    }
                    if (investigateArrived)
                    {
                        waited += dt;
                        if (waited >= waitTotal)
                            ResumePatrol();
                    }
                    break;

                case GuardState.Search:
                    Search(dt);
                    break;

                case GuardState.Combat:
                    Fight(dt);
                    break;
            }
        }

        void StartLooking(float seconds)
        {
            waited = 0.0f;
            waitTotal = seconds;
            lookBase = heading;
        }

        void Search(float dt)
        {
            if (stateTime > SearchSeconds)
            {
                ResumePatrol();
                return;
            }
            switch (searchStep)
            {
                case SearchStep.ToSpot:
                    if ((LastKnown - chasedFor).Length() > 2.0f)
                        GoBy(LastKnown, RunSpeed);
                    if (Arrived)
                    {
                        searchStep = SearchStep.Looking;
                        StartLooking(SearchLookSeconds);
                    }
                    break;
                case SearchStep.Looking:
                    waited += dt;
                    if (SearchPlaceMoved())
                        break;
                    if (waited >= waitTotal)
                    {
                        // On to another spot round the place (away from the others searching it)
                        if (SearchSpot(out Vector3 spot))
                        {
                            GoBy(spot, WalkSpeed * 1.3f);
                            chasedFor = LastKnown; // (the place stays the same)
                        }
                        searchStep = SearchStep.Roaming;
                    }
                    break;
                case SearchStep.Roaming:
                    if (SearchPlaceMoved())
                        break;
                    if (Arrived)
                    {
                        searchStep = SearchStep.Looking;
                        StartLooking(SearchLookSeconds);
                    }
                    break;
            }
        }

        // A newer clue (another shot) moved the place: there first
        bool SearchPlaceMoved()
        {
            if ((LastKnown - chasedFor).Length() <= 2.0f)
                return false;
            searchStep = SearchStep.ToSpot;
            GoBy(LastKnown, RunSpeed);
            return true;
        }

        /// <summary>The other guards searching (alive, not this one): where they are and where they go.</summary>
        bool NearOtherSearcher(Vector3 point, float within)
        {
            foreach (Guard g in All)
                if (!ReferenceEquals(g, this) && !g.IsDead && g.State == GuardState.Search &&
                    (Vector3.Distance(g.Goal, point) < within || Vector3.Distance(g.WorldPosition, point) < within))
                    return true;
            return false;
        }

        /// <summary>
        /// A spot round the place to search: of a few on the navmesh on the place's floor (not the ground under a roof: down
        /// by the lift again), the one farthest from the other searchers (the user: each guard its own path, not walking
        /// about together).
        /// </summary>
        bool SearchSpot(out Vector3 best)
        {
            best = LastKnown;
            float bestScore = -1.0f;
            bool found = false;
            for (int i = 0; i < 6; i++)
            {
                if (!Navigation.RandomPointAround(LastKnown, SearchRadius, out Vector3 spot) || MathF.Abs(spot.Y - LastKnown.Y) > 1.5f ||
                    !InReach(spot))
                    continue;
                float score = 1000.0f;
                foreach (Guard g in All)
                    if (!ReferenceEquals(g, this) && !g.IsDead && g.State == GuardState.Search)
                        score = MathF.Min(score, MathF.Min(Vector3.Distance(g.Goal, spot), Vector3.Distance(g.WorldPosition, spot)));
                if (score > bestScore)
                {
                    bestScore = score;
                    best = spot;
                    found = true;
                }
            }
            return found;
        }

        // ------------------------------------------------------------------------------------------------- the fight

        void Fight(float dt)
        {
            if (target == null || target.IsDead)
            {
                // The player down: it stands a moment, then back to its patrol
                agent.Stop();
                if (stateTime > 3.0f)
                    ResumePatrol();
                return;
            }
            settleTime = SeesPlayer ? settleTime + dt : MathF.Max(0.0f, settleTime - 2.0f * dt);
            reactionLeft -= dt;
            FightTactics(dt); // (Phase 5.3: the alarm by radio, cover)

            // Lost: after a while it searches where it last saw the player (ducked in cover it knows where)
            if (!SeesPlayer && sinceSeen > LoseSeconds && !InCover)
            {
                EnterSearch();
                return;
            }
            // Where it moves: to its cover (FightTactics), else stands and shoots when it sees the player near enough,
            // else goes to where it last saw it
            bool chase = (!SeesPlayer && sinceSeen > 0.8f) || targetDistance > CombatRange;
            if (HasCover)
            {
                // (FightTactics moves it)
            }
            else if (chase)
            {
                repath -= dt;
                // (at the edge of its reach, held there: not again each step)
                if (!agent.HasPath && !agent.IsPathPending && Flat(chasing - FeetPosition).Length() > 1.5f ||
                    repath <= 0.0f && (LastKnown - chasedFor).Length() > 1.0f)
                    GoBy(LastKnown, RunSpeed);
            }
            else if (agent.HasPath)
            {
                agent.Stop();
            }

            UpdateReload(dt);
            if (SeesPlayer && reactionLeft <= 0.0f && !IsReloading && !Crouched && !MovingToCover)
                FireAt(dt);
        }

        void FireAt(float dt)
        {
            if (gun == null || target == null)
                return;
            shotCooldown -= dt;
            if (shotCooldown > 0.0f || IsFlinching) // (Phase 8.3: a hit throws its aim off for a moment)
                return;
            if (Rounds <= 0)
            {
                StartReload();
                return;
            }
            // At what it sees of the player: the chest, else the head, else the hips
            int point = sightSeen[1] ? 1 : sightSeen[0] ? 0 : sightSeen[2] ? 2 : -1;
            if (point < 0)
                return;
            if (burstLeft <= 0)
                burstLeft = Weapon == GuardWeapon.Rifle ? aimRandom.Next(BurstMin, BurstMax + 1) : 1;
            Shoot(sightPoints[point]);
            Rounds--;
            burstLeft--;
            if (burstLeft > 0)
                shotCooldown = gun.ShotInterval * 1.15f;
            else if (Weapon == GuardWeapon.Rifle)
                shotCooldown = BurstPauseMin + (BurstPauseMax - BurstPauseMin) * (float)aimRandom.NextDouble();
            else
                shotCooldown = PistolPauseMin + (PistolPauseMax - PistolPauseMin) * (float)aimRandom.NextDouble();
            if (Rounds <= 0)
                StartReload();
        }

        /// <summary>Where its gun's muzzle is (the gun in its hand), its eyes if it has none.</summary>
        public Vector3 MuzzlePosition
        {
            get
            {
                Entity? held = Weapon == GuardWeapon.Rifle ? BodyRifle : BodyPistol;
                return held != null && gun != null ? Vector3.Transform(gun.Muzzle, held.WorldTransform) : Eyes;
            }
        }

        void Shoot(Vector3 aimPoint)
        {
            if (gun == null || target == null)
                return;
            Vector3 muzzle = MuzzlePosition;
            Vector3 toAim = aimPoint - muzzle;
            if (toAim.LengthSquared() < 1e-4f)
                return;
            float settle = Math.Clamp(settleTime / MathF.Max(0.1f, AimSettleSeconds), 0.0f, 1.0f);
            float spread = AimSpread * Difficulty.AimSpreadScale * (AimFirstScale + (1.0f - AimFirstScale) * settle) + target.GroundSpeed * AimMovingSpread;
            Random random = new Random(PlayerWeapon.Seed(Id, shotIndex + 1));
            Vector3 way = PlayerWeapon.InCone(Vector3.Normalize(toAim), spread, random);

            ShotResult shot = new ShotResult { From = muzzle, Direction = way, Zone = "", Index = shotIndex++ };
            if (Physics.Raycast(muzzle, way, gun.Range, out RaycastHit hit, Hitbox.ShotLayers, this))
            {
                shot.Hit = true;
                shot.Point = hit.Point;
                shot.Normal = hit.Normal;
                shot.Entity = hit.Entity;
                Entity struck = Hitbox.Resolve(hit.Entity, out string zone, out float scale);
                shot.Target = struck;
                shot.Zone = zone;
                shot.Damage = gun.Damage * DamageScale * Difficulty.DamageScale * (zone == "Head" ? HeadDamageScale : scale);
                shot.Dealt = Damage.Apply(struck, new DamageInfo
                {
                    Amount = shot.Damage, Source = this, Point = hit.Point, Direction = way, Kind = "Bullet", Zone = zone,
                });
                if (shot.Dealt && struck.Id == target.Id)
                    ShotsHitPlayer++;
            }
            else
            {
                shot.Point = muzzle + way * gun.Range;
            }
            ShotsFired++;
            WeaponEffects.Main?.Shot(shot, muzzle, way, false, muzzle, way);
            bool ownSound = Weapon == GuardWeapon.Rifle && RifleShotVariants > 0 && !string.IsNullOrEmpty(RifleShotSound);
            string shotSound = ownSound ? RifleShotSound : gun.ShotSound;
            int shotVariants = ownSound ? RifleShotVariants : gun.ShotVariants;
            if (shotVariants > 0 && !string.IsNullOrEmpty(shotSound))
                Audio.PlayOneShot(string.Format(shotSound, random.Next(1, shotVariants + 1)), muzzle, ShotVolume,
                    AudioBus.Effects, 0.93f + 0.08f * (float)random.NextDouble());
            Noise.Make(muzzle, gun.NoiseRadius, this, NoiseKind.Shot);
            if (shot.Hit && shot.Target is not Player)
                Noise.Make(shot.Point, 6.0f, this, NoiseKind.Impact);
            lastShot = shot;
            lastShotShown = 0.15f;
        }

        ShotResult lastShot;
        float lastShotShown;

        void StartReload()
        {
            if (gun == null || IsReloading)
                return;
            reloadLeft = gun.ReloadSeconds;
            reloadCue = 0;
            burstLeft = 0;
            if (State == GuardState.Combat && SeesPlayer && !HasCover)
                TakeCover(true); // (Phase 5.3: out of sight to reload)
        }

        void UpdateReload(float dt)
        {
            if (!IsReloading || gun == null)
                return;
            float into = gun.ReloadSeconds - reloadLeft;
            while (reloadCue < gun.ReloadCues.Count && into >= gun.ReloadCues[reloadCue].At)
            {
                var cue = gun.ReloadCues[reloadCue++];
                if (!string.IsNullOrEmpty(cue.Sound))
                    Audio.PlayOneShot(cue.Sound, MuzzlePosition, cue.Volume * 0.8f, AudioBus.Effects);
            }
            reloadLeft -= dt;
            if (reloadLeft <= 0.0f)
            {
                reloadLeft = 0.0f;
                Rounds = gun.Magazine;
            }
        }

        /// <summary>Hurt by the player: it knows where from, and fights.</summary>
        void Provoked(in DamageInfo damage)
        {
            if (!Senses || damage.Source is not Player player)
                return;
            target = player;
            Suspicion = 1.0f;
            Clue(player.WorldPosition);
            sinceSeen = MathF.Min(sinceSeen, LoseSeconds * 0.5f); // (it chases the place, then searches)
            if (CanReact && State != GuardState.Combat)
                EnterCombat();
            else if (State == GuardState.Combat && !HasCover && Health < MaxHealth * HurtCoverAt)
                TakeCover(false); // (Phase 5.3: hurt in the open, to cover)
        }

        // ------------------------------------------------------------------------------------------------- its body

        /// <summary>Where it faces when the brain says (the player, the clue), null: as it walks or looks round.</summary>
        Vector3? FacePoint()
        {
            switch (State)
            {
                case GuardState.Suspicious:
                    return LastKnown;
                case GuardState.Combat:
                    if (SeesPlayer && target != null)
                        return target.WorldPosition;
                    return agent.HasPath && !InCover ? null : LastKnown;
                default:
                    return null;
            }
        }

        /// <summary>Looking round (a point's wait, the investigation's or the search's spot).</summary>
        bool LookingRound =>
            (State == GuardState.Waiting && waitTotal > 0.0f) ||
            (State == GuardState.Investigate && investigateArrived) ||
            (State == GuardState.Search && searchStep == SearchStep.Looking);

        // The upper body: the gun up (aiming) in a fight and a search, reloading, else at the ready
        void AnimateUpper()
        {
            if (animator == null)
                return;
            bool rifle = Weapon == GuardWeapon.Rifle;
            string wanted = IsReloading ? (rifle ? "Reload" : "PistolReload")
                : State is GuardState.Combat or GuardState.Search ? (rifle ? "Aim" : "PistolAim")
                : (rifle ? "Ready" : "PistolReady");
            if (wanted != upper)
            {
                animator.Play(wanted, 0.2f, "UpperBody");
                upper = wanted;
            }
            float pitch = 0.0f;
            if (State == GuardState.Combat && target != null)
            {
                Vector3 to = target.WorldPosition + new Vector3(0.0f, target.CurrentHeight * 0.68f, 0.0f) - Eyes;
                pitch = MathF.Atan2(-to.Y, MathF.Max(0.1f, Flat(to).Length())) * 180.0f / MathF.PI;
            }
            animator.SetFloat("AimPitch", Math.Clamp(pitch, -60.0f, 60.0f));
            // (Phase 7.1.3: running with the rifle at the ready, the whole body is the run's, the rifle in both hands: the
            // UpperBody layer faded out in 0.2 s; aiming, reloading or with the pistol it stays over the running legs)
            float wantedWeight = gait == "Run" && upper == "Ready" ? 0.0f : 1.0f;
            upperWeight += (wantedWeight - upperWeight) * MathF.Min(1.0f, Time.DeltaTime * 15.0f);
            if (MathF.Abs(upperWeight - wantedWeight) < 0.01f)
                upperWeight = wantedWeight;
            animator.SetFloat("UpperWeight", upperWeight);
        }

        /// <summary>The UpperBody layer's weight (Phase 7.1.3: 0 running with the rifle at the ready; a test reads it).</summary>
        public float UpperWeight => upperWeight;

        // ------------------------------------------------------------------------------------------------- the debug views

        static readonly Vector4 CalmColor = new(0.3f, 0.9f, 0.4f, 1.0f), SuspiciousColor = new(1.0f, 0.9f, 0.2f, 1.0f);
        static readonly Vector4 SearchColor = new(1.0f, 0.55f, 0.1f, 1.0f), CombatColor = new(1.0f, 0.2f, 0.15f, 1.0f);
        static ulong noiseDrawnFrame;

        Vector4 StateColor => State switch
        {
            GuardState.Suspicious or GuardState.Investigate => SuspiciousColor,
            GuardState.Search => SearchColor,
            GuardState.Combat => CombatColor,
            _ => CalmColor,
        };

        static Vector4 Alpha(Vector4 c, float a) => new(c.X, c.Y, c.Z, a);

        /// <summary>
        /// Its sight (the cone: bright where it sees well, faint the corner of its eye), its suspicion (the bar over its head),
        /// its last look's rays at the player (green seen, red blocked), what it knows (a line to the place), its path, and
        /// once a frame the noises heard (rings as far as they carry).
        /// </summary>
        void DrawDebug(float dt)
        {
            lastShotShown -= dt;
            if (IsDead || !Debug.Enabled)
                return;
            Vector4 color = StateColor;
            Vector3 eyes = Eyes;
            Vector3 head = WorldPosition + new Vector3(0.0f, 2.05f, 0.0f);

            // The cone, on the level of its eyes
            const int Steps = 16;
            Vector3 Direction(float degrees)
            {
                float h = (heading + degrees) * MathF.PI / 180.0f;
                return new Vector3(-MathF.Sin(h), 0.0f, -MathF.Cos(h));
            }
            for (int i = 0; i < Steps; i++)
            {
                float a0 = -PeripheralAngle + 2.0f * PeripheralAngle * i / Steps, a1 = -PeripheralAngle + 2.0f * PeripheralAngle * (i + 1) / Steps;
                bool main = MathF.Abs((a0 + a1) * 0.5f) <= SightAngle;
                Vector3 p0 = eyes + Direction(a0) * SeeingDistance, p1 = eyes + Direction(a1) * SeeingDistance;
                Debug.DrawTriangle(eyes, p0, p1, Alpha(color, main ? 0.07f : 0.03f));
                Debug.DrawLine(p0, p1, Alpha(color, main ? 0.6f : 0.25f), 1.5f);
            }
            Debug.DrawLine(eyes, eyes + Direction(-SightAngle) * SeeingDistance, Alpha(color, 0.6f), 1.5f);
            Debug.DrawLine(eyes, eyes + Direction(SightAngle) * SeeingDistance, Alpha(color, 0.6f), 1.5f);
            Debug.DrawLine(eyes, eyes + Direction(-PeripheralAngle) * SeeingDistance, Alpha(color, 0.25f), 1.0f);
            Debug.DrawLine(eyes, eyes + Direction(PeripheralAngle) * SeeingDistance, Alpha(color, 0.25f), 1.0f);

            // The suspicion: a bar across its heading over its head, filled as far as it is
            Vector3 across = Vector3.Cross(Facing, Vector3.UnitY) * 0.35f;
            Debug.DrawLine(head - across, head + across, new Vector4(0.1f, 0.1f, 0.1f, 0.8f), 7.0f);
            if (Suspicion > 0.0f)
                Debug.DrawLine(head - across, head - across + across * 2.0f * Suspicion, color, 5.0f);
            Debug.DrawDot(head + new Vector3(0.0f, 0.15f, 0.0f), color, 5.0f);

            // Its last look at the player: a ray each, green seen, red blocked (only when the player is in its cone's reach)
            if (target != null && targetDistance <= SeeingDistance && targetAngle <= PeripheralAngle)
                for (int i = 0; i < 3; i++)
                    Debug.DrawLine(eyes, sightPoints[i], sightSeen[i] ? new Vector4(0.2f, 1.0f, 0.3f, 0.9f) : new Vector4(1.0f, 0.2f, 0.2f, 0.35f), 1.0f);

            // What it knows: the place it looks at, goes to, searches
            if (InAlert)
            {
                Debug.DrawLine(head, LastKnown + new Vector3(0.0f, 0.1f, 0.0f), Alpha(color, 0.7f), 1.5f);
                Debug.DrawDot(LastKnown + new Vector3(0.0f, 0.1f, 0.0f), color, 6.0f);
                if (State == GuardState.Search)
                    Debug.DrawCircle(LastKnown + new Vector3(0.0f, 0.1f, 0.0f), SearchRadius, Alpha(color, 0.4f), 1.0f, 32);
            }

            // Its path
            NavPath? path = agent.HasPath ? agent.Path : null;
            if (path != null)
            {
                Vector3 lift = new(0.0f, 0.08f, 0.0f);
                Vector3 previous = WorldPosition + lift;
                foreach (Vector3 corner in path.Corners)
                {
                    Debug.DrawLine(previous, corner + lift, new Vector4(0.3f, 0.85f, 1.0f, 0.8f), 2.0f);
                    previous = corner + lift;
                }
            }

            // Its last shot (a moment)
            if (lastShotShown > 0.0f)
                Debug.DrawLine(lastShot.From, lastShot.Point, new Vector4(1.0f, 0.95f, 0.6f, 0.9f), 1.5f);
            DrawTactics();
            DrawReach();

            // The noises (by one guard a frame): a ring as far as each carries, fading
            if (noiseDrawnFrame != Time.FrameCount)
            {
                noiseDrawnFrame = Time.FrameCount;
                foreach (NoiseEvent noise in Noise.Recent)
                {
                    float age = (float)(Time.GameTime - noise.Time);
                    float fade = Math.Clamp(1.0f - age / (float)Noise.KeepSeconds, 0.0f, 1.0f);
                    Vector4 ring = noise.Kind switch
                    {
                        NoiseKind.Shot => new Vector4(1.0f, 0.4f, 0.9f, 0.6f * fade),
                        NoiseKind.Impact => new Vector4(1.0f, 0.6f, 0.3f, 0.6f * fade),
                        _ => new Vector4(0.6f, 0.8f, 1.0f, 0.6f * fade),
                    };
                    Debug.DrawCircle(noise.Position + new Vector3(0.0f, 0.1f, 0.0f), noise.Radius, ring, 1.5f, noise.Radius > 20.0f ? 48 : 24);
                }
            }
        }
    }
}
