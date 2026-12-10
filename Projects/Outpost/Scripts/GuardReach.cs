using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A guard's section and how far it goes (docs/games/Shooter_Plan.html, Phase 7.2.2; GuardSection.cs). Its brain's
    /// places (where it chases, searches, investigates, takes cover) are kept in its reach: a place beyond it is moved to
    /// the nearest point of its reach (it holds there, at the edge, and fights or looks from it). The alarm sends the
    /// guards of the section it is raised in, and the two nearest of each neighboring section; the others stay in their
    /// sections, on the alert. The lifts (the user's screenshots, 2026-12-04: a dozen guards at a tower's lift, some on
    /// its platform, nobody riding): one guard at a time takes a lift in a search or a fight (the others search the
    /// ground near), the lift's riders board one a trip, the others wait beside its entry, and a guard that waited too
    /// long gives the lift up for a while.
    /// </summary>
    public partial class Guard
    {
        /// <summary>
        /// Its section's name (GuardSection.Title: "Headquarters"); "" the one it starts in. In a scene without sections
        /// it goes anywhere.
        /// </summary>
        public string Section = "";

        /// <summary>Its section (null: the scene has none, or it started outside them all).</summary>
        public GuardSection? Home
        {
            get
            {
                ResolveReach();
                return home;
            }
        }

        /// <summary>Of the neighboring sections, how many of each come when the alarm is raised in a section.</summary>
        public const int AlarmHelpers = 2;

        /// <summary>Seconds a search or a fight waits at a lift's step before giving the lift up (the patrol: LiftPatience).</summary>
        public float BrainLiftPatience = 20.0f;

        /// <summary>Seconds a lift given up stays given up.</summary>
        public float LiftAvoidSeconds = 30.0f;

        GuardSection? home;
        List<Area2>? reach;
        bool reachResolved;

        Lift? avoidedLift;
        double avoidUntil;

        void ResolveReach()
        {
            if (reachResolved)
                return;
            if (GuardSection.All.Count == 0)
                return; // (the sections may be created after this guard: asked again later)
            reachResolved = true;
            home = Section.Length > 0 ? GuardSection.Find(Section) : GuardSection.At(WorldPosition);
            if (Section.Length > 0 && home == null)
                Log.Warn($"{Name}: no section \"{Section}\": it goes anywhere");
            if (home == null)
                return;
            reach = home.Reach();
            // Its route's points beyond its reach: a wrong section, or a route through others
            if (route != null)
                for (int i = 0; i < route.Count; i++)
                    if (!InReach(route.GetPoint(i)))
                        Log.Warn($"{Name}: its route's point {i} is out of its section's reach ({home.Title})");
        }

        /// <summary>A place it may go to (its reach; anywhere without a section).</summary>
        public bool InReach(Vector3 place)
        {
            ResolveReach();
            if (reach == null)
                return true;
            foreach (Area2 r in reach)
                if (r.Contains(place.X, place.Z, 0.05f))
                    return true;
            return false;
        }

        /// <summary>
        /// The place, or the point of its reach nearest to it (a meter in from the reach's sides), on the navmesh on the
        /// place's floor if it can (else its own floor's). held: the place was beyond its reach.
        /// </summary>
        Vector3 ClampToReach(Vector3 place, out bool held)
        {
            held = false;
            if (InReach(place) || reach == null)
                return place;
            held = true;
            Vector2 best = new(WorldPosition.X, WorldPosition.Z);
            float bestDistance = float.MaxValue;
            foreach (Area2 r in reach)
            {
                Vector2 p = r.Nearest(place.X, place.Z, 1.0f);
                float d = Vector2.Distance(p, new Vector2(place.X, place.Z));
                if (d < bestDistance)
                {
                    bestDistance = d;
                    best = p;
                }
            }
            foreach (float y in new[] { place.Y, FeetPosition.Y })
                if (Navigation.NearestPoint(new Vector3(best.X, y, best.Y), 3.0f, out Vector3 onMesh) && InReach(onMesh))
                    return onMesh;
            return FeetPosition; // (nothing near on the navmesh: where it is)
        }

        /// <summary>
        /// Who searches where the alarm was raised (Alarm.Raise): the guards of that section (the nearest section's, outside
        /// them all), and the AlarmHelpers nearest of each neighboring section. Without sections: everyone.
        /// </summary>
        public static HashSet<ulong> AlarmResponders(Vector3 place)
        {
            HashSet<ulong> responders = new();
            GuardSection? at = GuardSection.At(place) ?? NearestSection(place);
            foreach (Guard g in All)
                if (!g.IsDead && (at == null || g.Home == null || ReferenceEquals(g.Home, at)))
                    responders.Add(g.Id);
            if (at == null)
                return responders;
            foreach (GuardSection neighbor in at.Neighbors())
            {
                List<Guard> theirs = new();
                foreach (Guard g in All)
                    if (!g.IsDead && g.Senses && ReferenceEquals(g.Home, neighbor))
                        theirs.Add(g);
                theirs.Sort((a, b) => Vector3.Distance(a.WorldPosition, place).CompareTo(Vector3.Distance(b.WorldPosition, place)));
                for (int i = 0; i < theirs.Count && i < AlarmHelpers; i++)
                    responders.Add(theirs[i].Id);
            }
            return responders;
        }

        static GuardSection? NearestSection(Vector3 place)
        {
            GuardSection? best = null;
            float bestDistance = float.MaxValue;
            foreach (GuardSection s in GuardSection.All)
            {
                Vector2 p = s.Rect.Nearest(place.X, place.Z);
                float d = Vector2.Distance(p, new Vector2(place.X, place.Z));
                if (d < bestDistance)
                {
                    bestDistance = d;
                    best = s;
                }
            }
            return best;
        }

        // ------------------------------------------------------------------------------------------------- the lifts

        /// <summary>The guards taking a lift now (to it, waiting, on it), this one left out.</summary>
        int OthersAtLift(Lift l)
        {
            int count = 0;
            foreach (Guard g in All)
                if (!ReferenceEquals(g, this) && !g.IsDead && g.State == GuardState.Lift && ReferenceEquals(g.lift, l))
                    count++;
            return count;
        }

        /// <summary>Another guard getting on or riding the lift now: this one waits for the next trip.</summary>
        bool LiftTaken(Lift l)
        {
            foreach (Guard g in All)
                if (!ReferenceEquals(g, this) && !g.IsDead && g.State == GuardState.Lift && ReferenceEquals(g.lift, l) &&
                    g.liftStep is LiftStep.Boarding or LiftStep.Riding or LiftStep.Leaving)
                    return true;
            return false;
        }

        /// <summary>Given up on that lift a while ago (it waited too long): not again for LiftAvoidSeconds.</summary>
        bool Avoids(Lift l) => ReferenceEquals(avoidedLift, l) && Time.GameTime < avoidUntil;

        void GiveUpLift(Lift l)
        {
            avoidedLift = l;
            avoidUntil = Time.GameTime + LiftAvoidSeconds;
        }

        /// <summary>
        /// Instead of a lift (another guard takes it, or it gave the lift up): a spot near the place's X and Z on its own
        /// floor, reached without a lift, in its reach; else where it stands.
        /// </summary>
        Vector3 GroundInstead(Vector3 place)
        {
            Vector3 feet = FeetPosition;
            Vector3 under = new(place.X, feet.Y, place.Z);
            for (int i = 0; i < 8; i++)
            {
                Vector3 spot;
                if (i == 0)
                {
                    if (!Navigation.NearestPoint(under, 4.0f, out spot))
                        continue;
                }
                else if (!Navigation.RandomPointAround(under, 6.0f + i, out spot))
                    continue;
                if (MathF.Abs(spot.Y - feet.Y) > 1.5f || !InReach(spot) || LiftOnWay(feet, spot, out _, out _) != null)
                    continue;
                return spot;
            }
            return feet;
        }

        /// <summary>
        /// Where it waits for a lift at an end: beside the entry, each waiting guard its own spot (1.2 m to one side, the
        /// next to the other, then 2.4 m...), not one on another's feet, and the way straight out of the lift (where its
        /// riders step off: WaitingSpot) left free.
        /// </summary>
        Vector3 QueueSpot(Lift l, int level)
        {
            Vector3 spot = WaitingSpot(l, level);
            int place = 0;
            foreach (Guard g in All)
            {
                if (ReferenceEquals(g, this))
                    break;
                if (!g.IsDead && g.State == GuardState.Lift && ReferenceEquals(g.lift, l) && g.liftFrom == level)
                    place++;
            }
            Vector3 right = Vector3.Normalize(Vector3.TransformNormal(Vector3.UnitX, l.WorldTransform));
            float side = (place / 2 + 1) * 1.2f * (place % 2 == 0 ? 1.0f : -1.0f);
            Vector3 aside = spot + right * side;
            return Navigation.NearestPoint(aside, 1.0f, out Vector3 onMesh) && MathF.Abs(onMesh.Y - spot.Y) < 0.6f ? onMesh : spot;
        }

        // ------------------------------------------------------------------------------------------------- the generator

        /// <summary>
        /// Something to check at a place (Phase 7.2.2: the generator stopped): the nearest few guards that aren't busy and
        /// have it in their reach walk over to see, look round there, and go back.
        /// </summary>
        public static int SendToCheck(Vector3 place, int count)
        {
            List<Guard> free = new();
            foreach (Guard g in All)
                if (!g.IsDead && g.Senses && !g.InBrain && g.State != GuardState.Lift && g.InReach(place))
                    free.Add(g);
            free.Sort((a, b) => Vector3.Distance(a.WorldPosition, place).CompareTo(Vector3.Distance(b.WorldPosition, place)));
            int sent = 0;
            for (int i = 0; i < free.Count && sent < count; i++)
            {
                Guard g = free[i];
                g.OnDuty = true;
                g.Suspicion = MathF.Max(g.Suspicion, g.InvestigateAt + 0.05f);
                g.Clue(place);
                g.lookOnly = false;
                g.EnterInvestigate();
                Log.Info($"{g.Name}: goes to check ({place.X:0.0}, {place.Y:0.0}, {place.Z:0.0})");
                sent++;
            }
            return sent;
        }

        /// <summary>The debug views' part: its reach's outline (faint) when it is out of its patrol.</summary>
        void DrawReach()
        {
            if (reach == null || !InAlert)
                return;
            Vector4 color = new(0.95f, 0.75f, 0.2f, 0.3f);
            float y = WorldPosition.Y + 0.1f;
            foreach (Area2 r in reach)
            {
                Vector3 a = new(r.MinX, y, r.MinZ), b = new(r.MaxX, y, r.MinZ), c = new(r.MaxX, y, r.MaxZ), d = new(r.MinX, y, r.MaxZ);
                Debug.DrawLine(a, b, color, 1.0f);
                Debug.DrawLine(b, c, color, 1.0f);
                Debug.DrawLine(c, d, color, 1.0f);
                Debug.DrawLine(d, a, color, 1.0f);
            }
        }
    }
}
