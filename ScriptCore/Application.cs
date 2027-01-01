namespace Morava
{
    /// <summary>The running game as a whole.</summary>
    public static unsafe class Application
    {
        /// <summary>
        /// Ends the game after this frame: the player closes its window, the editor stops Play (as its Stop button does).
        /// The settings are saved first (Settings). A main menu's Quit button.
        /// </summary>
        public static void Quit() => Interop.Game->Application_Quit();

        /// <summary>
        /// The game's window fills its monitor. Set, it changes after this frame (as F11 or Alt+Enter do), and the player's
        /// choice is kept for the next runs too. In the editor's Play: the Viewport alone on the monitor (F11), until Stop. A
        /// Settings menu's toggle.
        /// </summary>
        public static bool Fullscreen
        {
            get => Interop.Game->Application_GetFullscreen() != 0;
            set => Interop.Game->Application_SetFullscreen(value ? 1 : 0);
        }

        /// <summary>
        /// The sizes the monitor can show the game at in fullscreen, largest first (a smaller one draws fewer pixels: faster).
        /// Empty in the editor's Play (the game has the Viewport's size).
        /// </summary>
        public static Resolution[] Resolutions
        {
            get
            {
                uint* pairs = stackalloc uint[2 * 64];
                int count = Interop.Game->Application_GetResolutions(pairs, 64);
                var resolutions = new Resolution[System.Math.Min(count, 64)];
                for (int i = 0; i < resolutions.Length; i++)
                    resolutions[i] = new Resolution((int)pairs[i * 2], (int)pairs[i * 2 + 1]);
                return resolutions;
            }
        }

        /// <summary>
        /// The size fullscreen shows the game at (one of Resolutions; at first the monitor's own). Set: in fullscreen it
        /// changes after this frame, in a window at the next fullscreen; the player's choice is kept for the next runs too.
        /// </summary>
        public static Resolution Resolution
        {
            get
            {
                uint* size = stackalloc uint[2];
                Interop.Game->Application_GetResolution(size);
                return new Resolution((int)size[0], (int)size[1]);
            }
            set => Interop.Game->Application_SetResolution((uint)System.Math.Max(value.Width, 0), (uint)System.Math.Max(value.Height, 0));
        }

        /// <summary>
        /// The window waits for the display before it shows the next picture: no tearing, and no more frames than the
        /// display shows. Set, it changes after this frame; the player's choice is kept for the next runs too. The
        /// editor's Play starts as the editor runs (without it, whatever was kept); set there, it holds until Stop.
        /// </summary>
        public static bool VSync
        {
            get => Interop.Game->Application_GetVSync() != 0;
            set => Interop.Game->Application_SetVSync(value ? 1 : 0);
        }

        /// <summary>
        /// Frames a second at most (0: no limit): the game waits for the next frame instead of drawing frames nobody needs,
        /// so the computer draws less power and stays cooler. With VSync on, a limit at or above the display's refresh rate
        /// is left to VSync. Set, it holds from the next frame; the player's choice is kept for the next runs too. Until the
        /// player chooses: the project's (Project Settings: Frame Rate Limit; On a Phone there: 30 a second). The editor's Play starts with the editor's
        /// (none, unless its View menu says so); set there, it holds until Stop.
        /// </summary>
        public static int FrameRateLimit
        {
            get => Interop.Game->Application_GetFrameRateLimit();
            set => Interop.Game->Application_SetFrameRateLimit(System.Math.Max(value, 0));
        }

        /// <summary>
        /// Frames a second at most while a laptop runs on its battery (the lower of this and FrameRateLimit; 0: as plugged
        /// in). Less power drawn: the battery lasts longer, and one that can't give the GPU's full power doesn't turn the
        /// computer off. Kept as FrameRateLimit is; until the player chooses: the project's (default 60).
        /// </summary>
        public static int BatteryFrameRateLimit
        {
            get => Interop.Game->Application_GetBatteryFrameRateLimit();
            set => Interop.Game->Application_SetBatteryFrameRateLimit(System.Math.Max(value, 0));
        }

        /// <summary>
        /// A menu is on the screen: a finished game draws no more than about 60 frames a second, whatever the frame rate limit,
        /// so the graphics card can cool down. It holds until it is set to false or another scene is loaded. A paused game
        /// (Time.TimeScale 0) has this limit without it. The editor's Play has no such limit.
        /// </summary>
        public static bool MenuShown
        {
            get => Interop.Game->Application_GetMenuShown() != 0;
            set => Interop.Game->Application_SetMenuShown(value ? 1 : 0);
        }

        /// <summary>
        /// The computer's GPUs that can run the game, by name. Many laptops have two: one in the processor, and a faster
        /// graphics card. One name only: a settings menu has nothing to offer.
        /// </summary>
        public static string[] GraphicsCards
        {
            get
            {
                var names = new System.Collections.Generic.List<string>();
                while (GetGpu(names.Count) is string name) names.Add(name);
                return names.ToArray();
            }
        }

        /// <summary>The one that draws now (its index in GraphicsCards; -1: not known).</summary>
        public static int GraphicsCard => Interop.Game->Application_GetUsedGpu();

        /// <summary>
        /// The one the player wants, by name or a part of it; empty: the best one, which the engine finds itself. Kept for the
        /// next runs, and used from the next start on: a running game can't change its GPU.
        /// </summary>
        public static string PreferredGraphicsCard
        {
            get
            {
                char* buffer = stackalloc char[256];
                int length = Interop.Game->Application_GetPreferredGpu(buffer, 256);
                return new string(buffer, 0, System.Math.Clamp(length, 0, 256));
            }
            set
            {
                fixed (char* name = value ?? "")
                    Interop.Game->Application_SetPreferredGpu(name, value?.Length ?? 0);
            }
        }

        static string? GetGpu(int index)
        {
            char* buffer = stackalloc char[256];
            int length = Interop.Game->Application_GetGpu(index, buffer, 256);
            return length < 0 ? null : new string(buffer, 0, System.Math.Min(length, 256));
        }

        /// <summary>
        /// The game runs on a phone: fingers instead of a mouse and keys, one window that fills the screen, VSync always on. For menus
        /// that leave out what isn't there, and hints without key names. Also true on the computer with the editor's View > Play as on
        /// a Phone, or --as-phone, where the mouse is the finger.
        /// </summary>
        public static bool IsMobile => Interop.Game->Application_IsMobile() != 0;

        /// <summary>The computer runs on its battery now (false when it can't tell, and on a desktop).</summary>
        public static bool OnBattery => Interop.Game->Application_IsOnBattery() != 0;
    }

    /// <summary>A size in pixels: a fullscreen resolution.</summary>
    public readonly struct Resolution : System.IEquatable<Resolution>
    {
        /// <summary>A size of width x height pixels.</summary>
        public Resolution(int width, int height)
        {
            Width = width;
            Height = height;
        }

        /// <summary>Pixels across.</summary>
        public int Width { get; }

        /// <summary>Pixels down.</summary>
        public int Height { get; }

        /// <summary>The same size.</summary>
        public bool Equals(Resolution other) => Width == other.Width && Height == other.Height;

        /// <summary>The same size.</summary>
        public override bool Equals(object? obj) => obj is Resolution other && Equals(other);

        /// <summary>From the width and the height.</summary>
        public override int GetHashCode() => System.HashCode.Combine(Width, Height);

        /// <summary>The same size.</summary>
        public static bool operator ==(Resolution a, Resolution b) => a.Equals(b);

        /// <summary>Another size.</summary>
        public static bool operator !=(Resolution a, Resolution b) => !a.Equals(b);

        /// <summary>"1920 x 1080".</summary>
        public override string ToString() => $"{Width} x {Height}";
    }
}
