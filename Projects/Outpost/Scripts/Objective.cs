using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>How an objective is done.</summary>
    public enum ObjectiveKind
    {
        /// <summary>The player enters the objective's trigger (a Collider with Is Trigger on).</summary>
        Reach,
        /// <summary>The player takes Target (a Pickup).</summary>
        PickUp,
        /// <summary>A script calls Complete (Phase 7: switches, items, a named guard).</summary>
        Manual,
        /// <summary>
        /// Kept to the end (Phase 7.1): failed once the alarm is raised (Alarm.Count), done when the mission is (the
        /// Mission completes it); a failed one fails the mission (an optional one: the HUD says so, 7.1.1).
        /// </summary>
        NoAlarm,
    }

    /// <summary>
    /// One of the mission's objectives (docs/games/Shooter_Plan.html, Phase 3.2; Phase 7 adds the briefing, the mission's
    /// state in saves and the other kinds): its Title on the HUD, how it is done (Kind), whether it is Optional, and its
    /// place in the list (Order). The HUD lists the ones not done at the top right and all of them while Objectives (Tab)
    /// is held; done, it says so. Done stays done when the player dies and starts again.
    ///
    /// Phase 7.1: Final (the exit: done only after every other required one, the mission complete with it), NoAlarm (kept
    /// to the end, failed by the alarm), MinDifficulty (only on that difficulty and harder: on an easier one it isn't
    /// there). Waiting (a Final one before the rest) shows dimmed, without its mark on the map.
    /// </summary>
    public class Objective : Entity
    {
        public string Title = "Objective";

        /// <summary>Its name on the maps' next-goal label (Phase 7.2.1: "DOCUMENTS"); empty: its title, capitals.</summary>
        public string Label = "";
        public string ShortName => Label.Length > 0 ? Label : Title.ToUpperInvariant();
        public ObjectiveKind Kind = ObjectiveKind.Reach;

        /// <summary>The pickup to take (PickUp).</summary>
        public Entity? Target;

        public bool Optional;

        /// <summary>Its place in the list (lower first; the same: by name).</summary>
        public int Order;

        /// <summary>The last one (the exit): done only after every other required one; with it the mission is complete.</summary>
        public bool Final;

        /// <summary>The easiest difficulty it is there on (a harder one's objective isn't there on an easier one).</summary>
        public GameDifficulty MinDifficulty = GameDifficulty.Easy;

        public bool IsComplete { get; private set; }

        /// <summary>Can't be done any more (NoAlarm: the alarm was raised).</summary>
        public bool IsFailed => !IsComplete && Kind == ObjectiveKind.NoAlarm && Alarm.Count > 0;

        /// <summary>A Final one before the rest is done: dimmed, no mark on the map, its trigger waits.</summary>
        public bool IsWaiting => Final && !IsComplete && !Objectives.OthersComplete(this);

        /// <summary>Has a place to go to (the map's mark): not one kept to the end.</summary>
        public bool HasPlace => Kind != ObjectiveKind.NoAlarm;

        Pickup? pickup;
        Player? inside; // (Reach: in its trigger, a Final one waiting for the rest)
        int insideCount; // (Phase 7.2: in how many of its triggers, its own and its areas')
        readonly List<ObjectiveArea> areas = new();

        /// <summary>
        /// Where to go (the map's marks): its areas' places (Phase 7.2: an exit by either of two ways), else its pickup's or
        /// its own.
        /// </summary>
        public IEnumerable<Vector3> Places
        {
            get
            {
                areas.RemoveAll(a => !a.IsAlive);
                if (areas.Count == 0)
                    yield return (Target ?? this).WorldPosition;
                foreach (ObjectiveArea a in areas)
                    yield return a.WorldPosition;
            }
        }

        internal void AddArea(ObjectiveArea area)
        {
            if (!areas.Contains(area))
                areas.Add(area);
        }

        protected override void OnCreate()
        {
            if (Difficulty.Current < MinDifficulty)
            {
                Log.Info($"{Name}: not on {Difficulty.Current} (from {MinDifficulty})");
                return;
            }
            pickup = Target as Pickup;
            if (Kind == ObjectiveKind.PickUp && pickup == null)
                Log.Warn($"{Name}: Kind PickUp without a Pickup as Target: it can't be done");
            if (Kind == ObjectiveKind.Reach && !HasComponent<Collider>())
                Log.Warn($"{Name}: Kind Reach without a Collider (Is Trigger): it can't be done");
            Objectives.Add(this);
        }

        protected override void OnTriggerEnter(Entity other) => Entered(other);
        protected override void OnTriggerExit(Entity other) => Left(other);

        /// <summary>The player in one of its triggers (its own, or an ObjectiveArea's).</summary>
        internal void Entered(Entity other)
        {
            if (Kind == ObjectiveKind.Reach && other is Player player && Objectives.Contains(this))
            {
                inside = player;
                insideCount++;
                if (IsWaiting && !IsComplete && !player.IsDead)
                    player.ShowMessage(Objectives.Current is Objective first ? first.Title.ToUpperInvariant() + " FIRST" : "NOT YET");
            }
        }

        internal void Left(Entity other)
        {
            if (other == inside && --insideCount <= 0)
            {
                insideCount = 0;
                inside = null;
            }
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (IsComplete || !Objectives.Contains(this))
                return;
            if (Kind == ObjectiveKind.PickUp && pickup != null && pickup.Taken > 0)
                Complete();
            else if (Kind == ObjectiveKind.Reach && inside != null && inside.Exists && !inside.IsDead && !IsWaiting)
                Complete();
        }

        /// <summary>Done (once: later calls do nothing; nor while a Final one waits, nor a failed one).</summary>
        public void Complete()
        {
            if (IsComplete || IsWaiting || IsFailed || !Objectives.Contains(this))
                return;
            IsComplete = true;
            Log.Info($"{Name}: objective complete: {Title}");
            Objectives.OnCompleted(this);
        }
    }

    /// <summary>
    /// The scene's objectives in their order, and the last one done (the HUD's banner). Read by polling, no events: the
    /// scripts' statics may outlive a Play in the editor, and a handler kept from it would call into a gone HUD.
    /// </summary>
    public static class Objectives
    {
        static readonly List<Objective> list = new();

        /// <summary>In their order (Order, then name).</summary>
        public static IReadOnlyList<Objective> All
        {
            get
            {
                list.RemoveAll(o => !o.IsAlive); // (the last Play's)
                return list;
            }
        }

        /// <summary>Objectives done so far (counting on: compare with the count seen before), and the last one.</summary>
        public static int Completions { get; private set; }
        public static Objective? LastCompleted { get; private set; }

        /// <summary>Every objective that isn't optional is done (and there is one).</summary>
        public static bool AllRequiredComplete
        {
            get
            {
                bool any = false;
                foreach (Objective o in All)
                {
                    if (o.Optional)
                        continue;
                    any = true;
                    if (!o.IsComplete)
                        return false;
                }
                return any;
            }
        }

        /// <summary>
        /// Every required one but this one (and those kept to the end, NoAlarm, done with the mission) is done: a Final
        /// one can be done.
        /// </summary>
        public static bool OthersComplete(Objective final)
        {
            foreach (Objective o in All)
                if (o != final && !o.Optional && !o.IsComplete && o.Kind != ObjectiveKind.NoAlarm)
                    return false;
            return true;
        }

        /// <summary>The first required one to do now (not done, not waiting, with a place to go): the HUD's and the map's.</summary>
        public static Objective? Current
        {
            get
            {
                foreach (Objective o in All)
                    if (!o.Optional && !o.IsComplete && !o.IsWaiting && o.HasPlace)
                        return o;
                return null;
            }
        }

        /// <summary>One of this Play's objectives (one not there on this difficulty isn't).</summary>
        public static bool Contains(Objective objective) => list.Contains(objective);

        internal static void Add(Objective objective)
        {
            list.RemoveAll(o => !o.IsAlive); // (the last Play's, if the scripts outlived it)
            if (list.Contains(objective))
                return;
            list.Add(objective);
            list.Sort((a, b) => a.Order != b.Order ? a.Order.CompareTo(b.Order) : string.CompareOrdinal(a.Name, b.Name));
        }

        internal static void OnCompleted(Objective objective)
        {
            Completions++;
            LastCompleted = objective;
        }
    }
    /// <summary>
    /// One more place an objective (Objective) is done at (Phase 7.2: the exit, by the fence's cut
    /// or the east gate): a Collider with Is Trigger on; the player in it counts as in the objective's.
    /// </summary>
    public class ObjectiveArea : Entity
    {
        public Entity? Objective;

        Objective? objective;

        protected override void OnCreate()
        {
            objective = Objective as Objective;
            if (objective == null)
                Log.Warn($"{Name}: ObjectiveArea without an Objective");
            else
                objective.AddArea(this);
            if (!HasComponent<Collider>())
                Log.Warn($"{Name}: no Collider (Is Trigger) for ObjectiveArea");
        }

        protected override void OnTriggerEnter(Entity other) => objective?.Entered(other);
        protected override void OnTriggerExit(Entity other) => objective?.Left(other);
    }
}
