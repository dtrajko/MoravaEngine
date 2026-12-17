using System.Collections.Generic;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The base's power (docs/games/Shooter_Plan.html, Phase 10.2: the breaker): the level builder tags what runs on it.
    /// Cut (the generator's breaker thrown, a Station with Effect PowerOff), what is tagged Powered goes dark (its point
    /// and spot lights off, its model hidden: the lamps' panels lit, the floodlights' heads), what is tagged Unpowered
    /// shows (the same models unlit) and the Emergency lights (dim red) come on. Restored (a guard threw the breaker
    /// back), each is as it was at the start: a light that was off then (the floodlights by day) stays off.
    /// </summary>
    public static class Power
    {
        sealed class Part
        {
            public Entity Entity = null!;
            public Light? Light;
            public Model? Model;
            public bool LightOn, ModelShown;
        }

        static readonly List<Part> powered = new(), unpowered = new(), emergency = new();

        /// <summary>The power is on (the start of a Play).</summary>
        public static bool IsOn { get; private set; } = true;

        /// <summary>
        /// Finds the tagged entities and notes how each is (the scene's start); the power on. The breaker's station calls
        /// it in its OnCreate (the scripts' statics outlive a Play in the editor).
        /// </summary>
        public static void Begin()
        {
            IsOn = true;
            broken.Clear();
            Collect("Powered", powered);
            Collect("Unpowered", unpowered);
            Collect("Emergency", emergency);
            Log.Info($"Power: {powered.Count} powered, {unpowered.Count} unpowered, {emergency.Count} emergency");
        }

        static void Collect(string tag, List<Part> parts)
        {
            parts.Clear();
            foreach (Entity e in Scene.FindEntitiesWithTag(tag))
            {
                Part p = new() { Entity = e };
                p.Light = (Light?)e.GetComponent<PointLight>() ?? e.GetComponent<SpotLight>();
                p.Model = e.GetComponent<Model>();
                p.LightOn = p.Light?.Enabled ?? false;
                p.ModelShown = p.Model?.Visible ?? false;
                parts.Add(p);
            }
        }

        /// <summary>The breaker thrown: the base's lights out, the emergency lights on.</summary>
        public static void Cut()
        {
            if (!IsOn)
                return;
            IsOn = false;
            foreach (Part p in powered)
            {
                if (!p.Entity.Exists) continue;
                if (p.Light != null) p.Light.Enabled = false;
                if (p.Model != null) p.Model.Visible = false;
            }
            foreach (Part p in unpowered)
                if (p.Entity.Exists && p.Model != null) p.Model.Visible = true;
            foreach (Part p in emergency)
                if (p.Entity.Exists && p.Light != null) p.Light.Enabled = true;
        }

        /// <summary>The breaker thrown back: everything as it was at the start, but the lights shot out (MarkBroken).</summary>
        public static void Restore()
        {
            if (IsOn)
                return;
            IsOn = true;
            foreach (List<Part> parts in new[] { powered, unpowered, emergency })
                foreach (Part p in parts)
                {
                    if (!p.Entity.Exists || broken.Contains(p.Entity.Id)) continue;
                    if (p.Light != null) p.Light.Enabled = p.LightOn;
                    if (p.Model != null) p.Model.Visible = p.ModelShown;
                }
        }

        static readonly HashSet<ulong> broken = new();

        /// <summary>
        /// Phase 11.1: a light shot out (LightBreak): its entities stay as they are now (dark) when the breaker is thrown
        /// back. Forgotten at Begin (a new Play).
        /// </summary>
        public static void MarkBroken(params Entity?[] entities)
        {
            foreach (Entity? e in entities)
                if (e != null)
                    broken.Add(e.Id);
        }
    }
}
