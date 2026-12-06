using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The outpost's alarm (docs/games/Shooter_Plan.html, Phase 5.3): raised by a guard on its radio (after fighting the
    /// player a few seconds, or finding a body: killed before it calls, no alarm), it sends the guards of the place's
    /// section and the two nearest of each neighboring one to search the place (each its own spot round it; Phase 7.2.2,
    /// the user: not the whole base at one place; GuardSection), puts the quiet ones (off duty) on duty, and makes them all
    /// quicker to see the player (Guard.AlarmSightScale) until it is over. The siren (this entity's AudioSource, looped) sounds for
    /// SirenSeconds; the HUD shows ALARM while it is raised. One a scene: the entity with this script.
    /// </summary>
    public class Alarm : Entity
    {
        /// <summary>Seconds the siren sounds, and seconds the guards stay alarmed.</summary>
        public float SirenSeconds = 30.0f, AlarmSeconds = 120.0f;

        static Alarm? main;
        static double raisedAt = -1.0;

        AudioSource? siren;

        /// <summary>Raised and not over yet.</summary>
        public static bool IsRaised => raisedAt >= 0.0 && main != null && main.IsAlive && Time.GameTime - raisedAt < main.AlarmSeconds;

        /// <summary>The siren sounds (the first SirenSeconds of the alarm).</summary>
        public static bool SirenOn => IsRaised && Time.GameTime - raisedAt < main!.SirenSeconds;

        /// <summary>Where it was raised for (the raiser's last sight of the player, the body), and by whom.</summary>
        public static Vector3 Place { get; private set; }
        public static Entity? RaisedBy { get; private set; }

        /// <summary>Why it was raised ("Guard Yard found Guard Roof dead"; Phase 7.1.1: the Mission Failed screen).</summary>
        public static string Why { get; private set; } = "";

        /// <summary>Times raised in this scene (a test reads it).</summary>
        public static int Count { get; private set; }

        protected override void OnCreate()
        {
            main = this;
            raisedAt = -1.0;
            RaisedBy = null;
            Why = "";
            Count = 0;
            siren = GetComponent<AudioSource>();
        }

        protected override void OnUpdate(float dt)
        {
            if (siren != null && !SirenOn && siren.IsPlaying)
                siren.Stop();
        }

        /// <summary>
        /// Raises it (again: the place moves, its time starts again): the guards search the place. False: the scene has no
        /// alarm.
        /// </summary>
        public static bool Raise(Vector3 place, Entity? by, string why = "")
        {
            if (main == null || !main.IsAlive)
                return false;
            raisedAt = Time.GameTime;
            Place = place;
            RaisedBy = by;
            Why = why;
            Count++;
            Log.Info($"Alarm: raised by {by?.Name ?? "-"} at ({place.X:0.0}, {place.Y:0.0}, {place.Z:0.0}){(why.Length > 0 ? ": " + why : "")}");
            if (main.siren != null && !main.siren.IsPlaying)
                main.siren.Play();
            HashSet<ulong> responders = Guard.AlarmResponders(place);
            foreach (Guard g in Guard.All)
                g.OnAlarm(place, responders.Contains(g.Id));
            return true;
        }

        /// <summary>Over at once, the siren stopped (a mission's reset, the test player's sections).</summary>
        public static void Reset()
        {
            raisedAt = -1.0;
            RaisedBy = null;
            if (main != null && main.IsAlive && main.siren != null && main.siren.IsPlaying)
                main.siren.Stop();
        }
    }
}
