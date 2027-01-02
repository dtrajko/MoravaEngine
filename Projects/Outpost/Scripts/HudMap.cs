using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The HUD's map (docs/games/Shooter_Plan.html, Phase 3.4): a camera straight above the player draws the level into a
    /// render texture (Minimap.mrtex) that a UI image at the top left shows, turned with the player's view (its facing is up,
    /// "N" on the rim says where north is). Map (M, the D-pad's up) opens the big map over the screen's middle instead: the
    /// whole level, north up (BigMap.mrtex, its own camera), the player's arrow turned to the view; again, closed.
    ///
    /// The plan of the player's floor: the cameras' near clip is a plane CutAbove meters over the floor the player last
    /// stood on, so the roofs and the floors above are cut away and the walls show cut below the doors' tops. The cameras
    /// look straight down (Pitch), so the cut is level (Phase 7.2.3, the user's screenshot: the red containers' tops
    /// flickered on the minimap; the cameras leant 1 degree then, the engine's most, and the cut leant with them, turning
    /// with the minimap). The floor it is cut at moves only when the player stands FloorStep meters higher or lower, and
    /// to a story's height (StoryHeight) when it is that near one: walking up a slope or a step doesn't move the cut every
    /// frame. The terrain isn't cut (the cameras' Cut Terrain off: the hills over the cut show whole, not the sky through
    /// them), nor hazed (Haze off). Each camera draws only while its map shows (Camera.Enabled), every DrawEvery frames.
    ///
    /// The marks over the pictures are UI images found by name ("Minimap Mark 1".., "Big Map Mark 1"..), given their
    /// texture (Tools/Textures/GenerateHudTextures.py) and color each frame: the pickups while they can be taken, the
    /// training dummies (the guards from Phase 5; grey while down) and the objectives not done, which stay on the
    /// minimap's rim when they are off it; an objective that is a pickup frames the pickup's mark (twice its size, under
    /// it). Marks on another floor than the player's are faded.
    /// </summary>
    public class HudMap : Entity
    {
        public Entity? Player;
        /// <summary>The HUD (its objectives' panel hides the big map while shown).</summary>
        public Entity? Hud;
        public Entity? MinimapCamera, BigMapCamera;
        /// <summary>The minimap (its frame), its picture (the marks' parent), the "N" on its rim and the player's arrow.</summary>
        public Entity? Minimap, MinimapView, MinimapNorth, MinimapPlayer;
        /// <summary>The big map (its frame), its picture, the player's arrow, its title (the floor) and its hint.</summary>
        public Entity? BigMap, BigMapView, BigMapPlayer, BigMapTitle, BigMapHint;

        // ---- The cut and the cameras: CameraHeight over the cut, seeing Depth meters below it
        /// <summary>The cameras' tilt down: straight down (the yaw turns the picture: src/Scene/SceneData.cpp, PlaceCamera).</summary>
        public const float Pitch = 90.0f;
        public float CutAbove = 1.6f;
        public float StoryHeight = 3.5f;
        /// <summary>Meters the player stands higher or lower before the map is cut at the new height.</summary>
        public float FloorStep = 0.6f;
        /// <summary>A floor this near a story's height (a multiple of StoryHeight) is cut at that height.</summary>
        public float FloorSnap = 0.35f;
        public float CameraHeight = 150.0f;
        public float Depth = 30.0f;

        /// <summary>Meters across the minimap.</summary>
        public float MinimapRange = 44.0f;
        /// <summary>The big map's middle (x, z) and the meters across it: the greybox's ground with a margin.</summary>
        public Vector2 BigMapCenter = new Vector2(0.0f, 0.0f);
        public float BigMapRange = 86.0f;

        // ---- The marks
        public string MarkTexture = "Assets/Textures/UI/Map{0}.png";
        public float MarkSize = 22.0f, BigMarkSize = 26.0f;
        /// <summary>A mark this many meters above or below the player's floor is on another floor: its alpha times OtherFloorAlpha.</summary>
        public float OtherFloor = 2.2f;
        public float OtherFloorAlpha = 0.35f;
        public Vector4 GuardColor = new Vector4(0.95f, 0.22f, 0.15f, 1.0f), DownColor = new Vector4(0.6f, 0.6f, 0.6f, 0.8f);

        /// <summary>Phase 7.1.1: a guard about to raise the alarm (a body found, on its radio): the HUD's warning's orange.</summary>
        public Vector4 CallingColor = new Vector4(1.0f, 0.6f, 0.1f, 1.0f);
        public Vector4 HealthColor = new Vector4(0.35f, 0.9f, 0.4f, 1.0f), ArmorColor = new Vector4(0.45f, 0.7f, 1.0f, 1.0f);
        public Vector4 AmmoColor = new Vector4(0.95f, 0.85f, 0.35f, 1.0f), ObjectiveColor = new Vector4(1.0f, 1.0f, 1.0f, 1.0f);

        // ---- Phase 7.2.1 (the user: "I need next goal very clearly displayed on the minimap or large map")
        /// <summary>
        /// The current objective's (Objectives.Current) mark: GoalScale times a mark's size, pulsing, in GoalColor (the
        /// waypoint's), with its label beside it (a text under each map's picture: its short name, its distance, its floors);
        /// the other objectives' marks smaller and dimmer.
        /// </summary>
        public Entity? GoalLabel, BigGoalLabel;
        public float GoalScale = 1.8f;
        public Vector4 GoalColor = new Vector4(1.0f, 0.82f, 0.3f, 1.0f);
        public float OtherObjectiveScale = 0.9f, OtherObjectiveAlpha = 0.55f;

        // ---- The death cam (Player.DeathCamShowsKiller): the killer larger, pulsing, kept on the rim; his way as small dots
        public float KillerScale = 1.7f, WayScale = 0.45f, WaySpacing = 2.0f;
        public Vector4 WayColor = new Vector4(1.0f, 0.3f, 0.2f, 0.75f);

        /// <summary>The big map shows (Map pressed, and nothing in its way).</summary>
        public bool BigMapShown { get; private set; }
        /// <summary>Map was pressed to open it (it may be hidden meanwhile: paused, dead, the objectives' panel).</summary>
        public bool BigMapOpen { get; private set; }
        /// <summary>The floor the map is cut at (the height the player last stood at) and the cut's height.</summary>
        public float FloorHeight => floorY;
        public float CutHeight => floorY + CutAbove;
        /// <summary>The marks shown on each map this frame (a test reads them).</summary>
        public int MinimapMarks { get; private set; }
        public int BigMapMarks { get; private set; }

        Player? player;
        Hud? hud;
        Morava.Camera? minimapCamera, bigMapCamera;
        UIRect? minimapRect, bigMapRect, minimapViewRect, bigMapViewRect, northRect, bigPlayerRect;
        UIText? bigTitle, bigHint, goalLabel, bigGoalLabel;
        UIRect? goalLabelRect, bigGoalLabelRect;
        float goalPulse;
        readonly List<(UIRect? Rect, UIImage? Image)> minimapMarks = new(), bigMapMarks = new();
        readonly List<(Vector3 Position, string Shape, Vector4 Color, bool Pinned, float Scale)> marks = new();
        readonly Dictionary<UIImage, string> shownShapes = new(); // each mark's image: the shape it shows
        float floorY;
        bool hasFloor, warned;

        protected override void OnCreate()
        {
            player = Player as Player;
            hud = Hud as Hud;
            if (player == null)
                Log.Warn($"{Name}: no Player, the map shows nothing");
            minimapCamera = MinimapCamera?.GetComponent<Morava.Camera>();
            bigMapCamera = BigMapCamera?.GetComponent<Morava.Camera>();
            minimapRect = Minimap?.GetComponent<UIRect>();
            bigMapRect = BigMap?.GetComponent<UIRect>();
            minimapViewRect = MinimapView?.GetComponent<UIRect>();
            bigMapViewRect = BigMapView?.GetComponent<UIRect>();
            northRect = MinimapNorth?.GetComponent<UIRect>();
            bigPlayerRect = BigMapPlayer?.GetComponent<UIRect>();
            bigTitle = BigMapTitle?.GetComponent<UIText>();
            bigHint = BigMapHint?.GetComponent<UIText>();
            goalLabel = GoalLabel?.GetComponent<UIText>();
            goalLabelRect = GoalLabel?.GetComponent<UIRect>();
            bigGoalLabel = BigGoalLabel?.GetComponent<UIText>();
            bigGoalLabelRect = BigGoalLabel?.GetComponent<UIRect>();
            for (int i = 1; Scene.FindEntityByName($"Minimap Mark {i}") is Entity mark; i++)
                minimapMarks.Add((mark.GetComponent<UIRect>(), mark.GetComponent<UIImage>()));
            for (int i = 1; Scene.FindEntityByName($"Big Map Mark {i}") is Entity mark; i++)
                bigMapMarks.Add((mark.GetComponent<UIRect>(), mark.GetComponent<UIImage>()));
            if (minimapCamera == null || bigMapCamera == null || minimapRect == null || bigMapRect == null || minimapMarks.Count == 0 || bigMapMarks.Count == 0)
                Log.Warn($"{Name}: parts missing (the cameras, the maps, {minimapMarks.Count} minimap marks, {bigMapMarks.Count} big map marks)");
            foreach (string shape in new[] { "Dot", "Objective", "Cross", "Shield", "Box" })
                Assets.PreloadTexture(string.Format(MarkTexture, shape), true); // (the first guard on the map doesn't hold up its frame)
            Setup(minimapCamera, MinimapRange);
            Setup(bigMapCamera, BigMapRange);
            Show(false, false);
        }

        // Down from CameraHeight over the cut: the near plane through the cut where the camera's middle line meets it, Range
        // meters across the picture (square) there
        void Setup(Morava.Camera? camera, float range)
        {
            if (camera == null)
                return;
            camera.FieldOfView = 2.0f * MathF.Atan(0.5f * range / AxisDistance) * 180.0f / MathF.PI;
            camera.NearClip = AxisDistance;
            camera.FarClip = AxisDistance + Depth;
        }

        static float PitchRadians => Pitch * MathF.PI / 180.0f;

        /// <summary>From a camera to the cut along its middle line.</summary>
        public float AxisDistance => CameraHeight / MathF.Sin(PitchRadians);

        /// <summary>Where a map's camera is for its picture's middle to be at (x, z) on the cut, facing the yaw up.</summary>
        public Vector3 CameraPosition(float x, float z, float yaw) => CameraPosition(x, z, yaw, CutHeight);

        /// <summary>As CameraPosition, the cut at a given height (Phase 7.2.1: the big map on the next goal's floor).</summary>
        public Vector3 CameraPosition(float x, float z, float yaw, float cut)
        {
            float back = Pitch >= 90.0f ? 0.0f : CameraHeight / MathF.Tan(PitchRadians); // (it looks this far ahead of under itself)
            return new Vector3(x, cut + CameraHeight, z) - LevelForward(yaw) * back;
        }

        static Vector3 LevelForward(float yaw)
        {
            float a = yaw * MathF.PI / 180.0f;
            return new Vector3(-MathF.Sin(a), 0.0f, -MathF.Cos(a));
        }

        protected override void OnUpdate(float dt)
        {
            if (player == null)
                return;
            // The floor: where the player last stood (not a jump's height), when that is a step of a floor away
            if (player.IsGrounded || !hasFloor)
            {
                float y = player.WorldPosition.Y;
                if (!hasFloor || MathF.Abs(y - floorY) > FloorStep)
                {
                    float story = StoryHeight * MathF.Round(y / StoryHeight);
                    floorY = MathF.Abs(y - story) <= FloorSnap ? story : y;
                }
                hasFloor = true;
            }
            if (!PauseMenu.BlocksGame && Input.WasPressed("Map"))
                ToggleBigMap();
            bool hudShown = !player.IsFlying && (!player.IsDead || player.DeathCamShowsKiller); // (the death cam: the killer's way)
            bool panel = hud?.ObjectivesPanel?.GetComponent<UIRect>()?.Visible == true;
            bool big = BigMapOpen && hudShown && !player.IsDead && !PauseMenu.IsPaused && !panel;
            Show(hudShown && !big, big);
            BigMapShown = big;

            Vector3 at = player.WorldPosition;
            float yaw = player.Yaw;
            goalPulse += dt;
            GatherMarks();
            Objective? goal = player.IsDead ? null : Objectives.Current; // (the death cam: no goal's label)
            Vector3 goalAt = goal != null ? Nearest(goal, at) : at;
            if (big)
            {
                // (Phase 7.2.1: the next goal's floor when it is inside on another floor: the way there, its stairs)
                float cut = CutHeight;
                bool goalFloor = goal != null && MathF.Abs(goalAt.Y - floorY) > OtherFloor && Indoors(goalAt);
                if (goalFloor)
                    cut = StoryHeight * MathF.Floor((goalAt.Y + 0.5f) / StoryHeight) + CutAbove;
                shownFloorY = cut - CutAbove;
                Vector3 camera = CameraPosition(BigMapCenter.X, BigMapCenter.Y, 0.0f, cut);
                Place(BigMapCamera, camera, 0.0f);
                BigMapMarks = DrawMarks(bigMapMarks, bigMapViewRect, camera, 0.0f, BigMapRange, BigMarkSize, false);
                PlaceGoalLabel(bigGoalLabel, bigGoalLabelRect, bigMapViewRect, goal, goalAt, at, camera, 0.0f, BigMapRange, BigMarkSize, false);
                if (bigPlayerRect != null)
                {
                    bigPlayerRect.Position = ToView(Project(at, camera, 0.0f, BigMapRange), bigMapViewRect);
                    bigPlayerRect.Rotation = -yaw; // (clockwise on the screen; the yaw is positive to the left)
                }
                if (bigTitle != null)
                {
                    // (short: the goal's short name, its whole title is in the objectives' list; the user, 2026-12-06)
                    string title = $"FLOOR {FloorName(shownFloorY)}" + (goalFloor ? "  (THE GOAL'S)" : "") +
                        (goal != null ? $"  ·  NEXT: {goal.ShortName}" : "");
                    if (bigTitle.Text != title)
                        bigTitle.Text = title;
                }
                if (bigHint != null)
                    bigHint.Text = $"{KeyHint("Map")}CLOSE";
            }
            else
            {
                Vector3 camera = CameraPosition(at.X, at.Z, yaw);
                Place(MinimapCamera, camera, yaw);
                MinimapMarks = DrawMarks(minimapMarks, minimapViewRect, camera, yaw, MinimapRange, MarkSize, true);
                PlaceGoalLabel(goalLabel, goalLabelRect, minimapViewRect, goal, goalAt, at, camera, yaw, MinimapRange, MarkSize, true);
                if (northRect != null)
                {
                    // North (-Z) in the turned picture: (sin yaw, cos yaw), on the square's rim
                    float a = yaw * MathF.PI / 180.0f;
                    Vector2 north = new Vector2(MathF.Sin(a), MathF.Cos(a));
                    north /= MathF.Max(MathF.Abs(north.X), MathF.Abs(north.Y));
                    northRect.Position = ToView(north * Edge(minimapViewRect, northRect.Size.Y), minimapViewRect);
                }
            }
        }

        /// <summary>The big map opened, or closed (Map does it; not while dead).</summary>
        public void ToggleBigMap()
        {
            if (player != null && !player.IsDead)
                BigMapOpen = !BigMapOpen;
        }

        /// <summary>1 on the ground floor, 2 a story up..</summary>
        public int FloorNumber => (int)MathF.Floor((floorY + 0.5f) / StoryHeight) + 1;

        /// <summary>A floor's name on the map's title: 1 on the ground, B under it.</summary>
        public string FloorName(float y)
        {
            int n = (int)MathF.Floor((y + 0.5f) / StoryHeight) + 1;
            return n >= 1 ? n.ToString() : n == 0 ? "B" : $"B{1 - n}";
        }

        /// <summary>The floor the big map shows (the player's, or the next goal's: Phase 7.2.1).</summary>
        public float ShownFloorHeight => shownFloorY;
        float shownFloorY;

        /// <summary>Of an objective's places, the nearest to a point.</summary>
        static Vector3 Nearest(Objective objective, Vector3 to)
        {
            Vector3 best = to;
            float bestD = float.MaxValue;
            foreach (Vector3 p in objective.Places)
            {
                float d = Vector3.DistanceSquared(p, to);
                if (d < bestD)
                {
                    bestD = d;
                    best = p;
                }
            }
            return best;
        }

        // Under a roof (a ray up from a little over it meets the level)
        static bool Indoors(Vector3 at) =>
            Physics.Raycast(at + new Vector3(0.0f, 1.0f, 0.0f), Vector3.UnitY, 30.0f, out _, PhysicsLayers.Static);

        /// <summary>The label of the next goal on a map: beside its mark (on the minimap's rim when off it).</summary>
        void PlaceGoalLabel(UIText? text, UIRect? rect, UIRect? view, Objective? goal, Vector3 goalAt, Vector3 at, Vector3 camera,
            float yaw, float range, float size, bool pin)
        {
            if (text == null || rect == null)
                return;
            bool shown = goal != null;
            if (shown)
            {
                float markSize = size * GoalScale, edge = Edge(view, markSize);
                Vector2 p = Project(goalAt, camera, yaw, range);
                float far = MathF.Max(MathF.Abs(p.X), MathF.Abs(p.Y));
                if (far > edge)
                {
                    if (pin)
                        p *= edge / far;
                    else
                        shown = false;
                }
                if (shown)
                {
                    // Under the mark, or over it in the picture's lower half (inside the picture)
                    Vector2 v = ToView(p, view);
                    float half = view != null ? 0.5f * view.Size.Y : 150.0f;
                    float below = 0.5f * markSize + 0.5f * rect.Size.Y + 2.0f;
                    v.Y += v.Y > half - 2.0f * below ? -below : below;
                    float halfWidth = view != null ? 0.5f * view.Size.X - 0.5f * rect.Size.X : 0.0f;
                    v.X = Math.Clamp(v.X, -MathF.Max(0.0f, halfWidth), MathF.Max(0.0f, halfWidth));
                    rect.Position = v;
                    int floors = (int)MathF.Round((goalAt.Y - at.Y) / StoryHeight);
                    float distance = Vector3.Distance(goalAt, at); // (as the waypoint's)
                    string t = $"{goal!.ShortName} {distance:0} m" + (floors > 0 ? $"  +{floors} FL" : floors < 0 ? $"  {floors} FL" : "");
                    if (text.Text != t)
                        text.Text = t;
                }
            }
            if (rect.Visible != shown)
                rect.Visible = shown;
        }

        void Show(bool minimap, bool big)
        {
            if (minimapRect != null) minimapRect.Visible = minimap;
            if (bigMapRect != null) bigMapRect.Visible = big;
            if (minimapCamera != null) minimapCamera.Enabled = minimap;
            if (bigMapCamera != null) bigMapCamera.Enabled = big;
        }

        static void Place(Entity? camera, Vector3 position, float yaw)
        {
            if (camera == null)
                return;
            camera.Translation = position; // (a root entity)
            camera.EulerAngles = new Vector3(Pitch, yaw, 0.0f); // down, the yaw's forward up in the picture
        }

        void GatherMarks()
        {
            marks.Clear();
            if (player != null && player.DeathCamShowsKiller && player.Killer is Guard killer)
            {
                // Only the guards, and the killer's way under them (the objectives and the pickups wait)
                IReadOnlyList<Vector3> way = GuardTrails.Way(killer, WaySpacing);
                for (int i = Math.Max(0, way.Count - 16); i < way.Count - 1; i++)
                    marks.Add((way[i], "Dot", WayColor, false, WayScale));
                foreach (Guard g in Guard.All)
                    if (g != killer)
                        marks.Add((g.WorldPosition, "Dot", g.IsDead ? DownColor : GuardColor, false, 1.0f));
                float beat = 1.0f + 0.15f * MathF.Sin(goalPulse * 6.0f);
                marks.Add((killer.WorldPosition, "Dot", killer.IsDead ? DownColor : GuardColor, true, KillerScale * beat));
                return;
            }
            // The objectives first (under the rest): one that is a pickup round the pickup's mark
            // (Phase 7.1: not a waiting one, the exit before the documents, nor one without a place, NoAlarm)
            // (Phase 7.2.1: the next goal's larger, pulsing, gold; the others smaller and dimmer, not kept on the rim)
            Objective? goal = Objectives.Current;
            float pulse = 1.0f + 0.12f * MathF.Sin(goalPulse * 4.0f);
            foreach (Objective objective in Objectives.All)
                if (!objective.IsComplete && !objective.IsWaiting && objective.HasPlace)
                    foreach (System.Numerics.Vector3 place in objective.Places) // (7.2: an exit's two ways)
                    {
                        float scale = objective.Target is Pickup ? 2.0f : 1.0f;
                        if (objective == goal)
                            marks.Add((place, "Objective", GoalColor, true, GoalScale * pulse * MathF.Max(1.0f, 0.8f * scale)));
                        else
                            marks.Add((place, "Objective", ObjectiveColor with { W = OtherObjectiveAlpha }, false, OtherObjectiveScale * scale));
                    }
            foreach (Entity entity in MapMarks.All)
            {
                if (entity is Pickup pickup && pickup.IsAvailable)
                    marks.Add((pickup.WorldPosition, pickup.Kind switch { PickupKind.Health => "Cross", PickupKind.Armor => "Shield", _ => "Box" },
                        pickup.Kind switch { PickupKind.Health => HealthColor, PickupKind.Armor => ArmorColor, PickupKind.Item => ObjectiveColor, _ => AmmoColor }, false, 1.0f));
                else if (entity is Dummy dummy)
                    marks.Add((dummy.WorldPosition, "Dot", dummy.IsDown ? DownColor : GuardColor, false, 1.0f));
                else if (entity is Guard guard)
                {
                    // (Phase 7.1.1: one about to raise the alarm larger, orange, kept on the minimap's rim: kill it now)
                    bool warning = !guard.IsDead && !Alarm.IsRaised && (guard.RadioCalling || guard.CallComing);
                    marks.Add((guard.WorldPosition, "Dot", guard.IsDead ? DownColor : warning ? CallingColor : GuardColor, warning, warning ? 1.8f : 1.0f));
                }
            }
        }

        // The marks on one map; pinned ones (objectives) stay on the rim when off it (pin: the minimap). Returns how many show
        int DrawMarks(List<(UIRect? Rect, UIImage? Image)> pool, UIRect? view, Vector3 camera, float yaw, float range, float size, bool pin)
        {
            int used = 0;
            foreach (var mark in marks)
            {
                float markSize = size * mark.Scale, edge = Edge(view, markSize);
                Vector2 p = Project(mark.Position, camera, yaw, range);
                float far = MathF.Max(MathF.Abs(p.X), MathF.Abs(p.Y));
                if (far > edge)
                {
                    if (!(pin && mark.Pinned))
                        continue;
                    p *= edge / far;
                }
                if (used >= pool.Count)
                {
                    if (!warned)
                        Log.Warn($"{Name}: more marks than the map's {pool.Count}");
                    warned = true;
                    break;
                }
                var (rect, image) = pool[used++];
                if (rect == null || image == null)
                    continue;
                rect.Visible = true;
                rect.Position = ToView(p, view);
                rect.Size = new Vector2(markSize, markSize);
                Vector4 color = mark.Color;
                if (MathF.Abs(mark.Position.Y - floorY) > OtherFloor)
                    color.W *= OtherFloorAlpha;
                image.Color = color;
                // (only when its shape changed: the engine looks the file up each time)
                if (!shownShapes.TryGetValue(image, out string? shape) || shape != mark.Shape)
                {
                    image.Texture = string.Format(MarkTexture, mark.Shape);
                    shownShapes[image] = mark.Shape;
                }
            }
            for (int i = used; i < pool.Count; i++)
                if (pool[i].Rect is UIRect rect)
                    rect.Visible = false;
            return used;
        }

        // Where a point is in the picture of a map's camera at Camera, tilted Pitch down toward the yaw: -1 to 1 across (x
        // right, y up), in perspective at the point's own depth
        Vector2 Project(Vector3 point, Vector3 camera, float yaw, float range)
        {
            float a = yaw * MathF.PI / 180.0f, s = MathF.Sin(PitchRadians), c = MathF.Cos(PitchRadians);
            Vector3 level = LevelForward(yaw), right = new Vector3(MathF.Cos(a), 0.0f, -MathF.Sin(a));
            Vector3 view = level * c - Vector3.UnitY * s, up = level * s + Vector3.UnitY * c;
            Vector3 d = point - camera;
            float half = 0.5f * range / AxisDistance * MathF.Max(1.0f, Vector3.Dot(d, view)); // the half width seen at its depth
            return new Vector2(Vector3.Dot(d, right), Vector3.Dot(d, up)) / half;
        }

        // The furthest a mark of this size goes from the picture's middle (-1 to 1) and stays whole in it
        static float Edge(UIRect? view, float size)
        {
            float half = view != null ? 0.5f * view.Size.X : 150.0f;
            return half > size ? 1.0f - 0.5f * size / half : 0.5f;
        }

        // -1 to 1 (y up) into the position of a child centered on the picture (the UI's y down)
        static Vector2 ToView(Vector2 p, UIRect? view)
        {
            float half = view != null ? 0.5f * view.Size.X : 150.0f;
            return new Vector2(p.X * half, -p.Y * half);
        }

        /// <summary>The key before what it does ("E  "); nothing on a phone, where the button for it is on the screen.</summary>
        internal static string KeyHint(string action) => Application.IsMobile ? "" : $"{Binding(action)}  ";

        /// <summary>An action's first binding as the HUD shows it (M, E); the action's name when it has none.</summary>
        internal static string Binding(string action)
        {
            try
            {
                return Input.GetBindingText(action, 0);
            }
            catch (ArgumentException)
            {
                return action;
            }
        }
    }

    /// <summary>
    /// What the HUD's map marks (Phase 3.4): the pickups and the training dummies add themselves when created. Read by
    /// polling, the last Play's dropped (as Objectives).
    /// </summary>
    public static class MapMarks
    {
        static readonly List<Entity> list = new();

        public static IReadOnlyList<Entity> All
        {
            get
            {
                list.RemoveAll(e => !e.IsAlive);
                return list;
            }
        }

        internal static void Add(Entity entity)
        {
            list.RemoveAll(e => !e.IsAlive);
            if (!list.Exists(e => ReferenceEquals(e, entity)))
                list.Add(entity);
        }
    }
}
