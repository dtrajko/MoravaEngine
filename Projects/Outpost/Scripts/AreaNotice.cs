using Morava;

namespace Outpost
{
    /// <summary>What an AreaNotice tells.</summary>
    public enum NoticeKind
    {
        /// <summary>A place's name and what it is ("MESS HALL", "Kitchen and dining"), as the player comes to it.</summary>
        Place,
        /// <summary>A way out of the mission's area (a path or road beyond its end): it says so at once.</summary>
        Exit,
        /// <summary>The forest's edge (the valley's invisible walls): it says so after the player has pushed on a while.</summary>
        Edge,
    }

    /// <summary>
    /// A notice on the HUD when the player enters this entity's trigger (a Collider with Is Trigger on; docs/games/
    /// Shooter_Plan.html, Phase 6.5, the user: "when I get in or close to an object, some message printing its name";
    /// "the path through the wood ... is not accessible"): its Title and the Line under it at the top of the screen for a
    /// few seconds (Hud.ShowNotice). Once per visit, after Delay seconds inside, and not again within Again seconds (an
    /// Edge's: not within Again of any Edge's, the forest's walls are many). The level builder makes the places' triggers
    /// round the buildings; the valley's script the exits' and the edges'.
    /// </summary>
    public class AreaNotice : Entity
    {
        public string Title = "";
        public string Line = "";
        public NoticeKind Kind = NoticeKind.Place;

        /// <summary>Seconds inside before it shows (an Edge's: pushing against the trees a moment).</summary>
        public float Delay;

        /// <summary>Seconds before the same notice may show again.</summary>
        public float Again = 12.0f;

        /// <summary>Shown so far (a test reads it).</summary>
        public int Shown { get; private set; }

        static float lastEdge = -1000.0f;

        Player? inside;
        int bodies;
        float insideFor, lastShown = -1000.0f;
        bool toldThisVisit;
        Hud? hud;

        protected override void OnCreate()
        {
            if (!HasComponent<Collider>())
                Log.Warn($"{Name}: no Collider (Is Trigger) for AreaNotice: it never shows");
        }

        protected override void OnTriggerEnter(Entity other)
        {
            if (other is not Player player)
                return;
            if (inside != player)
            {
                inside = player;
                insideFor = 0.0f;
                toldThisVisit = false;
            }
            bodies++;
        }

        protected override void OnTriggerExit(Entity other)
        {
            if (other != inside)
                return;
            if (--bodies <= 0)
            {
                bodies = 0;
                inside = null;
            }
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (inside == null || toldThisVisit || inside.IsDead)
                return;
            insideFor += dt;
            if (insideFor < Delay)
                return;
            toldThisVisit = true;
            float now = (float)Time.GameTime;
            if (now - lastShown < Again || (Kind == NoticeKind.Edge && now - lastEdge < Again))
                return;
            hud ??= Scene.FindEntityByName("HUD") as Hud;
            if (hud == null)
                return;
            lastShown = now;
            if (Kind == NoticeKind.Edge)
                lastEdge = now;
            hud.ShowNotice(Title, Line, Kind != NoticeKind.Place);
            Shown++;
        }
    }
}
