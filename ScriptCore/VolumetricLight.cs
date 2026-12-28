namespace Morava
{
    /// <summary>
    /// Volumetric light: lamps' beams, and the sun's, seen in dusty or damp air. How thick the air is, and how bright the
    /// beams, is set in the scene's Environment (the editor's Environment panel).
    /// </summary>
    public static unsafe class VolumetricLight
    {
        /// <summary>
        /// On or off, for the scene that plays. Another scene has its own setting: a game with a switch for it in its menu sets
        /// this when a scene starts. At the quality tier Low it isn't drawn, whatever this says.
        /// </summary>
        public static bool Enabled
        {
            get => Interop.Game->VolumetricLight_GetEnabled() != 0;
            set => Interop.Game->VolumetricLight_SetEnabled(value ? 1 : 0);
        }
    }
}
