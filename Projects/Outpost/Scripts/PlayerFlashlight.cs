using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    // Phase 10.2: the player's flashlight by night
    public partial class Player
    {
        /// <summary>
        /// Phase 10.2, by night (BaseNight's variant sets it; none by day): the player's flashlight (Flashlight.mprefab, the
        /// guards' spot light), made at the start, off. The Flashlight action (F, the gamepad's D-pad right) turns it on and
        /// off; it shines where the player looks, from beside the eyes. Off when the player dies.
        /// </summary>
        public Prefab? Flashlight;

        /// <summary>The player has a flashlight (the scene gave it one), and it is on.</summary>
        public bool HasFlashlight => flashlight != null;
        public bool FlashlightOn => flashlight?.Enabled ?? false;

        /// <summary>
        /// Where the light is from the eyes: right, up, forward (meters, along the look). On the left, as on a helmet: away from
        /// the gun, which the wide beam would light from a hand's breadth.
        /// </summary>
        static readonly Vector3 FlashlightOffset = new(-0.2f, 0.0f, 0.2f);

        /// <summary>
        /// The own beam, softer than the guards' (the prefab's, a circle with an edge): one curve, bright in the middle and
        /// thinner all the way out (SpotLight.Softness), nothing from FlashlightAngle on (degrees from the middle).
        /// FlashlightPower: how bright the middle is. FlashlightNear: what is closer than this (meters) isn't overexposed
        /// (SpotLight.NearDistance); farther away it changes nothing.
        /// </summary>
        public float FlashlightAngle = 37.0f, FlashlightSoftness = 2.6f, FlashlightPower = 110.0f, FlashlightNear = 4.5f;

        const string FlashlightSound = "Assets/Audio/Rifle_FireMode.wav"; // (a small click)

        Entity? flashlightEntity;
        SpotLight? flashlight;

        void StartFlashlight()
        {
            if (Flashlight == null)
                return;
            Audio.Preload(FlashlightSound);
            flashlightEntity = Scene.Instantiate(Flashlight, WorldPosition);
            flashlight = flashlightEntity.GetComponent<SpotLight>();
            if (flashlight == null)
                Log.Warn($"{Name}: its Flashlight has no Spot Light");
            else
            {
                flashlight.Enabled = false;
                // Without shadows: it shines from beside the eyes, so a wall that would stop it hides what is behind it too,
                // while the own hands and gun would block half the beam. The shadow maps are few: the guards' lights get them
                flashlight.CastShadows = false;
                flashlight.OuterAngle = FlashlightAngle;
                flashlight.Softness = FlashlightSoftness;
                flashlight.NearDistance = FlashlightNear;
                flashlight.Intensity = FlashlightPower;
            }
        }

        /// <summary>The flashlight on or off (the Flashlight action; a test calls it). Nothing without one, or dead.</summary>
        public void SetFlashlight(bool on)
        {
            if (flashlight == null || flashlight.Enabled == on || (on && IsDead))
                return;
            flashlight.Enabled = on;
            Audio.PlayOneShot(FlashlightSound, WorldPosition, 0.35f);
        }

        // Each frame, once the eyes and the look are known
        void PlaceFlashlight(Vector3 eyes, float yaw, float pitch)
        {
            if (flashlightEntity == null || flashlight == null || !flashlight.Enabled)
                return;
            Vector3 look = PlayerWeapon.LookDirection(yaw, pitch);
            Vector3 right = Vector3.Normalize(Vector3.Cross(look, Vector3.UnitY));
            Vector3 up = Vector3.Cross(right, look);
            flashlightEntity.Translation = eyes + right * FlashlightOffset.X + up * FlashlightOffset.Y + look * FlashlightOffset.Z;
            flashlightEntity.Rotation = FromDown(look);
        }

        // The rotation that turns -Y (a spot light's beam) onto a direction (a unit vector)
        static Quaternion FromDown(Vector3 to)
        {
            Vector3 from = -Vector3.UnitY;
            float dot = Vector3.Dot(from, to);
            if (dot < -0.9999f)
                return Quaternion.CreateFromAxisAngle(Vector3.UnitX, MathF.PI);
            return Quaternion.Normalize(new Quaternion(Vector3.Cross(from, to), 1.0f + dot));
        }
    }
}
