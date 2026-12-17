using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>What a player's bullet breaks (docs/games/Shooter_Plan.html, Phase 11.1: lights shot out).</summary>
    public interface IBreakable
    {
        bool IsBroken { get; }

        /// <summary>Struck at a point by a player's bullet.</summary>
        void Break(Vector3 point, Entity by);
    }

    /// <summary>
    /// A light that breaks (Phase 11.1), shared by a floodlight's head (BreakableLight) and a searchlight's pivot
    /// (Searchlight): its light flickers a moment and goes out, its lit model hidden and its unlit one shown (the
    /// breaker's pair: Power), sparks and the bulb's pop with glass falling, a noise the guards near hear. It stays out:
    /// Power.Restore leaves it dark.
    /// </summary>
    public sealed class LightBreak
    {
        /// <summary>Seconds the light flickers before it goes out; how far the glass is heard.</summary>
        public const float FlickerSeconds = 0.3f, NoiseRadius = 20.0f;

        public bool IsBroken { get; private set; }
        float flicker;
        Light? light;
        float intensity;

        /// <summary>The light's parts: its light, its lit model and its unlit one.</summary>
        public Entity? Light, Lit, Unlit;

        public void Break(Vector3 point, Entity by)
        {
            if (IsBroken)
                return;
            IsBroken = true;
            light = (Light?)Light?.GetComponent<SpotLight>() ?? Light?.GetComponent<PointLight>();
            intensity = light?.Intensity ?? 0.0f;
            flicker = light != null && light.Enabled ? FlickerSeconds : 0.0f;
            // (dark for good: the breaker thrown back leaves these as they are now)
            Power.MarkBroken(Light, Lit, Unlit);
            if (Lit?.GetComponent<Model>() is Model lit) lit.Visible = false;
            if (Unlit?.GetComponent<Model>() is Model unlit) unlit.Visible = true;
            if (flicker <= 0.0f && light != null) light.Enabled = false;
            WeaponEffects.Main?.BreakGlass(point);
            Noise.Make(point, NoiseRadius, by, NoiseKind.Impact);
            Log.Info($"A light shot out: {Lit?.Name}");
        }

        /// <summary>Called each frame by its owner: the flicker, then the light off.</summary>
        public void Update(float dt)
        {
            if (flicker <= 0.0f || light == null)
                return;
            flicker -= dt;
            if (flicker <= 0.0f)
            {
                light.Enabled = false;
                light.Intensity = intensity; // (as it was, should anything read it)
                return;
            }
            // (a dying bulb: bright and dim in quick turns, weaker towards the end)
            float left = flicker / FlickerSeconds;
            light.Intensity = intensity * left * (MathF.Sin(flicker * 90.0f) > 0.0f ? 1.0f : 0.15f);
        }
    }

    /// <summary>
    /// A floodlight's head that a bullet breaks (Phase 11.1): the level builder puts it on each pole's head with a box
    /// collider and its parts (Light, Lit: the head itself, Unlit: the head's unlit copy). A searchlight's pivot does the
    /// same in Searchlight.
    /// </summary>
    public class BreakableLight : Entity, IBreakable
    {
        public Entity? Light, Lit, Unlit;

        readonly LightBreak parts = new();

        public bool IsBroken => parts.IsBroken;

        protected override void OnCreate()
        {
            parts.Light = Light;
            parts.Lit = Lit;
            parts.Unlit = Unlit;
        }

        public void Break(Vector3 point, Entity by) => parts.Break(point, by);

        protected override void OnUpdate(float dt) => parts.Update(dt);
    }
}
