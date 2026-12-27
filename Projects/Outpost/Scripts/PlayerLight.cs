using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    // Phase 10.2: seen by the light (by night)
    public partial class Player
    {
        /// <summary>
        /// Phase 10.2: a night scene (BaseNight's variant sets it): how lit the player is counts for the guards' sight
        /// (Guard.SightDistance from DarkSightDistance in the dark to its full distance lit) and the HUD shows it (the
        /// light meter). By day the player is always seen as lit.
        /// </summary>
        public bool ByNight;

        /// <summary>
        /// How lit the player is, 0 (dark) to 1 (lit): the light reaching their chest from the base's lights (the
        /// Powered and Emergency tags: the lamps, the floodlights, the searchlights) and the guards' flashlights, each
        /// with its falloff and cone as the renderer has them and a ray for what's in between, plus the moon's little
        /// outdoors; the player's own flashlight on shows them as almost lit. Always 1 by day.
        /// </summary>
        public float LightLevel { get; private set; } = 1.0f;

        /// <summary>The light meter's word: DARK, DIM or LIT (DimAt and LitAt of LightLevel).</summary>
        public string LightWord => LightLevel < DimAt ? "DARK" : LightLevel < LitAt ? "DIM" : "LIT";
        public const float DimAt = 0.3f, LitAt = 0.6f;

        /// <summary>The light arriving (as the renderer's: intensity over the distance squared) that is half lit.</summary>
        public float HalfLight = 0.6f;

        /// <summary>The moon's light outdoors, as that, and the level the player's own flashlight on gives at the least.</summary>
        public float MoonLight = 0.06f, OwnFlashlightLevel = 0.85f;

        /// <summary>Seconds between the measures (a few rays each).</summary>
        const float LightInterval = 0.1f;

        sealed class LitBy
        {
            public Entity Entity = null!;
            public Light Light = null!;
            public SpotLight? Spot;
        }

        readonly List<LitBy> lights = new();
        float lightClock = LightInterval, lightTarget = 1.0f;

        /// <summary>The light arriving at the player's chest just now (a test reads it).</summary>
        public float LightArriving { get; private set; }

        void StartLight()
        {
            if (!ByNight)
                return;
            foreach (string tag in new[] { "Powered", "Emergency" })
                foreach (Entity e in Scene.FindEntitiesWithTag(tag))
                {
                    SpotLight? spot = e.GetComponent<SpotLight>();
                    Light? light = (Light?)spot ?? e.GetComponent<PointLight>();
                    if (light != null)
                        lights.Add(new LitBy { Entity = e, Light = light, Spot = spot });
                }
            LightLevel = lightTarget = 0.0f;
        }

        void UpdateLight(float dt)
        {
            if (!ByNight)
                return;
            lightClock += dt;
            if (lightClock >= LightInterval)
            {
                lightClock = 0.0f;
                Vector3 chest = WorldPosition + new Vector3(0.0f, CurrentHeight * 0.68f, 0.0f);
                float arriving = LightArrivingAt(chest);
                LightArriving = arriving;
                lightTarget = arriving / (arriving + HalfLight);
                if (FlashlightOn)
                    lightTarget = MathF.Max(lightTarget, OwnFlashlightLevel);
            }
            // (eased: the meter doesn't jump at every measure; a light switched on shows within a quarter second)
            LightLevel += (lightTarget - LightLevel) * MathF.Min(1.0f, dt * 8.0f);
        }

        /// <summary>
        /// The light arriving at a point (as the renderer's: intensity over the distance squared): the base's lights, the
        /// guards' flashlights and the moon outdoors. The player's chest's is LightArriving; a test samples others.
        /// </summary>
        public float LightArrivingAt(Vector3 point)
        {
            float arriving = 0.0f;
            foreach (LitBy l in lights)
                if (l.Entity.Exists)
                    arriving += Arriving(l.Entity, l.Light, l.Spot, point);
            foreach (Guard g in Guard.All)
                if (!g.IsDead && g.FlashlightSpot is SpotLight spot && g.FlashlightEntity is Entity e)
                    arriving += Arriving(e, spot, spot, point);
            // The moon: outdoors (nothing overhead)
            if (!Physics.Raycast(point, Vector3.UnitY, 40.0f, out _, PhysicsLayers.Static))
                arriving += MoonLight;
            return arriving;
        }

        // The light arriving at a point from one light: the renderer's falloff (ShadeSurface.glslh: inverse square, windowed
        // to zero at the range) and cone (a spot's -Y), none if the level is in between
        static float Arriving(Entity entity, Light light, SpotLight? spot, Vector3 point)
        {
            if (!light.Enabled || light.Intensity <= 0.0f)
                return 0.0f;
            Vector3 from = entity.WorldPosition;
            Vector3 to = point - from;
            float distance = to.Length();
            float range = light.Range;
            if (distance >= range || distance < 0.01f)
                return 0.0f;
            float ratio = distance / range, ratio2 = ratio * ratio;
            float window = Math.Clamp(1.0f - ratio2 * ratio2, 0.0f, 1.0f);
            float light0 = light.Intensity * window * window / MathF.Max(distance * distance, 0.25f);
            if (spot != null)
            {
                Vector3 axis = -entity.Up;
                float cosine = Vector3.Dot(to / distance, axis);
                float cosOuter = MathF.Cos(spot.OuterAngle * MathF.PI / 180.0f), cosInner = MathF.Cos(spot.InnerAngle * MathF.PI / 180.0f);
                float softness = spot.Softness;
                if (softness > 0.0f)
                {
                    float r2 = Math.Clamp((1.0f - cosine) / MathF.Max(1.0f - cosOuter, 1e-6f), 0.0f, 1.0f);
                    float thinner = (1.0f - r2) / (1.0f + softness * softness * r2);
                    light0 *= thinner * thinner;
                }
                else
                {
                    float t = Math.Clamp((cosine - cosOuter) / MathF.Max(cosInner - cosOuter, 1e-4f), 0.0f, 1.0f);
                    light0 *= t * t * (3.0f - 2.0f * t);
                }
            }
            if (light0 < 0.01f)
                return 0.0f;
            // (from just off the light: its own lamp's model isn't in the way)
            Vector3 start = from + to / distance * 0.3f;
            if (Physics.Raycast(start, to / distance, distance - 0.6f, out _, PhysicsLayers.Static))
                return 0.0f;
            return light0;
        }
    }
}
