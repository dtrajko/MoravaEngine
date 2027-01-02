using System;
using System.Numerics;
using Morava;

namespace Racing
{
    /// <summary>
    /// The racing game's Settings screen (Sample's, with the car's actions on its Controls screen), on its canvas, its Panel
    /// hidden until Open: sliders for the music's and the effects' volumes and the mouse's sensitivity, the gearbox
    /// (automatic or manual), the engine's power (Buffed or Realistic), the ghost car (off or on), drop-down lists of the quality, the render scale, fullscreen or a window, fullscreen's resolution, VSync, the frame rate limit and the limit on a laptop's battery, and
    /// a Controls screen where the keys and the gamepad's buttons are bound anew. The sliders count at once; the lists'
    /// choices (the gearbox's, the power's and the ghost's too) wait for Apply (Back without it gives them up). The engine keeps the player's choices of the
    /// window, the quality, the volumes and the bindings for the next runs (GameOptions keeps the mouse's sensitivity,
    /// the gearbox, the power and the ghost), and Back saves them. Opened by the main menu and the pause menu,
    /// which get the selection back when it closes; their Pause action (Escape, Start) is Back while it is open (an open
    /// list: closed first).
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

        /// <summary>The gearbox: Automatic (0), Manual (1) (UIDropdown; waits for Apply like the other lists).</summary>
        public Entity? GearboxDropdown;
        /// <summary>The engine's power: Buffed (0), Realistic (1), a GT40 Mk II's (UIDropdown; waits for Apply).</summary>
        public Entity? PowerDropdown;
        /// <summary>The ghost car: Off (0), On (1) (UIDropdown; waits for Apply).</summary>
        public Entity? GhostDropdown;

        /// <summary>Drop-down lists of the settings (UIDropdown).</summary>
        public Entity? QualityDropdown;
        /// <summary>The render scale: Automatic (the quality level's), 100, 85, 75, 67, 50 % (RenderScaleOptions).</summary>
        public Entity? RenderScaleDropdown;
        public Entity? DisplayDropdown;
        public Entity? ResolutionDropdown;
        public Entity? VSyncDropdown;
        /// <summary>The frame rate limit: Off, 30, 40, 60, 120, 144, 240 (FrameRateOptions).</summary>
        public Entity? FrameRateDropdown;
        /// <summary>On a laptop's battery: 60 fps (0), As plugged in (1).</summary>
        public Entity? BatteryDropdown;

        // The frame rate limit's choices (0: none), and the battery's limit when it has one
        static readonly int[] FrameRateOptions = { 0, 30, 40, 60, 120, 144, 240 };
        const int BatteryLimit = 60;

        /// <summary>The button that puts the lists' choices in place (shown dimmed while there is nothing to apply).</summary>
        public Entity? ApplyButton;

        /// <summary>The Controls screen (a UI Rect, hidden until the Controls button opens it).</summary>
        public Entity? ControlsPanel;

        /// <summary>The Controls screen's buttons, each showing its binding with a UI Text of its own.</summary>
        public Entity? AccelerateKey;
        public Entity? AcceleratePad;
        public Entity? BrakeKey;
        public Entity? BrakePad;
        public Entity? SteerLeftKey;
        public Entity? SteerRightKey;
        public Entity? HandbrakeKey;
        public Entity? HandbrakePad;
        public Entity? ShiftDownKey;
        public Entity? ShiftDownPad;
        public Entity? ShiftUpKey;
        public Entity? ShiftUpPad;
        public Entity? RespawnKey;
        public Entity? RespawnPad;

        /// <summary>A UI Text that says what to do while a binding waits for a press.</summary>
        public Entity? ControlsHint;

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
                new Binding(AccelerateKey, "Accelerate", false),
                new Binding(AcceleratePad, "Accelerate", true),
                new Binding(BrakeKey, "Brake", false),
                new Binding(BrakePad, "Brake", true),
                new Binding(SteerLeftKey, "Steer", false, BindingPart.Left),
                new Binding(SteerRightKey, "Steer", false, BindingPart.Right),
                new Binding(HandbrakeKey, "Handbrake", false),
                new Binding(HandbrakePad, "Handbrake", true),
                new Binding(ShiftDownKey, "ShiftDown", false),
                new Binding(ShiftDownPad, "ShiftDown", true),
                new Binding(ShiftUpKey, "ShiftUp", false),
                new Binding(ShiftUpPad, "ShiftUp", true),
                new Binding(RespawnKey, "Respawn", false),
                new Binding(RespawnPad, "Respawn", true),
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

        // On a phone: no mouse, window or keys; the Display list is the statistics over the game (Off, FPS only, Full:
        // DebugOverlayMode's order); the rows that stay are farther apart, for fingers
        void ArrangeForPhone()
        {
            foreach (string name in new[] { "Mouse sensitivity", "Resolution", "VSync", "On battery" })
                Show(Scene.FindEntityByName($"{name} Label"), false);
            foreach (Entity? control in new[] { MouseSlider, MouseValue, ResolutionDropdown, VSyncDropdown, BatteryDropdown, Scene.FindEntityByName("Controls Button") })
                Show(control, false);
            SetText(Scene.FindEntityByName("Display Label"), "Statistics");
            if (Dropdown(DisplayDropdown) is UIDropdown statistics)
                statistics.Options = new[] { "Off", "FPS only", "Full" };
            SetText(Scene.FindEntityByName("Menu Hint"), "");
            SetText(Scene.FindEntityByName("Pause Hint"), "");
            SetText(Scene.FindEntityByName("Settings Hint"), ""); // (no room under the buttons)

            (string Name, Entity? Control, Entity? Value)[] rows =
            {
                ("Music", MusicSlider, MusicValue), ("Effects", EffectsSlider, EffectsValue),
                ("Gearbox", GearboxDropdown, null), ("Engine power", PowerDropdown, null), ("Ghost", GhostDropdown, null),
                ("Quality", QualityDropdown, null), ("Render scale", RenderScaleDropdown, null), ("Display", DisplayDropdown, null),
                ("Frame rate limit", FrameRateDropdown, null),
            };
            for (int i = 0; i < rows.Length; i++)
            {
                foreach (Entity? entity in new[] { Scene.FindEntityByName($"{rows[i].Name} Label"), rows[i].Control, rows[i].Value })
                {
                    if (entity?.GetComponent<UIRect>() is not UIRect rect)
                        continue;
                    rect.Position = new Vector2(rect.Position.X, -315.0f + 74.0f * i);
                    if (Dropdown(entity) != null)
                        rect.Size = new Vector2(rect.Size.X, 62.0f);
                    else if (Slider(entity) != null)
                        rect.Size = new Vector2(rect.Size.X, 22.0f);
                }
            }
            // A phone's screen is wider than a monitor's, which leaves less room above and below
            if (Scene.FindEntityByName("Settings Title")?.GetComponent<UIRect>() is UIRect title)
                title.Position = new Vector2(0.0f, -400.0f);
            MoveTo(ApplyButton, -210.0f);
            MoveTo(Scene.FindEntityByName("Settings Back Button"), 210.0f);
        }

        static void MoveTo(Entity? entity, float x)
        {
            if (entity?.GetComponent<UIRect>() is UIRect rect)
                rect.Position = new Vector2(x, rect.Position.Y);
        }

        // The Display list's choice that is in place: the screen's mode, on a phone the statistics'
        static int DisplayIndex() => Application.IsMobile ? (int)Screen.DebugOverlay : Application.Fullscreen ? 0 : 1;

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

        Entity?[] Lists => new[] { GearboxDropdown, PowerDropdown, GhostDropdown, QualityDropdown, RenderScaleDropdown, DisplayDropdown, ResolutionDropdown, VSyncDropdown, FrameRateDropdown, BatteryDropdown };

        // The frame rate limit in force as the list's entry (a limit the list doesn't have: the nearest above it, else Off)
        static int FrameRateIndex()
        {
            int limit = Application.FrameRateLimit;
            if (limit <= 0)
                return 0;
            for (int i = 1; i < FrameRateOptions.Length; i++)
                if (FrameRateOptions[i] >= limit)
                    return i;
            return 0;
        }

        static int BatteryIndex() => Application.BatteryFrameRateLimit > 0 ? 0 : 1;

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
            if (Dropdown(GearboxDropdown) is UIDropdown gearbox && (gearbox.Value == 1) != GameOptions.ManualGearbox)
                return true;
            if (Dropdown(PowerDropdown) is UIDropdown power && (power.Value == 1) != GameOptions.RealisticPower)
                return true;
            if (Dropdown(GhostDropdown) is UIDropdown ghost && (ghost.Value == 1) != GameOptions.Ghost)
                return true;
            if (Dropdown(QualityDropdown) is UIDropdown quality &&
                quality.Value != (Quality.IsAutomatic ? 0 : Math.Max(0, Array.IndexOf(QualityOptions, Quality.Level))))
                return true;
            if (Dropdown(RenderScaleDropdown) is UIDropdown renderScale && renderScale.Value != RenderScaleIndex())
                return true;
            if (Dropdown(DisplayDropdown) is UIDropdown display && display.Value != DisplayIndex())
                return true;
            if (Dropdown(ResolutionDropdown) is UIDropdown resolution && resolution.Value >= 0 && resolution.Value < resolutions.Length &&
                !resolutions[resolution.Value].Equals(Application.Resolution))
                return true;
            if (Dropdown(FrameRateDropdown) is UIDropdown frameRate && frameRate.Value != FrameRateIndex())
                return true;
            if (Dropdown(BatteryDropdown) is UIDropdown battery && battery.Value != BatteryIndex())
                return true;
            return Dropdown(VSyncDropdown) is UIDropdown vsync && (vsync.Value == 1) != Application.VSync;
        }

        // The Apply button's On Click: the lists' choices in place, those that differ from what is (the window changes after
        // this frame, so the lists show the engine's values again a few frames later)
        void Apply()
        {
            if (!pending)
                return;
            if (Dropdown(GearboxDropdown) is UIDropdown gearbox && (gearbox.Value == 1) != GameOptions.ManualGearbox)
                GameOptions.SetManualGearbox(gearbox.Value == 1);
            if (Dropdown(PowerDropdown) is UIDropdown power && (power.Value == 1) != GameOptions.RealisticPower)
                GameOptions.SetRealisticPower(power.Value == 1);
            if (Dropdown(GhostDropdown) is UIDropdown ghost && (ghost.Value == 1) != GameOptions.Ghost)
                GameOptions.SetGhost(ghost.Value == 1);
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
            if (Dropdown(DisplayDropdown) is UIDropdown display && display.Value != DisplayIndex())
            {
                if (Application.IsMobile)
                    GameOptions.SetStatistics((DebugOverlayMode)display.Value);
                else
                    Application.Fullscreen = display.Value == 0;
            }
            if (Dropdown(VSyncDropdown) is UIDropdown vsync && (vsync.Value == 1) != Application.VSync)
                Application.VSync = vsync.Value == 1;
            if (Dropdown(FrameRateDropdown) is UIDropdown frameRate && frameRate.Value != FrameRateIndex())
                Application.FrameRateLimit = FrameRateOptions[Math.Clamp(frameRate.Value, 0, FrameRateOptions.Length - 1)];
            if (Dropdown(BatteryDropdown) is UIDropdown battery && battery.Value != BatteryIndex())
                Application.BatteryFrameRateLimit = battery.Value == 0 ? BatteryLimit : 0;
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
                resolution.Options = options.Length > 0 ? options : new[] { "Only in the built game" };
                resolution.Interactable = options.Length > 0;
            }
            ShowLists();
        }

        // The lists show what the engine has now (also after F11, or a choice that didn't take)
        void ShowLists()
        {
            if (Dropdown(GearboxDropdown) is UIDropdown gearbox && !gearbox.IsOpen)
                gearbox.Value = GameOptions.ManualGearbox ? 1 : 0;
            if (Dropdown(PowerDropdown) is UIDropdown power && !power.IsOpen)
                power.Value = GameOptions.RealisticPower ? 1 : 0;
            if (Dropdown(GhostDropdown) is UIDropdown ghost && !ghost.IsOpen)
                ghost.Value = GameOptions.Ghost ? 1 : 0;
            if (Dropdown(QualityDropdown) is UIDropdown quality && !quality.IsOpen)
                quality.Value = Quality.IsAutomatic ? 0 : Math.Max(0, Array.IndexOf(QualityOptions, Quality.Level));
            if (Dropdown(RenderScaleDropdown) is UIDropdown renderScale && !renderScale.IsOpen)
                renderScale.Value = RenderScaleIndex();
            if (Dropdown(DisplayDropdown) is UIDropdown display && !display.IsOpen)
                display.Value = DisplayIndex();
            if (Dropdown(ResolutionDropdown) is UIDropdown resolution && !resolution.IsOpen && resolutions.Length > 0)
                resolution.Value = Math.Max(0, Array.IndexOf(resolutions, Application.Resolution));
            if (Dropdown(VSyncDropdown) is UIDropdown vsync && !vsync.IsOpen)
                vsync.Value = Application.VSync ? 1 : 0;
            if (Dropdown(FrameRateDropdown) is UIDropdown frameRate && !frameRate.IsOpen)
                frameRate.Value = FrameRateIndex();
            if (Dropdown(BatteryDropdown) is UIDropdown battery && !battery.IsOpen)
                battery.Value = BatteryIndex();
        }

        void OpenControls()
        {
            controlsOpen = true;
            Show(Panel, false);
            Show(ControlsPanel, true);
            ShowBindings();
            Button(AccelerateKey)?.Select();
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
