using System;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The mission's music (docs/games/Shooter_Plan.html, Phase 8.2): one piece in three layers (Tools/Audio/
    /// GenerateOutpostMusic.py: Outpost_Calm, _Tension, _Combat, the same length), each an AudioSource of its own (Calm,
    /// Tension, Combat: looped, on the Music bus, not in space), started together so they stay in step; each layer's
    /// volume fades toward what the guards are doing. Calm: always, the stealth's bed. Tension: a guard noticed something
    /// (Suspicious, Investigate, Search). Combat: a guard fights (Combat), or the alarm is raised; held CombatHold seconds
    /// after the last of it. In fast (RiseSeconds), out slowly (FallSeconds). The mission failed or the player dead: all
    /// down to a quarter; complete: back to the calm layer alone. On unscaled time (the end screens stop the game).
    /// </summary>
    public class MusicDirector : Entity
    {
        public Entity? Calm, Tension, Combat;

        /// <summary>Seconds a layer takes to come in, to go out; seconds the fight's layer stays after the fight.</summary>
        public float RiseSeconds = 1.5f, FallSeconds = 5.0f, CombatHold = 8.0f;

        /// <summary>Each layer's volume at its fullest.</summary>
        public float CalmVolume = 1.0f, TensionVolume = 1.0f, CombatVolume = 1.0f;

        AudioSource? calm, tension, combat;
        float calmLevel, tensionLevel, combatLevel;
        double lastFight = -1000.0;
        bool started;

        /// <summary>The layers' volumes now, 0 to 1 of their fullest (a test reads them).</summary>
        public (float Calm, float Tension, float Combat) Levels => (calmLevel, tensionLevel, combatLevel);

        /// <summary>What the music plays for now: "Calm", "Tension" or "Combat".</summary>
        public string Mood { get; private set; } = "Calm";

        protected override void OnCreate()
        {
            calm = Calm?.GetComponent<AudioSource>();
            tension = Tension?.GetComponent<AudioSource>();
            combat = Combat?.GetComponent<AudioSource>();
            if (calm == null || tension == null || combat == null)
                Log.Warn($"{Name}: a layer without an AudioSource (Calm, Tension, Combat)");
        }

        protected override void OnUpdate(float dt)
        {
            if (!started)
            {
                // All three from the same moment (the first frame: the scene's sounds are loaded), silent but the calm one
                started = true;
                foreach (AudioSource? layer in new[] { calm, tension, combat })
                {
                    if (layer == null)
                        continue;
                    layer.Volume = 0.0f;
                    layer.Play();
                }
                Log.Info($"{Name}: the layers started ({(calm?.IsPlaying == true ? 1 : 0) + (tension?.IsPlaying == true ? 1 : 0) + (combat?.IsPlaying == true ? 1 : 0)} of 3 playing)");
            }
            float step = Time.UnscaledDeltaTime;
            string before = Mood;
            (float wantCalm, float wantTension, float wantCombat) = Wanted();
            if (Mood != before)
                Log.Info($"{Name}: {before} -> {Mood}");
            calmLevel = Toward(calmLevel, wantCalm, step);
            tensionLevel = Toward(tensionLevel, wantTension, step);
            combatLevel = Toward(combatLevel, wantCombat, step);
            if (calm != null) calm.Volume = calmLevel * CalmVolume;
            if (tension != null) tension.Volume = tensionLevel * TensionVolume;
            if (combat != null) combat.Volume = combatLevel * CombatVolume;
        }

        (float, float, float) Wanted()
        {
            if (Mission.State == MissionState.Failed || Scene.FindEntityByName("Player") is Player { IsDead: true })
            {
                Mood = "Calm";
                return (0.25f, 0.0f, 0.0f);
            }
            if (Mission.State == MissionState.Complete)
            {
                Mood = "Calm";
                return (1.0f, 0.0f, 0.0f);
            }
            bool fight = Alarm.IsRaised, noticed = false;
            foreach (Guard g in Guard.All)
            {
                fight |= g.State == GuardState.Combat;
                noticed |= g.State is GuardState.Suspicious or GuardState.Investigate or GuardState.Search;
            }
            if (fight)
                lastFight = Time.UnscaledTime;
            if (Time.UnscaledTime - lastFight < CombatHold)
            {
                Mood = "Combat";
                return (0.6f, 1.0f, 1.0f);
            }
            if (noticed)
            {
                Mood = "Tension";
                return (0.85f, 1.0f, 0.0f);
            }
            Mood = "Calm";
            return (1.0f, 0.0f, 0.0f);
        }

        float Toward(float level, float wanted, float dt)
        {
            float rate = 1.0f / MathF.Max(0.05f, wanted > level ? RiseSeconds : FallSeconds);
            return wanted > level ? MathF.Min(wanted, level + rate * dt) : MathF.Max(wanted, level - rate * dt);
        }
    }
}
