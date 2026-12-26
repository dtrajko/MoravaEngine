using System;
using System.Numerics;
using Morava;

namespace Sample
{
    /// <summary>
    /// The camera of the EyeAdaptation scene: walks by itself from the sun into the dark end of a tunnel, turns around,
    /// walks out again, and so on.
    /// </summary>
    public class TunnelWalk : Entity
    {
        /// <summary>Where it stands in the tunnel, and outside (z).</summary>
        public float Inside = -3.0f;
        public float Outside = -40.0f;

        /// <summary>Seconds for the way from one end to the other, for standing there, and for turning around.</summary>
        public float WalkSeconds = 7.0f;
        public float StandSeconds = 4.0f;
        public float TurnSeconds = 2.5f;

        float time;

        protected override void OnUpdate(float dt)
        {
            // One way: stand, walk, stand, turn around. First into the tunnel, then the same out of it
            float way = StandSeconds + WalkSeconds + StandSeconds + TurnSeconds;
            time = (time + dt) % (2.0f * way);
            bool inwards = time < way;
            float now = inwards ? time : time - way;

            float walked = Smooth((now - StandSeconds) / WalkSeconds);
            float turned = Smooth((now - StandSeconds - WalkSeconds - StandSeconds) / TurnSeconds);

            Vector3 place = Translation;
            place.Z = inwards ? Outside + (Inside - Outside) * walked : Inside + (Outside - Inside) * walked;
            Translation = place;
            EulerAngles = new Vector3(0.0f, (inwards ? 180.0f : 0.0f) + 180.0f * turned, 0.0f);
        }

        // From 0 to 1, slow at both ends
        static float Smooth(float t)
        {
            t = Math.Clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
    }
}
