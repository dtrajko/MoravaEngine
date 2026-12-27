using System.Numerics;

namespace Morava
{
    /// <summary>The groups sounds are mixed in, each with its volume (the Audio panel's mixer). The engine's numbers (AudioBus).</summary>
    public enum AudioBus
    {
        /// <summary>Music: usually streamed, the same everywhere.</summary>
        Music = 0,
        /// <summary>The game's sounds: steps, hits, pickups.</summary>
        Effects = 1,
        /// <summary>Menus and buttons.</summary>
        UI = 2,
    }

    /// <summary>Sounds of the running game that belong to no entity, and its volumes.</summary>
    public static unsafe class Audio
    {
        /// <summary>
        /// Plays a sound file once, the same everywhere: clip is relative to the project ("Assets/Audio/Win.wav"). False when
        /// it can't be played (the log says why, once).
        /// </summary>
        public static bool PlayOneShot(string clip, float volume = 1.0f, AudioBus bus = AudioBus.Effects, float pitch = 1.0f)
        {
            fixed (char* chars = clip)
                return Interop.Game->Audio_PlayOneShot(chars, clip.Length, null, (int)bus, volume, pitch, 1.0f) != 0;
        }

        /// <summary>
        /// Plays a sound file once from a place in the world, from its side of the listener: at volume up to minDistance
        /// meters from the listener, quieter farther (half as loud at twice the distance). A third-person game's sounds
        /// of the player's character: about the camera's distance from it, so they don't get quieter with the camera.
        /// </summary>
        public static bool PlayOneShot(string clip, Vector3 position, float volume = 1.0f, AudioBus bus = AudioBus.Effects,
            float pitch = 1.0f, float minDistance = 1.0f)
        {
            fixed (char* chars = clip)
                return Interop.Game->Audio_PlayOneShot(chars, clip.Length, &position, (int)bus, volume, pitch, minDistance) != 0;
        }

        /// <summary>
        /// Loads a sound file the game will play later, in the background: in OnCreate. Without it a sound is loaded when it
        /// first plays, and that frame waits for the disk. variants: a name with {0} in it, numbered from 1 to variants
        /// ("Assets/Audio/Step_{0}.wav", 4). The clips of the scene's AudioSources are loaded with the scene. An empty name is
        /// no sound.
        /// </summary>
        public static void Preload(string clip, int variants = 0)
        {
            if (string.IsNullOrEmpty(clip))
                return;
            for (int i = 1; i <= variants; i++)
                Preload(string.Format(clip, i));
            if (variants > 0)
                return;
            fixed (char* chars = clip)
                Interop.Game->Audio_Preload(chars, clip.Length);
        }

        /// <summary>The volume everything goes through, 0 to 1: the player's choice (a Settings menu), kept for the next runs too.</summary>
        public static float MasterVolume
        {
            get => GetVolumes()[0];
            set { float[] volumes = GetVolumes(); volumes[0] = value; SetVolumes(volumes); }
        }

        /// <summary>A bus's volume, 0 to 1.</summary>
        public static float GetBusVolume(AudioBus bus) => GetVolumes()[1 + (int)bus];

        /// <summary>Sets a bus's volume, 0 to 1: the player's choice (a Settings menu's slider), kept for the next runs too (the settings file). A sound that fades sets its AudioSource's volume, not its bus's.</summary>
        public static void SetBusVolume(AudioBus bus, float volume)
        {
            float[] volumes = GetVolumes();
            volumes[1 + (int)bus] = volume;
            SetVolumes(volumes);
        }

        /// <summary>
        /// What is between the listener and a place, measured now: 0 nothing, about 0.6 a wall, to 1 thick walls; less when a
        /// sound gets round it. Spatial sounds are muffled by it (the AudioListener's Occlusion).
        /// </summary>
        public static float GetMuffling(Vector3 position) => Interop.Game->Audio_GetMuffling(&position);

        /// <summary>
        /// The room the listener is in (measured while the AudioListener's Reverb is on): how closed it is (0 outdoors to 1),
        /// the mean way to its walls (meters), and how long it echoes (seconds).
        /// </summary>
        public static (float Enclosure, float Size, float DecaySeconds) Room
        {
            get
            {
                float* room = stackalloc float[3];
                Interop.Game->Audio_GetRoom(room);
                return (room[0], room[1], room[2]);
            }
        }

        // Master, then each bus's
        const int VolumeCount = 4;

        static float[] GetVolumes()
        {
            float[] volumes = new float[VolumeCount];
            fixed (float* values = volumes)
                Interop.Game->Audio_GetVolumes(values);
            return volumes;
        }

        static void SetVolumes(float[] volumes)
        {
            fixed (float* values = volumes)
                Interop.Game->Audio_SetVolumes(values);
        }
    }
}
