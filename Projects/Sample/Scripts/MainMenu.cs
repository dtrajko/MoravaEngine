using System;
using Morava;

namespace Sample
{
    /// <summary>
    /// The coin collector's main menu (on its canvas): Play (a new run from the first level), Settings (the Settings
    /// screen, SettingsMenu) and Quit, wired in the Inspector (On Click: Play, OpenSettings, Quit). The saved settings are
    /// put in place here (GameOptions); the mouse is free and Play is selected, so the gamepad works at once. On a phone
    /// (Application.IsMobile) Back pressed twice quits.
    /// </summary>
    public class MainMenu : Entity
    {
        /// <summary>The menu's buttons (a UI Rect: hidden while the Settings screen is open).</summary>
        public Entity? Menu;

        /// <summary>Selected when the menu shows.</summary>
        public Entity? FirstButton;

        /// <summary>The Settings screen.</summary>
        public Entity? SettingsScreen;

        /// <summary>A text that pulses (none: nothing pulses).</summary>
        public Entity? Title;

        /// <summary>A UI Text for the best finished run (kept in SaveData; none: not shown).</summary>
        public Entity? BestText;

        /// <summary>A UI Text that says how to use the menu (on a phone: in other words).</summary>
        public Entity? Hint;

        const string PhoneHint = "Tap a button, or use a gamepad";
        const double QuitTime = 2.5;            // seconds in which the second Back quits
        double backPressed = double.NegativeInfinity;

        protected override void OnCreate()
        {
            GameOptions.ApplyAtStart();
            Input.CursorLocked = false;
            if (BestText?.GetComponent<UIText>() is UIText best)
                best.Text = CollectorGame.BestText();
            if (Application.IsMobile)
                SetHint(PhoneHint);
            Show(true);
        }

        protected override void OnUpdate(float dt)
        {
            InputAction pause = Input.GetAction("Pause");
            if (SettingsScreen is SettingsMenu settings && settings.IsOpen)
            {
                if (pause.WasPressed)
                    settings.Back();
            }
            else if (Application.IsMobile)
            {
                // The phone's Back button, which the game knows as Escape: twice, as one press happens by accident
                bool waiting = Time.UnscaledTime - backPressed < QuitTime;
                if (pause.WasPressed && !pause.FromGamepad)
                {
                    if (waiting)
                        Quit();
                    backPressed = Time.UnscaledTime;
                    waiting = true;
                }
                SetHint(waiting ? "Press Back again to quit" : PhoneHint);
            }
            if (Title?.GetComponent<UIText>() is UIText title)
            {
                float pulse = 0.85f + 0.15f * MathF.Sin((float)Time.UnscaledTime * 2.0f);
                title.Color = new System.Numerics.Vector4(1.0f, 0.82f, 0.3f, pulse);
            }
        }

        // The buttons' On Click
        void Play()
        {
            Log.Info("Main menu: play");
            CollectorGame.Reset();
            Scene.Load(CollectorGame.FirstLevel);
        }

        void OpenSettings()
        {
            if (SettingsScreen is not SettingsMenu settings)
                return;
            Show(false);
            settings.Open(() => Show(true));
        }

        void Quit()
        {
            Log.Info("Main menu: quit");
            Application.Quit();
        }

        void SetHint(string text)
        {
            if (Hint?.GetComponent<UIText>() is UIText hint && hint.Text != text)
                hint.Text = text;
        }

        void Show(bool shown)
        {
            if (Menu?.GetComponent<UIRect>() is UIRect rect)
                rect.Visible = shown;
            if (shown)
                FirstButton?.GetComponent<UIButton>()?.Select();
        }
    }
}
