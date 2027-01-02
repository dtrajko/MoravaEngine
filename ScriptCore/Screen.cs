using System.Numerics;

namespace Morava
{
    /// <summary>What the engine shows of its own numbers over the game (Screen.DebugOverlay).</summary>
    public enum DebugOverlayMode
    {
        /// <summary>Nothing.</summary>
        Hidden,
        /// <summary>One small line in the top-right corner: the frame rate.</summary>
        FrameRate,
        /// <summary>Everything F3 shows.</summary>
        Full,
    }

    /// <summary>
    /// The game's view on the screen (Shooter Phase 7.2.1: a HUD mark over a place in the world): the player's window, or
    /// the editor's Viewport panel in its Play.
    /// </summary>
    public static unsafe class Screen
    {
        /// <summary>Its size in pixels.</summary>
        public static Vector2 Size
        {
            get
            {
                uint* size = stackalloc uint[2];
                Interop.Game->Screen_GetSize(size);
                return new Vector2(size[0], size[1]);
            }
        }

        /// <summary>
        /// The engine's debug overlay, for a game's settings (a phone has no F3, which shows and hides it on a computer).
        /// For this run: a game that wants it kept saves the choice itself (Settings).
        /// </summary>
        public static DebugOverlayMode DebugOverlay
        {
            get => (DebugOverlayMode)Interop.Game->Screen_GetDebugOverlay();
            set => Interop.Game->Screen_SetDebugOverlay((int)value);
        }

        /// <summary>
        /// How many pixels the debug overlay (F3) covers from the right edge, 0 while it is hidden: a HUD can move what it
        /// shows there aside.
        /// </summary>
        public static float DebugOverlayWidth => Interop.Game->Screen_GetDebugOverlayWidth();

        /// <summary>Its width over its height (16/9 before it has a size).</summary>
        public static float Aspect
        {
            get
            {
                Vector2 size = Size;
                return size.X > 0.0f && size.Y > 0.0f ? size.X / size.Y : 16.0f / 9.0f;
            }
        }
    }
}
