using System;
using System.Collections.Generic;
using System.Diagnostics;
using Morava;

namespace Sample
{
    /// <summary>
    /// The PresentModes scene's menu (on its canvas): drop-down lists of the present mode and the frame rate limit. A choice
    /// counts after Apply; Default puts the engine's own back at once. A line shows what is in use now.
    /// </summary>
    public class PresentModeMenu : Entity
    {
        /// <summary>The lists (UIDropdown).</summary>
        public Entity? ModeDropdown;
        public Entity? LimitDropdown;

        /// <summary>Dimmed while there is nothing to apply.</summary>
        public Entity? ApplyButton;

        /// <summary>A UI Text: the mode, the limit and the frame rate now.</summary>
        public Entity? StatusText;

        UIDropdown modeList = null!, limitList = null!;
        PresentMode[] modes = Array.Empty<PresentMode>();
        int[] limits = Array.Empty<int>();
        int shownRate = -1; // the monitor's rate the limits were listed for
        bool pending;       // a choice that isn't applied yet: the lists keep showing it
        readonly Stopwatch clock = Stopwatch.StartNew();
        int frames;
        double framesPerSecond;

        protected override void OnCreate()
        {
            modeList = ModeDropdown!.GetComponent<UIDropdown>()!;
            limitList = LimitDropdown!.GetComponent<UIDropdown>()!;
            modeList.ValueChanged += _ => pending = Differs();
            limitList.ValueChanged += _ => pending = Differs();
            FillLists();
        }

        // The options depend on the computer: the modes its window has, the usual limits and the monitor's own rate
        void FillLists()
        {
            modes = DisplayTest.PresentModes;
            modeList.Options = Array.ConvertAll(modes, NameOf);

            shownRate = DisplayTest.RefreshRate;
            var rates = new SortedSet<int> { 0, 30, 50, 60, 100, 120, 144, 240, shownRate, DisplayTest.FrameRateLimit };
            limits = new int[rates.Count];
            rates.CopyTo(limits);
            limitList.Options = Array.ConvertAll(limits, limit => limit == 0 ? "Off" : limit == shownRate ? $"{limit} (monitor)" : $"{limit}");
            ShowInUse();
        }

        void ShowInUse()
        {
            if (!modeList.IsOpen)
                modeList.Value = Math.Max(0, Array.IndexOf(modes, DisplayTest.PresentMode));
            if (!limitList.IsOpen)
                limitList.Value = Math.Max(0, Array.IndexOf(limits, DisplayTest.FrameRateLimit));
        }

        bool Differs() => Mode != DisplayTest.PresentMode || Limit != DisplayTest.FrameRateLimit;

        PresentMode Mode => modes.Length > 0 ? modes[Math.Clamp(modeList.Value, 0, modes.Length - 1)] : DisplayTest.PresentMode;
        int Limit => limits[Math.Clamp(limitList.Value, 0, limits.Length - 1)];

        // The Apply button's On Click
        void Apply()
        {
            DisplayTest.PresentMode = Mode;
            DisplayTest.FrameRateLimit = Limit;
            pending = false;
            Log.Info($"Present mode: {NameOf(Mode)}, frame rate limit: {(Limit == 0 ? "off" : Limit)}");
        }

        // The Default button's On Click
        void Default()
        {
            DisplayTest.Reset();
            pending = false;
            Log.Info("Present mode and frame rate limit: the engine's own again");
        }

        protected override void OnUpdate(float dt)
        {
            if (ApplyButton?.GetComponent<UIButton>() is UIButton apply && apply.Interactable != pending)
                apply.Interactable = pending;

            // Twice a second: the frame rate, and the lists again (the editor's View menu may have changed them, or the
            // window went to another monitor)
            frames++;
            if (clock.Elapsed.TotalSeconds < 0.5)
                return;
            framesPerSecond = frames / clock.Elapsed.TotalSeconds;
            frames = 0;
            clock.Restart();
            if (!pending)
            {
                bool listed = Array.IndexOf(limits, DisplayTest.FrameRateLimit) >= 0;
                if ((!listed || shownRate != DisplayTest.RefreshRate) && !modeList.IsOpen && !limitList.IsOpen)
                    FillLists();
                else
                    ShowInUse();
            }
            if (StatusText?.GetComponent<UIText>() is UIText status)
            {
                int limit = DisplayTest.FrameRateLimit;
                status.Text = $"Now: {NameOf(DisplayTest.PresentMode)}, {(limit == 0 ? "no limit" : $"limit {limit}")}, {framesPerSecond:0} fps";
            }
        }

        static string NameOf(PresentMode mode) => mode == PresentMode.VSyncRelaxed ? "VSync Relaxed" : mode.ToString();
    }
}
