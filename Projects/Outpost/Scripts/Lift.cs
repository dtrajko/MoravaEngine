using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A lift's platform (docs/games/Shooter_Plan.html, Phase 4.2: the user, 2026-11-29, a lift instead of the ladder's
    /// climb), made by the level builder from a building's Lifts (Tools/LevelBuilder): an open platform on a wall's
    /// outside, in a frame of guide posts, from the ground (its start) to the roof, Height over it. A Kinematic body: it
    /// carries whoever stands on it (and its railings, its children, go with it). Use on its control panel sends it to the
    /// other end ("E  LIFT UP" / "E  LIFT DOWN"); a call panel at either end (LiftCall) brings it there. It speeds up,
    /// runs at Speed, slows to a stop at the end; its motor sounds while it moves (its AudioSource), a clunk as it starts
    /// and stops. Its Nav Link (Link: Ladder, both ways) takes the guards' paths up and down.
    /// Phase 6.2 (the user: lifts on most buildings, to get up and down easily): Stops, the heights it stops at (a floor's
    /// each, the roof's; without them its two ends). Its Level is the stop it is at (0 the lowest); Use goes to the next
    /// stop up or down, between them the way the rider looks (up or down); a call panel at each stop (LiftCall.Level).
    /// </summary>
    public class Lift : Entity, IUsable, IStandOnUsable
    {
        /// <summary>Meters it travels: from its slab resting on the ground to its top over the roof (the level builder: the roof's height less the slab's).</summary>
        public float Height = 6.0f;

        /// <summary>Its Nav Link: the guards' way up and down.</summary>
        public Entity? Link;

        /// <summary>
        /// Its control panel's lit arrows (Phase 5.2, the user's reference: a lift's panel with the arrow of its way lit):
        /// models over the pale arrows, shown while it goes up, down.
        /// </summary>
        public Entity? LitUp, LitDown;

        /// <summary>
        /// Meters over its start it stops at, lowest first, as text ("0 3.5 7 10.38"; Phase 6.2: the level builder writes a
        /// floor's each); empty: 0 and Height, its two ends.
        /// </summary>
        public string Stops = "";

        /// <summary>Meters per second at full speed, and seconds to reach it (and to stop from it).</summary>
        public float Speed = 1.2f, RampSeconds = 0.8f;

        /// <summary>Meters from the eyes to its control panel it can be used from.</summary>
        public float Reach = 1.6f;

        public string StartSound = "Assets/Audio/Lift_Start.wav", StopSound = "Assets/Audio/Lift_Stop.wav";

        /// <summary>The control panel on its right railing, in the platform's space (Tools/LevelBuilder: lift_platform_model).</summary>
        public static readonly Vector3 PanelLocal = new(-0.62f, 1.0f, 1.05f);

        float baseY, height, velocity;
        float[] stops = { 0.0f, 1.0f };
        int target;
        bool moving;
        AudioSource? motor;

        static readonly List<Lift> all = new();

        /// <summary>The scene's lifts (the guards find theirs on their paths, Phase 5.1).</summary>
        public static IReadOnlyList<Lift> All
        {
            get
            {
                all.RemoveAll(l => !l.IsAlive);
                return all;
            }
        }

        /// <summary>It is on its way to the other end.</summary>
        public bool Moving => moving;

        /// <summary>The stop it is going to while Moving (0 the lowest: the ground; the last the roof).</summary>
        public int Target => target;

        /// <summary>The stop it is at (or nearest): 0 the lowest; with two, 1 the roof.</summary>
        public int Level
        {
            get
            {
                int nearest = 0;
                for (int i = 1; i < stops.Length; i++)
                    if (MathF.Abs(stops[i] - height) < MathF.Abs(stops[nearest] - height))
                        nearest = i;
                return nearest;
            }
        }

        /// <summary>How many stops it has (2: its two ends).</summary>
        public int StopCount => stops.Length;

        /// <summary>Meters over its start of a stop.</summary>
        public float StopHeight(int level) => stops[Math.Clamp(level, 0, stops.Length - 1)];

        /// <summary>The top stop's index.</summary>
        public int TopLevel => stops.Length - 1;

        /// <summary>Meters it is over the ground (0 to Height).</summary>
        public float Raised => height;

        Vector3[]? landings;

        /// <summary>
        /// Where its Nav Links meet a stop (the guards' paths: Phase 7.3.2): the foot's end of Link at stop 0, its upper
        /// end at stop 1, the stops over it as high again as they are over stop 1 (the level builder's "Link 2", "Link 3"
        /// go from each stop's landing to the next one's, straight up). Null without a Link.
        /// </summary>
        public Vector3[]? Landings
        {
            get
            {
                if (landings != null)
                    return landings;
                NavLink? link = Link?.GetComponent<NavLink>();
                if (link == null)
                    return null;
                Vector3 start = link.Start, end = link.End;
                Vector3 foot = start.Y <= end.Y ? start : end, first = start.Y <= end.Y ? end : start;
                landings = new Vector3[stops.Length];
                landings[0] = foot;
                for (int i = 1; i < stops.Length; i++)
                    landings[i] = first + new Vector3(0.0f, stops[i] - stops[1], 0.0f);
                return landings;
            }
        }

        protected override void OnCreate()
        {
            baseY = Translation.Y;
            stops = ParseStops(Stops, Height);
            motor = GetComponent<AudioSource>();
            Audio.Preload(StartSound);
            Audio.Preload(StopSound);
            Usables.Add(this);
            all.Add(this);
            ShowLit();
            // A body dragged off the platform or onto it isn't caught by its arms and legs on the railings (a player and a
            // guard still don't walk through them)
            string lift = Name.EndsWith(" Platform") ? Name[..^" Platform".Length] : Name;
            foreach (string side in new[] { "Right", "Left", "Outside Right", "Outside Left" })
                if (Scene.FindEntityByName($"{lift} Railing {side}") is Entity railing)
                    Ragdoll.PassThrough(railing);
        }

        /// <summary>The stops from their text (heights, lowest first); none or one: 0 and height.</summary>
        public static float[] ParseStops(string text, float height)
        {
            var list = new List<float>();
            foreach (string part in text.Split(new[] { ' ', ',' }, StringSplitOptions.RemoveEmptyEntries))
                if (float.TryParse(part, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out float v))
                    list.Add(v);
            list.Sort();
            return list.Count >= 2 ? list.ToArray() : new[] { 0.0f, height };
        }

        bool litUp = true, litDown = true; // (shown as the scene has them: the first ShowLit hides them)

        // The panel's arrow of the way it goes, lit while it goes
        void ShowLit()
        {
            bool up = moving && stops[target] > height, down = moving && stops[target] < height;
            if (up != litUp)
                SetShown(LitUp, litUp = up);
            if (down != litDown)
                SetShown(LitDown, litDown = down);
        }

        /// <summary>A model shown or hidden (an entity without one: nothing).</summary>
        internal static void SetShown(Entity? entity, bool shown)
        {
            Model? model = entity?.GetComponent<Model>();
            if (model != null)
                model.Visible = shown;
        }

        protected override void OnUpdate(float dt) => ShowLit();

        /// <summary>The panel's arrows lit now (a test reads them).</summary>
        public bool LitUpShown => litUp;
        public bool LitDownShown => litDown;

        /// <summary>Sends it to a stop (0 the lowest, the ground); nothing while it moves or when it is there.</summary>
        public void Send(int level)
        {
            level = Math.Clamp(level, 0, stops.Length - 1);
            if (moving || MathF.Abs(height - stops[level]) < 0.01f)
                return;
            bool goingUp = stops[level] > height;
            target = level;
            moving = true;
            velocity = 0.0f;
            Audio.PlayOneShot(StartSound, WorldPosition, 0.8f);
            motor?.Play();
            Log.Info($"{Name}: going {(goingUp ? "up" : "down")} to stop {level} ({stops[level]:0.##} m)");
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (!moving)
                return;
            float goal = stops[target];
            float distance = goal - height;
            float acceleration = Speed / MathF.Max(0.05f, RampSeconds);
            // Full speed, or what still stops it at the end (v² = 2 a d)
            float wanted = MathF.Sign(distance) * MathF.Min(Speed, MathF.Sqrt(2.0f * acceleration * MathF.Abs(distance)) + 0.05f);
            velocity += Math.Clamp(wanted - velocity, -acceleration * dt, acceleration * dt);
            float step = velocity * dt;
            if (MathF.Abs(distance) < 0.002f || MathF.Abs(step) >= MathF.Abs(distance))
            {
                height = goal;
                velocity = 0.0f;
                moving = false;
                motor?.Stop();
                Audio.PlayOneShot(StopSound, WorldPosition, 0.9f);
            }
            else
                height += step;
            Translation = new Vector3(Translation.X, baseY + height, Translation.Z);
        }

        /// <summary>The platform's floor in its own space (Tools/LevelBuilder: LIFT_WIDTH, LIFT_STANDOFF, LIFT_DEPTH).</summary>
        public const float HalfWidth = 0.7f, Near = 0.04f, Far = 1.34f;

        /// <summary>Feet on the platform's floor (within its railings, at its height): Use works it wherever the look is.</summary>
        public bool IsStoodOn(Vector3 feet)
        {
            if (!Matrix4x4.Invert(WorldTransform, out Matrix4x4 toLocal))
                return false;
            Vector3 local = Vector3.Transform(feet, toLocal);
            return MathF.Abs(local.X) <= HalfWidth && local.Z >= Near && local.Z <= Far && local.Y > -0.1f && local.Y < 0.4f;
        }

        /// <summary>
        /// The floor of a lift's platform under (or over) a place, between the heights least and most: for what looks for the
        /// level's floor with a ray, which doesn't meet a platform (a Kinematic body). False: none there.
        /// </summary>
        public static bool FloorUnder(Vector3 at, float least, float most, out float floor)
        {
            floor = 0.0f;
            foreach (Lift lift in All)
            {
                Vector3 place = lift.WorldPosition;
                if (place.Y < least || place.Y > most || MathF.Abs(at.X - place.X) > 2.0f || MathF.Abs(at.Z - place.Z) > 2.0f ||
                    !lift.IsStoodOn(new Vector3(at.X, place.Y, at.Z)))
                    continue;
                floor = place.Y;
                return true;
            }
            return false;
        }

        /// <summary>The middle of its floor, in its own space (a rider stands there: Phase 5.1's guards).</summary>
        public static readonly Vector3 Middle = new(0.0f, 0.0f, (Near + Far) * 0.5f);

        /// <summary>
        /// Where a held body's shoulders go on a ride, on the platform's floor: by the wall, on the side they are on, so that
        /// the body lies in toward the entry, most of it on the platform.
        /// </summary>
        public Vector3 ShouldersPlace(Vector3 shoulders)
        {
            float side = Matrix4x4.Invert(WorldTransform, out Matrix4x4 toLocal) && Vector3.Transform(shoulders, toLocal).X < 0.0f ? -1.0f : 1.0f;
            return OnPlatform(new Vector3(side * (HalfWidth - 0.35f), 0.0f, Near + 0.3f));
        }

        /// <summary>Meters out from the wall where one waits for it at the foot: in front of the entry, clear of the platform.</summary>
        public const float EntryOut = 2.0f;

        /// <summary>A point of its floor (in its own space) in the world, where it is now.</summary>
        public Vector3 OnPlatform(Vector3 local) => Vector3.Transform(local, WorldTransform);

        /// <summary>The ground at its foot, outFromWall meters out from the wall (where its floor rests at the foot, a little under).</summary>
        public Vector3 Ground(float outFromWall)
        {
            Vector3 at = Vector3.Transform(new Vector3(0.0f, 0.0f, outFromWall), WorldTransform);
            at.Y -= height + 0.1f;
            return at;
        }

        // Use: standing on it (IStandOnUsable), or looking at its control panel from beside it
        public Vector3 UsePoint(Vector3 eyes) => Vector3.Transform(PanelLocal, WorldTransform);
        public float UseReach => Reach;
        public string UseText => moving ? "MOVING" : GoesUp ? "LIFT UP" : "LIFT DOWN";
        public bool CanUse => !moving;
        public void Use(Player player) => Send(GoesUp ? Level + 1 : Level - 1);

        // Up from the lowest stop, down from the top; between, the way the rider looks (Phase 6.2)
        bool GoesUp => Level == 0 || (Level < stops.Length - 1 && Usables.Look.Y >= 0.0f);
    }

    /// <summary>
    /// A lift's call panel at one of its stops (Level: 0 the ground, 1 the roof; Phase 6.2: a floor's between): Use brings the lift there ("E  CALL
    /// LIFT"); the lift there already, no prompt (nothing to do); on its way, "LIFT MOVING". Phase 5.2: its button's arrow
    /// (up at the foot, down at the top) lit while the lift comes to this end (Lit: the lit arrow's model).
    /// </summary>
    public class LiftCall : Entity, IUsable
    {
        public Entity? Lift;
        public int Level;
        public float Reach = 1.6f;
        public Entity? Lit;

        Lift? lift;
        bool lit = true; // (as the scene has it: the first update hides it)

        /// <summary>Its arrow lit now (a test reads it).</summary>
        public bool LitShown => lit;

        protected override void OnCreate()
        {
            lift = Lift as Lift;
            if (Lift != null && lift == null)
                Log.Warn($"{Name}: its Lift has no Lift script");
            Usables.Add(this);
            ShowLit();
        }

        protected override void OnUpdate(float dt) => ShowLit();

        void ShowLit()
        {
            bool coming = lift != null && lift.Moving && lift.Target == Level;
            if (coming != lit)
                Outpost.Lift.SetShown(Lit, lit = coming);
        }

        public Vector3 UsePoint(Vector3 eyes) => WorldPosition;
        public float UseReach => Reach;
        // (the lift already at this end: nothing to say, no prompt)
        public string UseText => lift == null ? "OUT OF ORDER" : lift.Moving ? "LIFT MOVING" : lift.Level == Level ? "" : "CALL LIFT";
        public bool CanUse => lift != null && !lift.Moving && lift.Level != Level;
        public void Use(Player player) => lift?.Send(Level);
    }
}
