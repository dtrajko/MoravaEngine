using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    // Phase 10.2: a guard's flashlight by night
    public partial class Guard
    {
        /// <summary>
        /// Phase 10.2, by night (BaseNight's variant sets it): the flashlight (Flashlight.mprefab: a spot light that
        /// casts shadows, so it doesn't shine through walls), made at the start and kept at its gun's muzzle, along the barrel. On once the base's power is cut
        /// (Power.IsOn false), and always while the guard investigates, searches or fights; off when it dies. None by day.
        /// </summary>
        public Prefab? Flashlight;

        /// <summary>Its flashlight is on (a test reads it).</summary>
        public bool FlashlightOn => flashlight?.Enabled ?? false;

        /// <summary>Its flashlight's entity and spot light (the player's light level counts them), null without one.</summary>
        public Entity? FlashlightEntity => flashlightEntity;
        public SpotLight? FlashlightSpot => flashlight;

        Entity? flashlightEntity;
        SpotLight? flashlight;

        void StartFlashlight()
        {
            if (Flashlight == null)
                return;
            flashlightEntity = Scene.Instantiate(Flashlight, MuzzlePosition);
            flashlight = flashlightEntity.GetComponent<SpotLight>();
            if (flashlight == null)
                Log.Warn($"{Name}: its Flashlight has no Spot Light");
        }

        void UpdateFlashlight()
        {
            if (flashlight == null || flashlightEntity == null)
                return;
            bool on = !IsDead && (!Power.IsOn || State == GuardState.Investigate || State == GuardState.Search ||
                                  State == GuardState.Combat);
            if (on != flashlight.Enabled)
                flashlight.Enabled = on;
            if (!on)
                return;
            // At the muzzle, along the barrel (the guns' +X), its beam (a spot light's -Y) turned onto it
            Entity? held = Weapon == GuardWeapon.Rifle ? BodyRifle : BodyPistol;
            Vector3 along = held != null ? Vector3.TransformNormal(Vector3.UnitX, held.WorldTransform) : Forward;
            if (along.LengthSquared() < 1e-8f)
                along = Forward;
            along = Vector3.Normalize(along);
            flashlightEntity.Translation = MuzzlePosition + along * 0.05f;
            flashlightEntity.Rotation = FromDown(along);
        }

        // The rotation that turns -Y onto a direction (a unit vector)
        static Quaternion FromDown(Vector3 to)
        {
            Vector3 from = -Vector3.UnitY;
            float dot = Vector3.Dot(from, to);
            if (dot < -0.9999f)
                return Quaternion.CreateFromAxisAngle(Vector3.UnitX, MathF.PI);
            Vector3 axis = Vector3.Cross(from, to);
            return Quaternion.Normalize(new Quaternion(axis, 1.0f + dot));
        }
    }
}
