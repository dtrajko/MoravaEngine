using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A demolition charge (docs/games/Shooter_Plan.html, Phase 10.2, "Lights Out": one on the radio sets, one on the fuel
    /// tank): hidden until its Station's work is done (the Station's Charge: Arm), then there, its light blinking. When the
    /// mission is complete it goes off Delay seconds later: a flash (Flash, a point light, fading), fire and smoke (Fire and
    /// Smoke, particle emitters: a burst each, up), the charge gone; then a fire burning there BurnSeconds (the emitters
    /// going on at FireRate and SmokeRate, the light flickering about BurnIntensity: seen from afar at night). The sound comes later by the distance (sound's 343 m/s)
    /// and quieter (half as loud at twice SoundNear), and with it the view's shake, the less the farther (none past ShakeFar).
    /// Its model is the entity's own Model.
    /// </summary>
    public class Charge : Entity
    {
        /// <summary>A point light on the detonator (off until armed): on BlinkOn seconds each BlinkEvery.</summary>
        public Entity? Blink;
        public float BlinkEvery = 1.0f, BlinkOn = 0.12f;

        /// <summary>The flash (a point light, off until then), its brightness at first and the seconds it fades in.</summary>
        public Entity? Flash;
        public float FlashIntensity = 400.0f, FlashSeconds = 0.9f;

        /// <summary>The fire left burning: seconds, the light's brightness, the particles a second.</summary>
        public float BurnSeconds = 45.0f, BurnIntensity = 60.0f, FireRate = 25.0f, SmokeRate = 4.0f;

        /// <summary>
        /// The fire's and the smoke's emitters, and how many particles each bursts (from where each is: put them at the
        /// roof, the flames come out through it).
        /// </summary>
        public Entity? Fire, Smoke;
        public int FireCount = 60, SmokeCount = 40;

        /// <summary>Seconds after the mission is complete it goes off (two charges: one after the other).</summary>
        public float Delay = 0.3f;

        public string Sound = "Assets/Audio/Explosion.wav";
        public float SoundVolume = 1.0f, SoundNear = 40.0f;

        /// <summary>The view's shake at its peak near it (degrees down and rolled), and the distance it fades out at.</summary>
        public float ShakePitch = 2.5f, ShakeRoll = 3.0f, ShakeFar = 260.0f;

        public bool IsArmed { get; private set; }
        public bool HasGoneOff { get; private set; }

        /// <summary>The scene's charges (a test reads them).</summary>
        public static IReadOnlyList<Charge> All
        {
            get
            {
                all.RemoveAll(c => !c.IsAlive);
                return all;
            }
        }

        static readonly List<Charge> all = new();

        const float SpeedOfSound = 343.0f;

        Model? model;
        PointLight? blink, flash;
        float clock, countdown = -1.0f, flashTime = -1.0f, soundIn = -1.0f;
        ParticleEmitter? fire, smoke;

        protected override void OnCreate()
        {
            all.RemoveAll(c => !c.IsAlive);
            all.Add(this);
            Audio.Preload(Sound);
            model = GetComponent<Model>();
            blink = Blink?.GetComponent<PointLight>();
            flash = Flash?.GetComponent<PointLight>();
            fire = Fire?.GetComponent<ParticleEmitter>();
            smoke = Smoke?.GetComponent<ParticleEmitter>();
            Show(false);
            if (blink != null) blink.Enabled = false;
            if (flash != null) flash.Enabled = false;
        }

        /// <summary>Planted: there, its light blinking (once: later calls do nothing).</summary>
        public void Arm()
        {
            if (IsArmed)
                return;
            IsArmed = true;
            clock = 0.0f;
            Show(true);
            Log.Info($"{Name}: armed");
        }

        protected override void OnUpdate(float dt)
        {
            if (!IsArmed)
                return;
            clock += dt;
            if (!HasGoneOff)
            {
                if (blink != null)
                {
                    bool on = clock % MathF.Max(0.1f, BlinkEvery) < BlinkOn;
                    if (blink.Enabled != on) blink.Enabled = on;
                }
                if (countdown < 0.0f && Mission.State == MissionState.Complete)
                    countdown = Delay;
                if (countdown >= 0.0f && (countdown -= dt) <= 0.0f)
                    GoOff();
                return;
            }

            if (flashTime >= 0.0f)
            {
                flashTime += dt;
                float t = flashTime / MathF.Max(0.05f, FlashSeconds);
                // The flash fading to the fire's light, which flickers (two slow waves and a fast one) until it dies down
                float burn = flashTime < BurnSeconds ? BurnIntensity * MathF.Min(1.0f, 3.0f * (1.0f - flashTime / BurnSeconds)) *
                    (0.75f + 0.12f * MathF.Sin(flashTime * 7.3f) + 0.08f * MathF.Sin(flashTime * 13.1f + 1.7f) + 0.05f * MathF.Sin(flashTime * 31.0f)) : 0.0f;
                float flashNow = t < 1.0f ? FlashIntensity * (1.0f - t) * (1.0f - t) : 0.0f;
                if (flash != null)
                    flash.Intensity = MathF.Max(flashNow, burn);
                if (flashTime >= BurnSeconds)
                {
                    if (flash != null) flash.Enabled = false;
                    if (fire != null) fire.Emitting = false;
                    if (smoke != null) smoke.Emitting = false;
                    flashTime = -1.0f;
                }
            }
            if (soundIn >= 0.0f && (soundIn -= dt) <= 0.0f)
            {
                soundIn = -1.0f;
                Heard();
            }
        }

        void GoOff()
        {
            HasGoneOff = true;
            Show(false);
            if (blink != null) blink.Enabled = false;
            Vector3 at = WorldPosition;
            if (flash != null)
            {
                flash.Intensity = FlashIntensity;
                flash.Enabled = true;
                flashTime = 0.0f;
            }
            if (fire != null)
            {
                fire.Emit(FireCount, new ParticleBurst(Fire!.WorldPosition, Vector3.UnitY));
                fire.Rate = FireRate;
                fire.Emitting = BurnSeconds > 0.0f;
            }
            if (smoke != null)
            {
                smoke.Emit(SmokeCount, new ParticleBurst(Smoke!.WorldPosition, Vector3.UnitY));
                smoke.Rate = SmokeRate;
                smoke.Emitting = BurnSeconds > 0.0f;
            }
            Player? player = Scene.FindEntityByName("Player") as Player;
            float distance = player != null ? Vector3.Distance(player.WorldPosition, at) : 0.0f;
            soundIn = distance / SpeedOfSound;
            Log.Info($"{Name}: gone off, {distance:0} m from the player (heard in {soundIn:0.00} s)");
        }

        // The sound and the shock reach the player
        void Heard()
        {
            Vector3 at = WorldPosition;
            if (!string.IsNullOrEmpty(Sound))
                Audio.PlayOneShot(Sound, at, SoundVolume, AudioBus.Effects, 1.0f, SoundNear);
            if (Scene.FindEntityByName("Player") is Player player && !player.IsDead)
            {
                float distance = Vector3.Distance(player.WorldPosition, at);
                float near = Math.Clamp(1.0f - distance / MathF.Max(1.0f, ShakeFar), 0.0f, 1.0f);
                if (near > 0.0f)
                    player.ShakeView(ShakePitch * near, 0.0f, ShakeRoll * near * (all.IndexOf(this) % 2 == 0 ? 1.0f : -1.0f));
            }
        }

        void Show(bool shown)
        {
            if (model != null && model.Visible != shown)
                model.Visible = shown;
        }
    }
}
