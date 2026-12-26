namespace Morava
{
    /// <summary>
    /// Eye adaptation: the exposure follows how bright the picture is, slowly, as an eye does that comes out of a dark
    /// tunnel into the sun. How far and how fast is set in the scene's Environment (the editor's Environment panel).
    /// </summary>
    public static unsafe class EyeAdaptation
    {
        /// <summary>
        /// On or off, for the scene that plays (off: the exposure is the environment's). Another scene has its own setting: a
        /// game with a switch for it in its menu sets this when a scene starts.
        /// </summary>
        public static bool Enabled
        {
            get => Interop.Game->EyeAdaptation_GetEnabled() != 0;
            set => Interop.Game->EyeAdaptation_SetEnabled(value ? 1 : 0);
        }

        /// <summary>
        /// What it does to the picture now, in stops: 1 is twice as bright, -1 half as bright, 0 nothing.
        /// </summary>
        public static float Stops => Interop.Game->EyeAdaptation_GetStops();
    }
}
