using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The death cam (the user: "so game user could know who killed the Player and from where he came"; live, not a replay):
    /// killed by a guard, the body falls as before (DeathCamFall seconds, the camera above it), then the camera moves low
    /// behind the body and turns to the guard who shot, where he is now (DeathCamTurn seconds, the game slowed to
    /// DeathCamSlowMotion meanwhile), and holds on him (DeathCamHold seconds) while he goes on: the fatal shot's line from
    /// his gun to the body fades (DeathCamShot's emitter), his way of the last seconds shows as arrows on the ground and on
    /// the minimap (GuardTrails), and the HUD's KillerMark names him over his head. Then the mission's screen (or the death's
    /// title and Fire to start again). Fire skips it. A fall, a hazard: no death cam (no one to show).
    ///
    /// The camera's place is chosen once, as the turn starts: behind the body on the line from the killer (the body low in
    /// the picture, the killer beyond it), else turned aside, higher, or from the side when he is close; each must see
    /// both over the level's walls (PhysicsLayers.Static). None does: above the two, looking down. It follows him with its
    /// turn, not its place; it looks a little toward the body too, until the hold's zoom brings him close.
    /// </summary>
    public partial class Player
    {
        /// <summary>Killed by a guard: the death cam (off: only the camera above the body, as before).</summary>
        public bool DeathCam = true;
        /// <summary>Seconds (real, not the game's slowed time): the fall seen from above, the turn to the killer, the hold on him.</summary>
        public float DeathCamFall = 1.2f, DeathCamTurn = 1.1f, DeathCamHold = 3.0f;
        /// <summary>The game's speed while the camera turns (back to full over the hold's first half second).</summary>
        public float DeathCamSlowMotion = 0.3f;
        /// <summary>
        /// The hold's zoom (from DeathCamZoomAfter seconds into it): the field of view narrowed until DeathCamZoomHeight
        /// meters show over and under the killer (not under DeathCamZoomMin degrees), the look from both to him alone.
        /// </summary>
        public float DeathCamZoomAfter = 0.8f, DeathCamZoomHeight = 3.2f, DeathCamZoomMin = 18.0f;
        /// <summary>A particle emitter (Rate 0, still dots; Weapon Effects' child) that draws the fatal shot's line, a dot every DeathCamShotSpacing meters.</summary>
        public Entity? DeathCamShot;
        public float DeathCamShotSpacing = 0.18f;
        /// <summary>The killer's way on the ground: the arrows' texture, size (meters), spacing, color and seconds.</summary>
        public string DeathCamArrow = "Assets/Textures/UI/MapArrow.png";
        public float DeathCamArrowSize = 0.8f, DeathCamArrowEvery = 1.4f, DeathCamArrowSeconds = 8.0f;
        public Vector4 DeathCamArrowColor = new Vector4(1.0f, 0.22f, 0.12f, 0.8f);

        /// <summary>The death cam runs (from the death until the hold ends or Fire skips it).</summary>
        public bool DeathCamActive => deathCamKiller != null && deathCamTime < DeathCamLength;
        /// <summary>It shows the killer (from the turn's middle to its end): the HUD names him, the minimap shows his way.</summary>
        public bool DeathCamShowsKiller => DeathCamActive && deathCamTime >= DeathCamFall + 0.5f * DeathCamTurn;
        /// <summary>The guard who killed the player (null: something else did, or alive). A test and the HUD read it.</summary>
        public Guard? Killer => IsDead ? deathCamKiller : null;
        /// <summary>
        /// Dead, seconds the death's screen has been coming (the HUD's darkening, its title): after the death cam, else since
        /// dying.
        /// </summary>
        public float DeathScreenSeconds => !IsDead ? 0.0f : deathCamKiller == null ? deadSeconds : MathF.Max(0.0f, deathCamTime - DeathCamLength);
        /// <summary>Death cams shown so far, and skipped (a test reads them).</summary>
        public int DeathCams { get; private set; }
        public int DeathCamsSkipped { get; private set; }

        float DeathCamLength => DeathCamFall + DeathCamTurn + DeathCamHold;

        Guard? deathCamKiller;
        float deathCamTime;           // real seconds since dying (not while paused)
        bool deathCamPlaced;          // the camera's place chosen (as the turn starts)
        Vector3 deathCamPosition;
        bool deathCamOverhead;        // looking down at both (no place saw them)
        Vector3 deathCamShotFrom, deathCamShotTo;
        bool deathCamSlowed;          // Time.TimeScale is ours to give back
        ulong deathCamSkipFrame = ulong.MaxValue; // (Fire skipped it in this frame: the same press doesn't start again)
        ParticleEmitter? deathCamShotEmitter;

        // OnDied: a guard's shot starts the death cam
        void StartDeathCam(in DamageInfo damage)
        {
            deathCamKiller = null;
            deathCamTime = 0.0f;
            deathCamPlaced = false;
            if (!DeathCam || damage.Source is not Guard killer || !killer.IsAlive)
                return;
            deathCamKiller = killer;
            deathCamShotFrom = killer.MuzzlePosition;
            deathCamShotTo = damage.Point;
            DeathCams++;
            Log.Info($"{Name}: death cam on {killer.Name} ({Vector3.Distance(killer.WorldPosition, WorldPosition):0} m)");
        }

        // Respawn, a skip: the game's speed given back
        void EndDeathCam(bool keepKiller)
        {
            if (deathCamSlowed)
            {
                if (!PauseMenu.IsPaused && !Mission.ScreenShown)
                    Time.TimeScale = 1.0f;
                deathCamSlowed = false;
            }
            if (keepKiller)
                deathCamTime = MathF.Max(deathCamTime, DeathCamLength);
            else
            {
                deathCamKiller = null;
                deathCamTime = 0.0f;
                if (camera != null)
                    camera.FieldOfView = baseFieldOfView; // (the zoom's)
            }
        }

        // Dead, each frame before the camera is placed: Fire skips
        void UpdateDeathCamInput()
        {
            if (!DeathCamActive || PauseMenu.BlocksGame || Mission.ScreenShown)
                return;
            if (Input.WasPressed("Fire"))
            {
                DeathCamsSkipped++;
                deathCamSkipFrame = Time.FrameCount;
                EndDeathCam(keepKiller: true);
                Log.Info($"{Name}: death cam skipped");
            }
        }

        // The same press that skipped doesn't start again (the fixed step after the frame's update reads it too)
        bool DeathCamHoldsRespawn => DeathCamActive || Time.FrameCount == deathCamSkipFrame;

        /// <summary>
        /// Dead, each frame: the camera above the body (position, pitch, yaw: UpdateDeathView's) turned to the killer as
        /// the death cam goes on. Its time runs in real seconds, not while paused or on the mission's screen.
        /// </summary>
        void ApplyDeathCam(ref Vector3 position, ref float pitch, ref float yaw, Vector3 pivot)
        {
            Guard? killer = deathCamKiller;
            if (killer == null || !killer.IsAlive)
            {
                if (deathCamKiller != null)
                    EndDeathCam(keepKiller: false);
                return;
            }
            bool stopped = PauseMenu.IsPaused || Mission.ScreenShown;
            bool wasActive = DeathCamActive;
            if (!stopped)
                deathCamTime += Time.UnscaledDeltaTime;
            float turnStart = DeathCamFall, holdStart = DeathCamFall + DeathCamTurn;
            if (deathCamTime < turnStart)
                return;

            Vector3 target = KillerChest(killer);
            if (!deathCamPlaced)
            {
                deathCamPlaced = true;
                deathCamPosition = ChooseDeathCamPlace(pivot, target, out deathCamOverhead);
                ShowFatalShot();
                ShowKillerWay(killer);
            }

            // The game's speed: slowed over the turn's first half, back over the hold's first half second
            if (!stopped)
            {
                float scale = 1.0f;
                if (wasActive && DeathCamActive)
                {
                    float into = deathCamTime - turnStart;
                    scale = deathCamTime < holdStart ? Lerp(1.0f, DeathCamSlowMotion, Smooth(into / MathF.Max(0.01f, 0.5f * DeathCamTurn)))
                        : Lerp(DeathCamSlowMotion, 1.0f, Smooth((deathCamTime - holdStart) / 0.5f));
                }
                if (scale < 0.999f || deathCamSlowed)
                {
                    Time.TimeScale = scale;
                    deathCamSlowed = scale < 0.999f;
                }
            }

            // The look: toward the killer and a little toward the body, then (zooming) at him alone; overhead: at the middle
            float zoom = deathCamOverhead ? 0.0f : Smooth((deathCamTime - holdStart - DeathCamZoomAfter) / 0.9f);
            Vector3 toKiller = target - deathCamPosition, toBody = pivot - deathCamPosition;
            if (toKiller.LengthSquared() < 1e-6f || toBody.LengthSquared() < 1e-6f)
                return;
            Vector3 look = deathCamOverhead ? 0.5f * (toKiller + toBody) :
                Vector3.Normalize(toKiller) * (0.8f + 0.2f * zoom) + Vector3.Normalize(toBody) * (0.2f - 0.2f * zoom);
            if (look.LengthSquared() < 1e-6f)
                return;
            look = Vector3.Normalize(look);
            if (camera != null)
            {
                float far = toKiller.Length();
                float tight = Math.Clamp(2.0f * MathF.Atan(DeathCamZoomHeight / far) * 180.0f / MathF.PI, DeathCamZoomMin, baseFieldOfView);
                float fov = Lerp(baseFieldOfView, tight, zoom);
                if (MathF.Abs(camera.FieldOfView - fov) > 0.01f)
                    camera.FieldOfView = fov;
            }
            float camYaw = MathF.Atan2(-look.X, -look.Z) * 180.0f / MathF.PI;
            float camPitch = Math.Clamp(MathF.Asin(Math.Clamp(-look.Y, -1.0f, 1.0f)) * 180.0f / MathF.PI, -80.0f, 85.0f);

            float s = Smooth((deathCamTime - turnStart) / MathF.Max(0.01f, DeathCamTurn));
            position = Vector3.Lerp(position, deathCamPosition, s);
            pitch = Lerp(pitch, camPitch, s);
            yaw += s * WrapDegrees(camYaw - yaw);
        }

        // Where the killer is seen: his chest (lying: the ground he lies on)
        static Vector3 KillerChest(Guard killer) => killer.WorldPosition + new Vector3(0.0f, killer.IsDead ? 0.3f : 1.35f, 0.0f);

        // The camera's place: the first that sees the body and the killer over the level's walls
        Vector3 ChooseDeathCamPlace(Vector3 body, Vector3 killer, out bool overhead)
        {
            overhead = false;
            Vector3 to = killer - body;
            Vector3 level = new Vector3(to.X, 0.0f, to.Z);
            float distance = level.Length();
            Vector3 ahead = distance > 0.01f ? level / distance : LevelLook(deathYaw);
            Vector3 side = new Vector3(-ahead.Z, 0.0f, ahead.X);
            var places = new List<Vector3>();
            if (distance > 5.0f)
            {
                // Behind the body, a little to the side (over its shoulder), the killer beyond it
                foreach (float turn in new[] { 0.0f, 30.0f, -30.0f, 60.0f, -60.0f })
                {
                    float a = turn * MathF.PI / 180.0f;
                    Vector3 back = -(ahead * MathF.Cos(a) + side * MathF.Sin(a));
                    places.Add(body + back * 3.0f + side * 0.6f + new Vector3(0.0f, 1.45f, 0.0f));
                }
                places.Add(body - ahead * 1.6f + new Vector3(0.0f, 2.4f, 0.0f));
            }
            else
            {
                // Close: from the side, both in the picture
                Vector3 middle = 0.5f * (body + killer);
                foreach (float sign in new[] { 1.0f, -1.0f })
                {
                    places.Add(middle + side * sign * 3.8f + new Vector3(0.0f, 1.3f, 0.0f));
                    places.Add(middle + side * sign * 2.6f - ahead * 1.5f + new Vector3(0.0f, 2.2f, 0.0f));
                }
            }
            // (first one with room round it: not against a container's side; then any)
            foreach (bool roomy in new[] { true, false })
                foreach (Vector3 place in places)
                    if ((!roomy || Physics.OverlapSphere(place, 0.9f, PhysicsLayers.Static).Length == 0) &&
                        Reaches(body, place) && Sees(place, killer) && Sees(place, body))
                        return place;

            // None: above the two, as high as the ceiling lets it (a room's: under it), looking down
            overhead = true;
            Vector3 over = 0.5f * (body + killer);
            float want = MathF.Min(4.0f + 0.6f * distance, 25.0f);
            if (Physics.SphereCast(body, viewSettings.Radius, Vector3.UnitY, want, out RaycastHit hit, PhysicsLayers.Static, this))
                want = MathF.Max(0.6f, hit.Distance - 0.1f);
            return new Vector3(over.X, body.Y + want, over.Z) - ahead * MathF.Min(2.0f, 0.2f * distance);
        }

        // The camera gets there from the body without going through a wall
        bool Reaches(Vector3 from, Vector3 to)
        {
            Vector3 d = to - from;
            float length = d.Length();
            return length < 0.01f || !Physics.SphereCast(from, viewSettings.Radius, d / length, length, out _, PhysicsLayers.Static, this);
        }

        // Nothing of the level between the two (the last half meter left: the body's own ground, the killer's cover)
        bool Sees(Vector3 from, Vector3 to)
        {
            Vector3 d = to - from;
            float length = d.Length();
            return length < 0.6f || !Physics.Raycast(from, d / length, length - 0.5f, out _, PhysicsLayers.Static, this);
        }

        static Vector3 LevelLook(float yawDegrees)
        {
            float a = yawDegrees * MathF.PI / 180.0f;
            return new Vector3(-MathF.Sin(a), 0.0f, -MathF.Cos(a));
        }

        // The fatal shot's line: still dots along it (a streak grows with its particle's age: a still one has none), as many
        // as the emitter holds
        void ShowFatalShot()
        {
            deathCamShotEmitter ??= DeathCamShot?.GetComponent<ParticleEmitter>();
            if (deathCamShotEmitter == null)
                return;
            Vector3 d = deathCamShotTo - deathCamShotFrom;
            float length = d.Length();
            if (length < 1.0f)
                return;
            Vector3 way = d / length;
            int count = Math.Clamp((int)(length / MathF.Max(0.05f, DeathCamShotSpacing)), 2, 250);
            float step = length / count;
            for (int i = 0; i < count; i++)
                deathCamShotEmitter.Emit(1, new ParticleBurst(deathCamShotFrom + way * (step * (i + 0.5f)), way, 0.001f));
        }

        // The killer's way of the last seconds: arrows on the ground along it, pointing the way he went
        void ShowKillerWay(Guard killer)
        {
            IReadOnlyList<Vector3> way = GuardTrails.Way(killer, DeathCamArrowEvery);
            for (int i = 1; i < way.Count; i++)
            {
                Vector3 d = way[i] - way[i - 1];
                if (new Vector2(d.X, d.Z).LengthSquared() < 0.04f)
                    continue;
                Vector3 at = 0.5f * (way[i] + way[i - 1]);
                if (!Physics.Raycast(at + new Vector3(0.0f, 0.5f, 0.0f), -Vector3.UnitY, 2.0f, out RaycastHit ground, PhysicsLayers.Static, this))
                    continue;
                // (the decal's x is along -z turned by the angle about the normal: the arrow's tip along the way)
                float angle = MathF.Atan2(d.Z, d.X) * 180.0f / MathF.PI;
                Decals.Spawn(DeathCamArrow, ground.Point, ground.Normal, DeathCamArrowSize, 0.6f, angle, DeathCamArrowColor, DeathCamArrowSeconds);
            }
        }

        static float Smooth(float t)
        {
            t = Math.Clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        static float Lerp(float a, float b, float t) => a + (b - a) * t;

        static float WrapDegrees(float a)
        {
            a %= 360.0f;
            return a > 180.0f ? a - 360.0f : a < -180.0f ? a + 360.0f : a;
        }
    }

    /// <summary>
    /// Where each guard went in the last Keep seconds (the death cam's: the killer's way), a point every Every seconds,
    /// recorded by the player while alive. Read by polling; the last Play's dropped.
    /// </summary>
    public static class GuardTrails
    {
        public const float Every = 0.4f, Keep = 10.0f;

        static readonly Dictionary<Guard, List<(double Time, Vector3 Position)>> trails = new(ReferenceEqualityComparer.Instance);
        static double last = double.NegativeInfinity;

        /// <summary>Each frame: a point for every guard when Every seconds passed; the older than Keep go.</summary>
        public static void Record()
        {
            double now = Time.GameTime;
            if (now < last)
            {
                trails.Clear(); // (a new Play)
                last = double.NegativeInfinity;
            }
            if (now - last < Every)
                return;
            last = now;
            foreach (Guard guard in Guard.All)
            {
                if (guard.IsDead)
                    continue;
                if (!trails.TryGetValue(guard, out var trail))
                    trails[guard] = trail = new List<(double, Vector3)>();
                trail.Add((now, guard.WorldPosition));
                int old = 0;
                while (old < trail.Count && now - trail[old].Time > Keep)
                    old++;
                if (old > 0)
                    trail.RemoveRange(0, old);
            }
            List<Guard>? gone = null;
            foreach (Guard g in trails.Keys)
                if (!g.IsAlive)
                    (gone ??= new List<Guard>()).Add(g);
            if (gone != null)
                foreach (Guard g in gone)
                    trails.Remove(g);
        }

        /// <summary>A guard's way, oldest first, a point every spacing meters at the least, ending where he is now.</summary>
        public static IReadOnlyList<Vector3> Way(Guard guard, float spacing)
        {
            var way = new List<Vector3>();
            if (trails.TryGetValue(guard, out var trail))
                foreach (var (_, p) in trail)
                    if (way.Count == 0 || Vector3.Distance(way[^1], p) >= spacing)
                        way.Add(p);
            Vector3 now = guard.WorldPosition;
            if (way.Count == 0 || Vector3.Distance(way[^1], now) >= 0.5f * spacing)
                way.Add(now);
            return way;
        }
    }
}
