using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The current objective's mark on the screen (docs/games/Shooter_Plan.html, Phase 7.2.1; the user: "I need next goal very
    /// clearly displayed"): a diamond over where the objective is (Objectives.Current; of its places the nearest), seen
    /// through walls, its distance under it and the floors up or down when it is on another ("40 m   1 FLOOR DOWN"). Behind
    /// the player or off the screen it waits at the screen's edge on the way to it; close to it the diamond dims, the text
    /// stays light and clear (HideWithin, at the item: gone). Not on Hard (the map, the signs and the room names are left), nor while dead, scoped, paused or on the
    /// mission's screen. On a UI image under the HUD's canvas: its rect's anchors are moved over the place.
    /// </summary>
    public class Waypoint : Entity
    {
        public Entity? Player;
        /// <summary>The game's camera (its place and turn as the Player sets them each frame, its field of view).</summary>
        public Entity? Camera;
        /// <summary>The text under the diamond (a child: its distance, its floors).</summary>
        public Entity? Label;

        /// <summary>Meters over the objective's place the mark points at (an item on a desk, a terminal, a trigger's floor).</summary>
        public float Height = 0.6f;
        /// <summary>Meters: nearer than FadeFrom the diamond dims (to Dimmed at HideWithin), nearer than HideWithin all is
        /// gone. The text does not fade: light and clear until then (the user: "it should always be clearly visible").</summary>
        public float FadeFrom = 8.0f, HideWithin = 1.5f;
        /// <summary>The diamond's alpha at HideWithin (it stays seen, but over the item it points at less).</summary>
        public float Dimmed = 0.75f;
        public Vector4 TextColor = new Vector4(1.0f, 1.0f, 1.0f, 1.0f);
        /// <summary>Of the screen's half (0 to 1): how far in from the edge it waits when the place is off the screen.</summary>
        public float EdgeMargin = 0.08f;
        /// <summary>Of the screen's half: kept this far down from the top (the objectives' list, the notices, the banner there).</summary>
        public float TopMargin = 0.42f;
        /// <summary>A floor's height (the floors' count up or down).</summary>
        public float StoryHeight = 3.5f;
        public Vector4 Color = new Vector4(1.0f, 0.82f, 0.3f, 1.0f);

        /// <summary>Shown this frame, and where (0 to 1 across, from the top), and its text (a test reads them).</summary>
        public bool Shown { get; private set; }
        public Vector2 ScreenPoint { get; private set; }
        public string Text => label?.Text ?? "";

        Player? player;
        Morava.Camera? camera;
        UIRect? rect;
        UIImage? image;
        UIText? label;
        UIRect? labelRect;
        const float LabelMargin = 12.0f; // between the text and the screen's edge, in the canvas's units
        float pulse;

        protected override void OnCreate()
        {
            player = Player as Player;
            camera = Camera?.GetComponent<Morava.Camera>();
            rect = GetComponent<UIRect>();
            image = GetComponent<UIImage>();
            label = Label?.GetComponent<UIText>();
            labelRect = Label?.GetComponent<UIRect>();
            if (player == null || camera == null || rect == null)
                Log.Warn($"{Name}: parts missing (the Player, the Camera, its UI Rect): no waypoint");
            Show(false);
        }

        protected override void OnUpdate(float dt)
        {
            Objective? goal = Objectives.Current;
            if (player == null || camera == null || rect == null || goal == null || Difficulty.Current == GameDifficulty.Hard ||
                player.IsDead || player.IsFlying || player.ScopeShown || Mission.ScreenShown || PauseMenu.IsPaused)
            {
                Show(false);
                return;
            }
            // Its nearest place
            Vector3 feet = player.WorldPosition;
            Vector3 place = feet;
            float best = float.MaxValue;
            foreach (Vector3 p in goal.Places)
            {
                float d = Vector3.DistanceSquared(p, feet);
                if (d < best)
                {
                    best = d;
                    place = p;
                }
            }
            float distance = MathF.Sqrt(best);
            if (distance <= HideWithin)
            {
                Show(false);
                return;
            }

            // Into the camera's view: yaw 0 looks along -z, pitch positive looks down
            Vector3 angles = Camera!.EulerAngles;
            float yaw = angles.Y * MathF.PI / 180.0f, pitch = angles.X * MathF.PI / 180.0f;
            Vector3 forward = new Vector3(-MathF.Sin(yaw) * MathF.Cos(pitch), -MathF.Sin(pitch), -MathF.Cos(yaw) * MathF.Cos(pitch));
            Vector3 right = new Vector3(MathF.Cos(yaw), 0.0f, -MathF.Sin(yaw));
            Vector3 up = Vector3.Cross(right, forward);
            Vector3 to = place + new Vector3(0.0f, Height, 0.0f) - Camera.Translation;
            float z = Vector3.Dot(to, forward);
            float tanV = MathF.Tan(camera.FieldOfView * 0.5f * MathF.PI / 180.0f), tanH = tanV * Screen.Aspect;
            Vector2 ndc;
            float limit = 1.0f - EdgeMargin;
            if (z > 0.05f)
                ndc = new Vector2(Vector3.Dot(to, right) / (z * tanH), Vector3.Dot(to, up) / (z * tanV));
            else
            {
                // Behind: at the edge on its side (straight behind: at the bottom)
                ndc = new Vector2(Vector3.Dot(to, right), Vector3.Dot(to, up));
                if (ndc.LengthSquared() < 1e-6f)
                    ndc = new Vector2(0.0f, -1.0f);
                ndc *= 1000.0f;
            }
            float far = MathF.Max(MathF.Abs(ndc.X), MathF.Abs(ndc.Y));
            if (far > limit)
                ndc *= limit / far;
            ndc.Y = MathF.Min(ndc.Y, 1.0f - TopMargin); // (over the top band: just under it)
            // The canvas's size in its own units (1920 x 1080, its scale halfway between the width's and the height's)
            float canvasWidth = MathF.Sqrt(1920.0f * 1080.0f * Screen.Aspect), canvasHeight = canvasWidth / Screen.Aspect;
            if (labelRect != null)
            {
                // The text is under the mark: room for both at the bottom
                float below = rect.Size.Y * 0.5f + labelRect.Position.Y + labelRect.Size.Y + LabelMargin;
                ndc.Y = MathF.Max(ndc.Y, 2.0f * below / canvasHeight - 1.0f);
            }
            Vector2 at = new Vector2(0.5f + 0.5f * ndc.X, 0.5f - 0.5f * ndc.Y); // (the UI's y down from the top)
            if (rect.AnchorMin != at)
            {
                rect.AnchorMin = at;
                rect.AnchorMax = at;
            }
            ScreenPoint = at;

            // Its text: the distance, the floors
            int floors = (int)MathF.Round((place.Y - feet.Y) / StoryHeight);
            string text = $"{distance:0} m" + (floors > 0 ? $"   {floors} FLOOR{(floors > 1 ? "S" : "")} UP" :
                floors < 0 ? $"   {-floors} FLOOR{(floors < -1 ? "S" : "")} DOWN" : "");
            if (label != null && label.Text != text)
                label.Text = text;
            if (label != null && labelRect != null)
            {
                // At a side of the screen the text moves in, so that it is never cut off (its width: about 0.6 of its size a letter)
                float half = text.Length * label.Size * 0.3f + LabelMargin, center = at.X * canvasWidth;
                float moved = half * 2.0f < canvasWidth ? MathF.Round(Math.Clamp(center, half, canvasWidth - half) - center) : 0.0f;
                if (labelRect.Position.X != moved)
                    labelRect.Position = labelRect.Position with { X = moved };
            }
            pulse += dt;
            float near = Math.Clamp((distance - HideWithin) / MathF.Max(0.01f, FadeFrom - HideWithin), 0.0f, 1.0f);
            float alpha = (Dimmed + (1.0f - Dimmed) * near) * (0.8f + 0.2f * MathF.Sin(pulse * 4.0f));
            if (image != null)
                image.Color = Color with { W = Color.W * alpha };
            if (label != null && label.Color != TextColor)
                label.Color = TextColor;
            Show(true);
        }

        void Show(bool shown)
        {
            Shown = shown;
            if (rect != null && rect.Visible != shown)
                rect.Visible = shown;
        }
    }
}
