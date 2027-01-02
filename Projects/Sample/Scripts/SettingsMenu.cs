using System;
using System.Numerics;
using Morava;

namespace Sample
{
    /// <summary>
    /// The Settings screen (on its canvas; its Panel hidden until Open): sliders for the music's and the effects' volumes and
    /// the mouse's sensitivity, drop-down lists of the quality, the render scale, fullscreen or a window, fullscreen's resolution and VSync,
    /// and a Controls screen where the keys and the gamepad's buttons are bound anew. The sliders count at once; the lists'
    /// choices wait for Apply (Back without it gives them up). The engine keeps the player's choices of the window, the
    /// quality, the volumes and the bindings for the next runs (GameOptions keeps the mouse's sensitivity), and Back saves
    /// them. Opened by the main menu and the pause menu, which get
    /// the selection back when it closes; their Pause action (Escape, Start) is Back while it is open (an open list: closed
    /// first). On a phone (Application.IsMobile) only what a phone has: no mouse, window or keys, and larger rows for fingers.
    /// </summary>
    public class SettingsMenu : Entity
    {
        /// <summary>The screen (a UI Rect, hidden while closed).</summary>
        public Entity? Panel;

        public Entity? MusicSlider;
        public Entity? EffectsSlider;
        public Entity? MouseSlider;

        /// <summary>UI Texts showing the sliders' values.</summary>
        public Entity? MusicValue;
        public Entity? EffectsValue;
        public Entity? MouseValue;

        /// <summary>Drop-down lists of the settings (UIDropdown).</summary>
        public Entity? QualityDropdown;
        /// <summary>The render scale: Automatic (the quality level's), 100, 85, 75, 67, 50 % (RenderScaleOptions).</summary>
        public Entity? RenderScaleDropdown;
        public Entity? DisplayDropdown;
        public Entity? ResolutionDropdown;
        public Entity? VSyncDropdown;
        /// <summary>The statistics over the game: Off, FPS only, Full (DebugOverlayMode's order).</summary>
        public Entity? StatisticsDropdown;

        /// <summary>The button that puts the lists' choices in place (shown dimmed while there is nothing to apply).</summary>
        public Entity? ApplyButton;

        /// <summary>The Controls screen (a UI Rect, hidden until the Controls button opens it).</summary>
        public Entity? ControlsPanel;

        /// <summary>The Controls screen's buttons, each showing its binding with a UI Text of its own.</summary>
        public Entity? ForwardKey;
        public Entity? BackKey;
        public Entity? LeftKey;
        public Entity? RightKey;
        public Entity? JumpKey;
        public Entity? JumpPad;
        public Entity? CameraKey;
        public Entity? CameraPad;

        /// <summary>A UI Text that says what to do while a binding waits for a press.</summary>
        public Entity? ControlsHint;

        /// <summary>A UI Text that says how to use the screen (on a phone: in other words).</summary>
        public Entity? Hint;

        /// <summary>The screen's title (UI Text): lower on a phone.</summary>
        public Entity? Title;

        public bool IsOpen { get; private set; }
        bool controlsOpen;

        Action? closed;

        // A binding the Controls screen shows: the action, which column (the keyboard's takes the mouse's buttons too), and
        // for a composite (WASD) which of its keys
        readonly struct Binding
        {
            public Binding(Entity? button, string action, bool gamepad, BindingPart part = BindingPart.Whole)
            {
                Button = button;
                Action = action;
                Gamepad = gamepad;
                Part = part;
            }

            public Entity? Button { get; }
            public string Action { get; }
            public bool Gamepad { get; }
            public BindingPart Part { get; }
        }

        Binding[] bindings = Array.Empty<Binding>();
        int rebinding = -1; // the binding waiting for a press

        // The quality list's options in order: automatic (the GPU's), then the levels, on a phone from its own two on
        static readonly QualityLevel?[] ComputerQualities = { null, QualityLevel.Low, QualityLevel.Medium, QualityLevel.High, QualityLevel.Ultra };
        static readonly QualityLevel?[] PhoneQualities = { null, QualityLevel.MobileLow, QualityLevel.Mobile, QualityLevel.Low, QualityLevel.Medium, QualityLevel.High };
        static QualityLevel?[] QualityOptions => Application.IsMobile ? PhoneQualities : ComputerQualities;
        static string QualityName(QualityLevel? level) => level == QualityLevel.MobileLow ? "Mobile Low" : $"{level}";

        // The render scale's choices (0: automatic, the quality level's)
        static readonly float[] RenderScaleOptions = { 0.0f, 1.0f, 0.85f, 0.75f, 0.67f, 0.5f };

        Resolution[] resolutions = Array.Empty<Resolution>(); // the resolution list's options
        int settling; // frames until the lists show the engine's values again: an applied choice takes effect after its frame
        bool refill;  // the options again once settled (the automatic quality's level)
        bool pending; // a list has a choice not applied yet: the lists keep showing the choices
        UIDropdown? lastChosen; // where the selection goes after Apply (it dims, so it can't keep the selection)

        protected override void OnCreate()
        {
            if (Slider(MusicSlider) is UISlider music) music.ValueChanged += v => { Audio.SetBusVolume(AudioBus.Music, v); ShowValues(); };
            if (Slider(EffectsSlider) is UISlider effects) effects.ValueChanged += v => { Audio.SetBusVolume(AudioBus.Effects, v); ShowValues(); };
            if (Slider(MouseSlider) is UISlider mouse) mouse.ValueChanged += v => { GameOptions.SetMouseSensitivity(v); ShowValues(); };
            foreach (Entity? list in Lists)
            {
                if (Dropdown(list) is UIDropdown dropdown)
                    dropdown.ValueChanged += _ => { lastChosen = dropdown; pending = Differs(); }; // put in place by Apply
            }

            bindings = new[]
            {
                new Binding(ForwardKey, "Move", false, BindingPart.Up),
                new Binding(BackKey, "Move", false, BindingPart.Down),
                new Binding(LeftKey, "Move", false, BindingPart.Left),
                new Binding(RightKey, "Move", false, BindingPart.Right),
                new Binding(JumpKey, "Jump", false),
                new Binding(JumpPad, "Jump", true),
                new Binding(CameraKey, "SwitchCamera", false),
                new Binding(CameraPad, "SwitchCamera", true),
            };
            for (int i = 0; i < bindings.Length; i++)
            {
                int index = i;
                if (bindings[i].Button?.GetComponent<UIButton>() is UIButton button)
                    button.Clicked += () => Rebind(index);
            }
            if (Application.IsMobile)
                ArrangeForPhone();
            Show(Panel, false);
            Show(ControlsPanel, false);
        }

        // The labels have no fields here: they are found by their names
        void ArrangeForPhone()
        {
            foreach (string name in new[] { "Mouse sensitivity", "Display", "Resolution", "VSync" })
                Show(Scene.FindEntityByName($"{name} Label"), false);
            foreach (Entity? control in new[] { MouseSlider, MouseValue, DisplayDropdown, ResolutionDropdown, VSyncDropdown, Scene.FindEntityByName("Controls Button") })
                Show(control, false);

            // The rows that stay, farther apart
            (string Name, Entity? Control, Entity? Value)[] rows =
            {
                ("Music", MusicSlider, MusicValue), ("Effects", EffectsSlider, EffectsValue),
                ("Quality", QualityDropdown, null), ("Render scale", RenderScaleDropdown, null), ("Statistics", StatisticsDropdown, null),
            };
            for (int i = 0; i < rows.Length; i++)
            {
                foreach (Entity? entity in new[] { Scene.FindEntityByName($"{rows[i].Name} Label"), rows[i].Control, rows[i].Value })
                {
                    if (entity?.GetComponent<UIRect>() is not UIRect rect)
                        continue;
                    rect.Position = new Vector2(rect.Position.X, -275.0f + 118.0f * i);
                    if (Dropdown(entity) != null)
                        rect.Size = new Vector2(rect.Size.X, 100.0f);
                    else if (Slider(entity) != null)
                        rect.Size = new Vector2(rect.Size.X, 28.0f);
                }
            }
            // A phone's screen is wider than a monitor's, which leaves less room above and below
            if (Title?.GetComponent<UIRect>() is UIRect title)
                title.Position = new Vector2(0.0f, -395.0f);
            MoveTo(ApplyButton, -210.0f);
            MoveTo(Scene.FindEntityByName("Back Button"), 210.0f);
            SetText(Hint, "Tap a list to choose, then tap Apply");
        }

        static void MoveTo(Entity? entity, float x)
        {
            if (entity?.GetComponent<UIRect>() is UIRect rect)
                rect.Position = new Vector2(x, rect.Position.Y);
        }

        /// <summary>Shows the screen with the values as they are; onClosed when Back closes it.</summary>
        public void Open(Action? onClosed)
        {
            closed = onClosed;
            // Set from code: no ValueChanged (nothing saved just by opening)
            if (Slider(MusicSlider) is UISlider music) music.Value = Audio.GetBusVolume(AudioBus.Music);
            if (Slider(EffectsSlider) is UISlider effects) effects.Value = Audio.GetBusVolume(AudioBus.Effects);
            if (Slider(MouseSlider) is UISlider mouse) mouse.Value = GameOptions.MouseSensitivity;
            ShowValues();
            pending = false;
            FillLists();
            IsOpen = true;
            Show(Panel, true);
            Slider(MusicSlider)?.Select();
            Log.Info("Settings opened");
        }

        // The Back buttons' On Click, and Pause while open: the Controls screen back to Settings, Settings closed
        public void Back()
        {
            if (!IsOpen || rebinding >= 0)
                return; // a binding waiting for a press: Escape gives it up first
            foreach (Entity? list in Lists)
            {
                if (Dropdown(list) is UIDropdown open && open.IsOpen)
                {
                    open.Close(); // an open list: Escape closes it unchanged
                    return;
                }
            }
            if (controlsOpen)
            {
                controlsOpen = false;
                Show(ControlsPanel, false);
                Show(Panel, true);
                Dropdown(DisplayDropdown)?.Select();
                return;
            }
            if (pending)
            {
                pending = false; // not applied: given up, the lists show what is in place again
                ShowLists();
                Log.Info("Settings: the choices not applied were given up");
            }
            Settings.Save();
            IsOpen = false;
            Show(Panel, false);
            Log.Info($"Settings saved ({Settings.File})");
            Action? then = closed;
            closed = null;
            then?.Invoke();
        }

        Entity?[] Lists => new[] { QualityDropdown, RenderScaleDropdown, DisplayDropdown, ResolutionDropdown, VSyncDropdown, StatisticsDropdown };

        // The render scale in force as the list's entry (one the list doesn't have: the nearest)
        static int RenderScaleIndex()
        {
            if (Quality.IsRenderScaleAutomatic)
                return 0;
            int nearest = 1;
            for (int i = 2; i < RenderScaleOptions.Length; i++)
                if (Math.Abs(RenderScaleOptions[i] - Quality.RenderScale) < Math.Abs(RenderScaleOptions[nearest] - Quality.RenderScale))
                    nearest = i;
            return nearest;
        }

        // A list's choice differs from what is in place (a list set back to it: nothing to apply)
        bool Differs()
        {
            if (Dropdown(QualityDropdown) is UIDropdown quality &&
                quality.Value != (Quality.IsAutomatic ? 0 : Math.Max(0, Array.IndexOf(QualityOptions, Quality.Level))))
                return true;
            if (Dropdown(RenderScaleDropdown) is UIDropdown renderScale && renderScale.Value != RenderScaleIndex())
                return true;
            if (Dropdown(DisplayDropdown) is UIDropdown display && (display.Value == 0) != Application.Fullscreen)
                return true;
            if (Dropdown(ResolutionDropdown) is UIDropdown resolution && resolution.Value >= 0 && resolution.Value < resolutions.Length &&
                !resolutions[resolution.Value].Equals(Application.Resolution))
                return true;
            if (Dropdown(StatisticsDropdown) is UIDropdown statistics && statistics.Value != (int)Screen.DebugOverlay)
                return true;
            return Dropdown(VSyncDropdown) is UIDropdown vsync && (vsync.Value == 1) != Application.VSync;
        }

        // The Apply button's On Click: the lists' choices in place, those that differ from what is (the window changes after
        // this frame, so the lists show the engine's values again a few frames later)
        void Apply()
        {
            if (!pending)
                return;
            if (Dropdown(QualityDropdown) is UIDropdown quality)
            {
                QualityLevel? chosen = QualityOptions[Math.Clamp(quality.Value, 0, QualityOptions.Length - 1)];
                if (chosen is QualityLevel level && (Quality.IsAutomatic || Quality.Level != level)) Quality.Level = level;
                else if (chosen == null && !Quality.IsAutomatic) Quality.SetAutomatic();
            }
            if (Dropdown(RenderScaleDropdown) is UIDropdown renderScale && renderScale.Value != RenderScaleIndex())
            {
                float chosen = RenderScaleOptions[Math.Clamp(renderScale.Value, 0, RenderScaleOptions.Length - 1)];
                if (chosen > 0.0f) Quality.RenderScale = chosen;
                else Quality.SetRenderScaleAutomatic();
            }
            if (Dropdown(ResolutionDropdown) is UIDropdown resolution && resolution.Value >= 0 && resolution.Value < resolutions.Length &&
                !resolutions[resolution.Value].Equals(Application.Resolution))
                Application.Resolution = resolutions[resolution.Value];
            if (Dropdown(DisplayDropdown) is UIDropdown display && (display.Value == 0) != Application.Fullscreen)
                Application.Fullscreen = display.Value == 0;
            if (Dropdown(VSyncDropdown) is UIDropdown vsync && (vsync.Value == 1) != Application.VSync)
                Application.VSync = vsync.Value == 1;
            if (Dropdown(StatisticsDropdown) is UIDropdown statistics && statistics.Value != (int)Screen.DebugOverlay)
                GameOptions.SetStatistics((DebugOverlayMode)statistics.Value);
            pending = false;
            settling = 3;
            refill = true; // "Automatic" names the level it chose
            if (Button(ApplyButton) is UIButton button)
                button.Interactable = false;
            lastChosen?.Select();
            Log.Info("Settings: applied");
        }

        // The options that depend on the machine: the automatic quality's level, the monitor's resolutions (largest first)
        void FillLists()
        {
            if (Dropdown(QualityDropdown) is UIDropdown quality)
            {
                string automatic = Quality.IsAutomatic ? $"Automatic ({QualityName(Quality.Level)})" : "Automatic";
                quality.Options = Array.ConvertAll(QualityOptions, level => level == null ? automatic : QualityName(level));
            }
            if (Dropdown(RenderScaleDropdown) is UIDropdown renderScale)
            {
                string[] options = new string[RenderScaleOptions.Length];
                options[0] = Quality.IsRenderScaleAutomatic ? $"Automatic ({MathF.Round(Quality.RenderScale * 100.0f)} %)" : "Automatic";
                for (int i = 1; i < options.Length; i++)
                    options[i] = $"{MathF.Round(RenderScaleOptions[i] * 100.0f)} %";
                renderScale.Options = options;
            }
            if (Dropdown(ResolutionDropdown) is UIDropdown resolution)
            {
                resolutions = Application.Resolutions;
                string[] options = new string[resolutions.Length];
                for (int i = 0; i < resolutions.Length; i++)
                    options[i] = resolutions[i].ToString();
                // The editor's Play: the game draws into the Viewport, no resolution to choose
                resolution.Options = options.Length > 0 ? options : new[] { "The editor's Viewport" };
                resolution.Interactable = options.Length > 0;
            }
            ShowLists();
        }

        // The lists show what the engine has now (also after F11, or a choice that didn't take)
        void ShowLists()
        {
            if (Dropdown(QualityDropdown) is UIDropdown quality && !quality.IsOpen)
                quality.Value = Quality.IsAutomatic ? 0 : Math.Max(0, Array.IndexOf(QualityOptions, Quality.Level));
            if (Dropdown(RenderScaleDropdown) is UIDropdown renderScale && !renderScale.IsOpen)
                renderScale.Value = RenderScaleIndex();
            if (Dropdown(DisplayDropdown) is UIDropdown display && !display.IsOpen)
                display.Value = Application.Fullscreen ? 0 : 1;
            if (Dropdown(ResolutionDropdown) is UIDropdown resolution && !resolution.IsOpen && resolutions.Length > 0)
                resolution.Value = Math.Max(0, Array.IndexOf(resolutions, Application.Resolution));
            if (Dropdown(VSyncDropdown) is UIDropdown vsync && !vsync.IsOpen)
                vsync.Value = Application.VSync ? 1 : 0;
            if (Dropdown(StatisticsDropdown) is UIDropdown statistics && !statistics.IsOpen)
                statistics.Value = (int)Screen.DebugOverlay;
        }

        void OpenControls()
        {
            controlsOpen = true;
            Show(Panel, false);
            Show(ControlsPanel, true);
            ShowBindings();
            Button(ForwardKey)?.Select();
        }

        void ResetControls()
        {
            Input.ResetBindings();
            ShowBindings();
            Log.Info("Controls: the game's keys again");
        }

        void Rebind(int index)
        {
            Binding binding = bindings[index];
            int found = FindBinding(binding);
            if (found < 0 || !Input.Rebind(binding.Action, found, binding.Part))
                return;
            rebinding = index;
            SetText(binding.Button, binding.Gamepad ? "Press a button..." : "Press a key...");
            SetText(ControlsHint, binding.Gamepad ? "Back on the gamepad, or Escape: keep the old one" : "Escape: keep the old one");
        }

        protected override void OnUpdate(float dt)
        {
            if (!IsOpen)
                return;
            if (rebinding >= 0 && Input.RebindState != RebindState.Listening)
            {
                Log.Info($"Controls: {bindings[rebinding].Action} {(Input.RebindState == RebindState.Done ? "bound anew" : "kept")}");
                Button(bindings[rebinding].Button)?.Select();
                rebinding = -1;
                ShowBindings();
            }

            if (Button(ApplyButton) is UIButton apply && apply.Interactable != pending)
                apply.Interactable = pending;

            // What the engine has now (an applied change shows a few frames later: the window changes after the frame); the
            // monitor's resolutions again when the window moved to another one. Not while there are choices to apply
            if (!controlsOpen && !pending && --settling < 0)
            {
                settling = 0;
                if (refill || Application.Resolutions.Length != resolutions.Length)
                    FillLists();
                refill = false;
                ShowLists();
            }
        }

        // The binding of the row's column: the keyboard's first key (a composite's, for a part) or mouse button, the
        // gamepad's first button. -1: none
        static int FindBinding(Binding row)
        {
            int count = Input.GetBindingCount(row.Action);
            for (int i = 0; i < count; i++)
            {
                InputDevice device = Input.GetBindingDevice(row.Action, i);
                bool column = row.Gamepad ? device == InputDevice.Gamepad : device != InputDevice.Gamepad;
                if (column && (row.Part == BindingPart.Whole || Input.GetBindingText(row.Action, i, row.Part).Length > 0))
                    return i;
            }
            return -1;
        }

        void ShowBindings()
        {
            foreach (Binding row in bindings)
            {
                int found = FindBinding(row);
                SetText(row.Button, found >= 0 ? Input.GetBindingText(row.Action, found, row.Part) : "(none)");
            }
            SetText(ControlsHint, "Click a binding, then press the key or button for it");
        }

        void ShowValues()
        {
            SetText(MusicValue, $"{Audio.GetBusVolume(AudioBus.Music) * 100:0} %");
            SetText(EffectsValue, $"{Audio.GetBusVolume(AudioBus.Effects) * 100:0} %");
            SetText(MouseValue, $"x {GameOptions.MouseSensitivity:0.00}");
        }

        static void Show(Entity? panel, bool shown)
        {
            if (panel?.GetComponent<UIRect>() is UIRect rect)
                rect.Visible = shown;
        }

        static UISlider? Slider(Entity? entity) => entity?.GetComponent<UISlider>();

        static UIButton? Button(Entity? entity) => entity?.GetComponent<UIButton>();

        static UIDropdown? Dropdown(Entity? entity) => entity?.GetComponent<UIDropdown>();

        static void SetText(Entity? entity, string text)
        {
            if (entity?.GetComponent<UIText>() is UIText ui && ui.Text != text)
                ui.Text = text;
        }
    }
}
