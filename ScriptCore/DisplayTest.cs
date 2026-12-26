using System;
using System.Collections.Generic;

namespace Morava
{
    /// <summary>How finished frames reach the screen (DisplayTest).</summary>
    public enum PresentMode
    {
        /// <summary>Every frame waits for the display's refresh: no tearing.</summary>
        VSync,
        /// <summary>As VSync, but a frame that comes late is shown at once: it tears.</summary>
        VSyncRelaxed,
        /// <summary>
        /// No waiting: each refresh shows the newest frame, the others are thrown away. Made to be without tearing, but on
        /// one computer with a 180 Hz display it tore with a frame rate limit of 180 and 240, and not without a limit.
        /// </summary>
        Mailbox,
        /// <summary>No waiting: each frame is shown at once, and tears.</summary>
        Immediate
    }

    /// <summary>
    /// The present mode and the frame rate limit for a test, to see their difference. Unlike Application.VSync and
    /// Application.FrameRateLimit (a player's settings) they work in the editor's Play too, nothing is saved, and when the
    /// game ends they are as they were before.
    /// </summary>
    public static unsafe class DisplayTest
    {
        /// <summary>The modes this computer has for the window.</summary>
        public static PresentMode[] PresentModes
        {
            get
            {
                int available = Interop.Game->DisplayTest_GetModes();
                var modes = new List<PresentMode>();
                foreach (PresentMode mode in Enum.GetValues<PresentMode>())
                {
                    if ((available & (1 << (int)mode)) != 0)
                        modes.Add(mode);
                }
                return modes.ToArray();
            }
        }

        /// <summary>The mode in use. Set: one of PresentModes (another one changes nothing), from the next frame on.</summary>
        public static PresentMode PresentMode
        {
            get => (PresentMode)Math.Max(Interop.Game->DisplayTest_GetMode(), 0);
            set => Interop.Game->DisplayTest_SetMode((int)value);
        }

        /// <summary>The mode the engine takes by itself.</summary>
        public static PresentMode DefaultPresentMode => (PresentMode)Math.Max(Interop.Game->DisplayTest_GetDefaultMode(), 0);

        /// <summary>Frames a second at most (0: no limit).</summary>
        public static int FrameRateLimit
        {
            get => Interop.Game->DisplayTest_GetLimit();
            set => Interop.Game->DisplayTest_SetLimit(Math.Max(value, 0));
        }

        /// <summary>The refresh rate of the monitor the window is on, in Hz (0: not known).</summary>
        public static int RefreshRate => Interop.Game->DisplayTest_GetRefreshRate();

        /// <summary>The engine's own mode again, and the game's frame rate limit (Application.FrameRateLimit).</summary>
        public static void Reset()
        {
            Interop.Game->DisplayTest_SetMode(-1);
            FrameRateLimit = Application.FrameRateLimit;
        }
    }
}
