namespace Morava
{
    /// <summary>
    /// How much of the renderer's work the game asks of the computer: a Settings menu's Quality. High is the scenes as they
    /// were made in the editor; Ultra asks more (larger shadow maps, ray-traced effects at full resolution), Medium and Low
    /// less (no ray tracing, smaller shadow maps; Low also without ambient occlusion, drawn at 75 % of the size, and
    /// from the next scene on with smaller textures). Mobile and MobileLow are for phones. Until the player chooses, the game
    /// picks a tier for the GPU (automatic: by its speed, which a short test measures once, its memory and the window's size;
    /// High only with ray tracing, never Ultra, and the two Mobile ones only on a phone), or the project's default.
    /// </summary>
    public static unsafe class Quality
    {
        /// <summary>
        /// The tier the game is drawn with. Set: from the next frame on, and the player's choice is kept for the next runs
        /// too (in the editor's Play as well: the Viewport shows it).
        /// </summary>
        public static QualityLevel Level
        {
            get => (QualityLevel)Interop.Game->Quality_GetLevel();
            set => Interop.Game->Quality_SetLevel((int)value);
        }

        /// <summary>The player chose no tier: the game's pick for the GPU (or the project's default) draws.</summary>
        public static bool IsAutomatic => Interop.Game->Quality_IsAutomatic() != 0;

        /// <summary>Forgets the player's choice: the game picks again (from the next frame on).</summary>
        public static void SetAutomatic() => Interop.Game->Quality_SetLevel(-1);

        /// <summary>
        /// The render scale: the share of the view's width and height the scene is drawn at, 0.5 to 1. The picture is then
        /// scaled up to the view; the UI is always drawn at the view's own size, so text stays sharp. At 0.67 the GPU draws less than half
        /// of the pixels. Set: from the next frame on, and the player's choice is kept for the next runs too. Until the player
        /// chooses it is automatic: the quality tier's (0.75 for Low, 1 for the others), and less, down to 0.5, while the GPU
        /// can't draw 60 frames a second (or the frame rate limit, when that is lower), as a laptop's or a phone's that got hot.
        /// </summary>
        public static float RenderScale
        {
            get => Interop.Game->Quality_GetRenderScale();
            set => Interop.Game->Quality_SetRenderScale(System.Math.Clamp(value, 0.5f, 1.0f));
        }

        /// <summary>The player chose no render scale: the quality tier's draws, or a lower one when the GPU is too slow for it.</summary>
        public static bool IsRenderScaleAutomatic => Interop.Game->Quality_IsRenderScaleAutomatic() != 0;

        /// <summary>Forgets the player's render scale: automatic again (from the next frame on).</summary>
        public static void SetRenderScaleAutomatic() => Interop.Game->Quality_SetRenderScale(0.0f);

        /// <summary>The GPU traces rays: High and Ultra use it for reflections and ambient occlusion.</summary>
        public static bool RayTracingSupported => Interop.Game->Quality_IsRayTracingSupported() != 0;
    }

    /// <summary>A quality tier (Quality.Level).</summary>
    public enum QualityLevel
    {
        /// <summary>As Mobile at half the size, without bloom, with the sun's shadows only.</summary>
        MobileLow = -3,
        /// <summary>For a phone's GPU: as Low, with simpler lighting and water, and other cameras' pictures every 4th frame.</summary>
        Mobile = -2,
        /// <summary>Drawn at 75 % of the size, no ray tracing, small shadow maps, no ambient occlusion, FXAA.</summary>
        Low = 0,
        /// <summary>No ray tracing, smaller shadow maps.</summary>
        Medium = 1,
        /// <summary>The scenes as they were made in the editor.</summary>
        High = 2,
        /// <summary>Larger shadow maps, ray-traced effects at full resolution.</summary>
        Ultra = 3,
    }
}
