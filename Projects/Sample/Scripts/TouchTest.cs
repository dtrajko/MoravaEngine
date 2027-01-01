using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Sample
{
    /// <summary>
    /// The Touch scene's script (on its canvas): what Input.GetTouch says of each finger, shown around it and written to the log
    /// when it comes and goes. A button and a slider show which fingers are the UI's (Touch.IsOnUI). On a computer the mouse is
    /// a finger with the editor's View > Play as on a Phone, or the player's --as-phone.
    /// </summary>
    public class TouchTest : Entity
    {
        /// <summary>A UI Text: how many fingers there are.</summary>
        public Entity? CountText;

        /// <summary>The button's UI Text: how often it was tapped.</summary>
        public Entity? TapText;

        /// <summary>UI Texts from the canvas' top-left corner, hidden until a finger comes: no images, which would catch it.</summary>
        public Entity? Finger1, Finger2, Finger3, Finger4, Finger5;

        // A finger from Began to Ended
        class Track
        {
            public Vector2 Start;
            public double Since;
            public int Frames;
            public float Way; // pixels
        }

        readonly Dictionary<int, Track> tracks = new();
        Entity?[] marks = System.Array.Empty<Entity?>();
        int taps;

        protected override void OnCreate()
        {
            Input.CursorLocked = false;
            marks = new[] { Finger1, Finger2, Finger3, Finger4, Finger5 };
        }

        protected override void OnUpdate(float dt)
        {
            // Pixels per reference pixel, as the canvas has it (1920 x 1080, halfway between its width's and its height's)
            Vector2 view = Screen.Size;
            float scale = System.MathF.Sqrt(view.X / 1920.0f * (view.Y / 1080.0f));
            for (int i = 0; i < Input.TouchCount; i++)
            {
                Touch touch = Input.GetTouch(i);
                Follow(touch);
                if (i < marks.Length && marks[i] is Entity mark)
                {
                    mark.GetComponent<UIRect>()!.Position = touch.Position / scale;
                    // (the circle stays under the finger, the words are above it)
                    mark.GetComponent<UIText>()!.Text = $"{touch.Id}: {touch.Phase}{(touch.IsOnUI ? ", on the UI" : "")}\n" +
                        $"{touch.Position.X:0}, {touch.Position.Y:0}\n\n\nO\n\n\n\n\n";
                }
            }
            for (int i = 0; i < marks.Length; i++)
            {
                if (marks[i]?.GetComponent<UIRect>() is UIRect rect && rect.Visible != i < Input.TouchCount)
                    rect.Visible = i < Input.TouchCount;
            }
            string count = Input.TouchCount > 0 ? $"{Input.TouchCount} on the screen" : Application.IsMobile ? "None on the screen" :
                "No touch screen here. Try View > Play as on a Phone: the mouse is the finger";
            if (CountText?.GetComponent<UIText>() is UIText text && text.Text != count)
                text.Text = count;
            if (Input.WasPressed("Pause"))
                MainMenu();
        }

        void Follow(Touch touch)
        {
            if (touch.Phase == TouchPhase.Began)
            {
                tracks[touch.Id] = new Track { Start = touch.Position, Since = Time.UnscaledTime };
                Log.Info($"Touch {touch.Id}: began at {touch.Position.X:0}, {touch.Position.Y:0}{(touch.IsOnUI ? " on the UI" : "")}");
            }
            if (!tracks.TryGetValue(touch.Id, out Track? track))
                return; // (it came down before the scene began)
            track.Frames++;
            track.Way += touch.Delta.Length();
            if (touch.IsOver)
            {
                tracks.Remove(touch.Id);
                Log.Info($"Touch {touch.Id}: {(touch.Phase == TouchPhase.Ended ? "ended" : "canceled")} at {touch.Position.X:0}, {touch.Position.Y:0} after " +
                    $"{track.Frames} frames and {Time.UnscaledTime - track.Since:0.00} s, {track.Way:0} pixels");
            }
        }

        // The buttons' On Click
        void Tap()
        {
            taps++;
            Log.Info($"Touch test: the button was tapped ({taps})");
            if (TapText?.GetComponent<UIText>() is UIText text)
                text.Text = $"Tapped {taps}";
        }

        void MainMenu()
        {
            Scene.Load(CollectorGame.MainMenuScene);
        }
    }
}
