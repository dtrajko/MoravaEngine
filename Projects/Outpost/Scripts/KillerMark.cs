using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The death cam's name over the killer (Player.DeathCamShowsKiller): a red mark over his head, seen through walls, and
    /// over it who he was, his weapon and how far he is from the body ("KILLED BY A GUARD  ·  RIFLE  ·  38 m"). Off the
    /// screen it waits at its edge on the way to him. On a UI image under the HUD's canvas, as the Waypoint's.
    /// </summary>
    public class KillerMark : Entity
    {
        public Entity? Player;
        /// <summary>The game's camera (its place and turn as the Player sets them each frame, its field of view).</summary>
        public Entity? Camera;
        /// <summary>The text over the mark (a child: not over him).</summary>
        public Entity? Label;
        /// <summary>Meters over the killer's feet the mark is at.</summary>
        public float Height = 2.25f;
        /// <summary>Of the screen's half (0 to 1): how far in from the edge it waits when he is off the screen.</summary>
        public float EdgeMargin = 0.1f;
        public Vector4 Color = new Vector4(1.0f, 0.2f, 0.12f, 1.0f);

        /// <summary>Shown this frame, where (0 to 1 across, from the top) and its text (a test reads them).</summary>
        public bool Shown { get; private set; }
        public Vector2 ScreenPoint { get; private set; }
        public string Text => label?.Text ?? "";

        Player? player;
        Morava.Camera? camera;
        UIRect? rect;
        UIImage? image;
        UIText? label;
        float shownFor;

        protected override void OnCreate()
        {
            player = Player as Player;
            camera = Camera?.GetComponent<Morava.Camera>();
            rect = GetComponent<UIRect>();
            image = GetComponent<UIImage>();
            label = Label?.GetComponent<UIText>();
            if (player == null || camera == null || rect == null)
                Log.Warn($"{Name}: parts missing (the Player, the Camera, its UI Rect): no killer's mark");
            Show(false);
        }

        protected override void OnUpdate(float dt)
        {
            Guard? killer = player?.Killer;
            if (player == null || camera == null || rect == null || killer == null || !player.DeathCamShowsKiller ||
                Mission.ScreenShown || PauseMenu.IsPaused)
            {
                shownFor = 0.0f;
                Show(false);
                return;
            }
            shownFor += Time.UnscaledDeltaTime;

            // Into the camera's view (as the Waypoint: yaw 0 looks along -z, pitch positive looks down)
            Vector3 angles = Camera!.EulerAngles;
            float yaw = angles.Y * MathF.PI / 180.0f, pitch = angles.X * MathF.PI / 180.0f;
            Vector3 forward = new Vector3(-MathF.Sin(yaw) * MathF.Cos(pitch), -MathF.Sin(pitch), -MathF.Cos(yaw) * MathF.Cos(pitch));
            Vector3 right = new Vector3(MathF.Cos(yaw), 0.0f, -MathF.Sin(yaw));
            Vector3 up = Vector3.Cross(right, forward);
            Vector3 place = killer.WorldPosition + new Vector3(0.0f, killer.IsDead ? 0.8f : Height, 0.0f);
            Vector3 to = place - Camera.Translation;
            float z = Vector3.Dot(to, forward);
            float tanV = MathF.Tan(camera.FieldOfView * 0.5f * MathF.PI / 180.0f), tanH = tanV * Screen.Aspect;
            Vector2 ndc;
            if (z > 0.05f)
                ndc = new Vector2(Vector3.Dot(to, right) / (z * tanH), Vector3.Dot(to, up) / (z * tanV));
            else
            {
                ndc = new Vector2(Vector3.Dot(to, right), Vector3.Dot(to, up));
                if (ndc.LengthSquared() < 1e-6f)
                    ndc = new Vector2(0.0f, -1.0f);
                ndc *= 1000.0f;
            }
            float limit = 1.0f - EdgeMargin;
            float far = MathF.Max(MathF.Abs(ndc.X), MathF.Abs(ndc.Y));
            if (far > limit)
                ndc *= limit / far;
            Vector2 at = new Vector2(0.5f + 0.5f * ndc.X, 0.5f - 0.5f * ndc.Y); // (the UI's y down from the top)
            if (rect.AnchorMin != at)
            {
                rect.AnchorMin = at;
                rect.AnchorMax = at;
            }
            ScreenPoint = at;

            float meters = Vector3.Distance(killer.WorldPosition, player.WorldPosition);
            string weapon = killer.Weapon.ToString().ToUpperInvariant();
            string text = killer.IsDead ? $"KILLED BY A GUARD  ·  {weapon}  ·  DOWN" : $"KILLED BY A GUARD  ·  {weapon}  ·  {meters:0} m";
            if (label != null && label.Text != text)
                label.Text = text;
            float fade = Math.Clamp(shownFor / 0.3f, 0.0f, 1.0f);
            float beat = 0.8f + 0.2f * MathF.Sin(shownFor * 6.0f);
            if (image != null)
                image.Color = Color with { W = Color.W * fade * beat };
            if (label != null)
                label.Color = new Vector4(1.0f, 0.92f, 0.9f, 0.95f * fade);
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
