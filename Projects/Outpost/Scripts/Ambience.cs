using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The base's ambience (docs/games/Shooter_Plan.html, Phase 8.2): the wind (Wind: a looped AudioSource, not in space),
    /// fuller outside, quieter under a roof (a ray up from the player's head finds one within RoofCheck meters); and, while
    /// the player is outside, a small bird now and then (every BirdEvery seconds, give or take half) somewhere around it,
    /// BirdDistance away and up in the trees' height (Tools/Audio/GenerateGameSounds.py: Wind_Loop, Bird_1 to _4).
    /// Phase 10.2, the night (BaseNight's variant): the crickets (Crickets: a looped AudioSource, quieter under a roof as
    /// the wind), the base's power heard far off outdoors (FarHum: until the breaker is cut, Power.IsOn), and owls for
    /// the birds (ByNight: OwlClips, less often and farther).
    /// </summary>
    public class Ambience : Entity
    {
        public Entity? Wind, Crickets, FarHum;

        /// <summary>The crickets' volume outside and under a roof; the far hum's outside (under a roof a third of it).</summary>
        public float OutsideCrickets = 0.3f, InsideCrickets = 0.06f, FarHumVolume = 0.25f;

        /// <summary>The wind's volume outside, and under a roof.</summary>
        public float OutsideWind = 0.15f, InsideWind = 0.05f;

        /// <summary>Seconds the wind takes to go from one to the other.</summary>
        public float WindFade = 1.5f;

        /// <summary>Meters up from the head a roof is looked for.</summary>
        public float RoofCheck = 25.0f;

        /// <summary>Seconds between birds (on average), their distance from the player (from, to), their volume.</summary>
        public float BirdEvery = 9.0f, BirdNear = 15.0f, BirdFar = 35.0f, BirdVolume = 0.35f;

        public string BirdClips = "Assets/Audio/Bird_1.wav Assets/Audio/Bird_2.wav Assets/Audio/Bird_3.wav Assets/Audio/Bird_4.wav";

        /// <summary>
        /// Phase 10.2: a night scene: OwlClips for the birds. (A list in a scene's field would be taken for one file by
        /// the game's pack, which checks every field naming an asset: the lists stay here.)
        /// </summary>
        public bool ByNight;
        public string OwlClips = "Assets/Audio/Owl_1.wav Assets/Audio/Owl_2.wav";

        AudioSource? wind, crickets, farHum;
        Player? player;
        string[] birds = Array.Empty<string>();
        readonly Random random = new(8022);
        float windLevel, cricketsLevel, humLevel, nextBird;

        /// <summary>The player is under a roof now (a test reads it).</summary>
        public bool Inside { get; private set; }

        /// <summary>Birds heard since the scene started (a test reads it).</summary>
        public int BirdsHeard { get; private set; }

        protected override void OnCreate()
        {
            wind = Wind?.GetComponent<AudioSource>();
            crickets = Crickets?.GetComponent<AudioSource>();
            farHum = FarHum?.GetComponent<AudioSource>();
            birds = (ByNight ? OwlClips : BirdClips).Split(' ', StringSplitOptions.RemoveEmptyEntries);
            foreach (string bird in birds)
                Audio.Preload(bird);
            nextBird = BirdEvery * 0.5f;
        }

        protected override void OnUpdate(float dt)
        {
            player ??= Scene.FindEntityByName("Player") as Player;
            if (player == null)
                return;
            Vector3 head = player.WorldPosition + new Vector3(0.0f, 1.6f, 0.0f);
            Inside = Physics.Raycast(head, Vector3.UnitY, RoofCheck, out _, PhysicsLayers.Static);
            Fade(wind, ref windLevel, Inside ? InsideWind : OutsideWind, OutsideWind - InsideWind);
            Fade(crickets, ref cricketsLevel, Inside ? InsideCrickets : OutsideCrickets, OutsideCrickets - InsideCrickets);
            Fade(farHum, ref humLevel, !Power.IsOn ? 0.0f : Inside ? FarHumVolume / 3.0f : FarHumVolume, FarHumVolume);
            if (Inside || player.IsDead || birds.Length == 0)
                return;
            nextBird -= dt;
            if (nextBird > 0.0f)
                return;
            nextBird = BirdEvery * (0.5f + (float)random.NextDouble());
            float angle = (float)(random.NextDouble() * Math.PI * 2.0);
            float distance = BirdNear + (BirdFar - BirdNear) * (float)random.NextDouble();
            Vector3 at = head + new Vector3(MathF.Cos(angle) * distance, 3.0f + 8.0f * (float)random.NextDouble(), MathF.Sin(angle) * distance);
            Audio.PlayOneShot(birds[random.Next(birds.Length)], at, BirdVolume * (0.7f + 0.3f * (float)random.NextDouble()),
                              AudioBus.Effects, 0.92f + 0.16f * (float)random.NextDouble());
            BirdsHeard++;
        }

        // A loop toward its wanted volume, a span (from one of its levels to the other) in WindFade seconds
        void Fade(AudioSource? source, ref float level, float wanted, float span)
        {
            if (source == null)
                return;
            if (!source.IsPlaying)
                source.Play();
            float step = Time.UnscaledDeltaTime * MathF.Abs(span) / MathF.Max(0.05f, WindFade);
            level = wanted > level ? MathF.Min(wanted, level + step) : MathF.Max(wanted, level - step);
            source.Volume = level;
        }

        /// <summary>The crickets' and the far hum's volumes now (a test reads them).</summary>
        public (float Crickets, float FarHum) NightLevels => (cricketsLevel, humLevel);
    }
}
