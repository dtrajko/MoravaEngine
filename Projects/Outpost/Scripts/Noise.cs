using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>What made a noise (the guards react to each in their own way: docs/games/Shooter_Plan.html, Phase 5.2).</summary>
    public enum NoiseKind
    {
        /// <summary>A step (its loudness: walking quietly, moving, sprinting) or a landing.</summary>
        Step,
        /// <summary>A gunshot, heard far.</summary>
        Shot,
        /// <summary>A bullet striking near (a shot the hearer didn't see: someone shoots at or near it).</summary>
        Impact,
        /// <summary>A guard calling the others on its radio (Phase 5.3: its group comes; its Source is the guard).</summary>
        Call,
    }

    /// <summary>A noise: where, how far it carries (meters, in the open), who made it, when (the game's time).</summary>
    public readonly struct NoiseEvent
    {
        public readonly Vector3 Position;
        public readonly float Radius;
        public readonly Entity? Source;
        public readonly NoiseKind Kind;
        public readonly double Time;
        public readonly int Serial;

        public NoiseEvent(Vector3 position, float radius, Entity? source, NoiseKind kind, double time, int serial)
        {
            Position = position;
            Radius = radius;
            Source = source;
            Kind = kind;
            Time = time;
            Serial = serial;
        }
    }

    /// <summary>
    /// The game's noises (Phase 5.2): what is heard. The player's steps (the louder the farther: a sprint's carry 18 m, a
    /// quiet walk's 2), its landings, its shots (each gun's NoiseRadius) and where they strike, the guards' shots. A guard
    /// hears a noise within its radius, half as far through a wall (Hears). Kept for two seconds, each with its number: a
    /// hearer goes through those newer than the last one it heard.
    /// </summary>
    public static class Noise
    {
        static readonly List<NoiseEvent> recent = new();
        static int serial;

        /// <summary>Seconds a noise is kept for the hearers.</summary>
        public const double KeepSeconds = 2.0;

        /// <summary>A noise through a wall (something solid between it and the hearer) carries this times as far.</summary>
        public const float ThroughWalls = 0.5f;

        /// <summary>The last noise's number (0: none yet).</summary>
        public static int LastSerial => serial;

        /// <summary>The noises of the last two seconds, oldest first.</summary>
        public static IReadOnlyList<NoiseEvent> Recent
        {
            get
            {
                Forget();
                return recent;
            }
        }

        /// <summary>A noise made (Radius 0 or less: none).</summary>
        public static void Make(Vector3 position, float radius, Entity? source, NoiseKind kind)
        {
            if (radius <= 0.0f)
                return;
            Forget();
            recent.Add(new NoiseEvent(position, radius, source, kind, Time.GameTime, ++serial));
        }

        /// <summary>
        /// Whether a hearer at ears hears the noise: within its radius, or half of it when something solid is between (a
        /// wall, a floor; the hearer itself is ignored).
        /// </summary>
        public static bool Hears(in NoiseEvent noise, Vector3 ears, Entity? hearer)
        {
            float distance = Vector3.Distance(noise.Position, ears);
            if (distance > noise.Radius)
                return false;
            if (distance <= noise.Radius * ThroughWalls)
                return true;
            Vector3 way = ears - noise.Position;
            return !Physics.Raycast(noise.Position, way / MathF.Max(distance, 0.001f), distance, out _, PhysicsLayers.Static, hearer);
        }

        // A scene loaded again starts at a later game time or the same: what is older than now - KeepSeconds (or from the
        // future: another scene's) goes
        static void Forget()
        {
            double now = Time.GameTime;
            recent.RemoveAll(n => n.Time < now - KeepSeconds || n.Time > now + 0.5 || !(n.Source?.IsAlive ?? true));
        }
    }
}
