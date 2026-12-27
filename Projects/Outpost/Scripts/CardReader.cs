using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A card reader beside a locked door (docs/games/Shooter_Plan.html, Phase 7.2.4: the server room's, the keycard from the
    /// barracks' duty office required): Use with the card (Key, a Pickup the player has taken) unlocks the door, its light
    /// turns green (Lit: the child with the green light's model) and the navmesh's paths go through; without it the reader
    /// buzzes and the HUD says what is needed. The door itself answers the same while it is locked (Door.Reader): using
    /// the door with the card unlocks and opens it. The door is found by its name (the level builder's, Door_Office_F0_1):
    /// a rebuilt level keeps it where the IDs may move.
    /// </summary>
    public class CardReader : Entity, IUsable
    {
        /// <summary>The door's entity name (the level builder's).</summary>
        public string DoorName = "";

        /// <summary>The keycard: a Pickup (Kind Item); taken, the player has it.</summary>
        public Entity? Key;

        /// <summary>The child with the green light's model, hidden while the door is locked.</summary>
        public Entity? Lit;

        public float Reach = 1.8f;

        /// <summary>The HUD's words: with the card, and without it.</summary>
        public string UseWord = "USE THE KEYCARD";
        public string NeededWord = "KEYCARD NEEDED";

        public string AcceptSound = "Assets/Audio/Card_Accept.wav";
        public string DeniedSound = "Assets/Audio/Card_Denied.wav";
        public float Volume = 0.6f;

        /// <summary>The door it unlocks (found on the first fixed step: the doors add themselves in their OnCreate).</summary>
        public Door? Door { get; private set; }

        /// <summary>The door is unlocked (by this reader, or it wasn't locked).</summary>
        public bool IsOpen => Door != null && !Door.Locked;

        /// <summary>The player has the card.</summary>
        public bool HasKey => key != null && key.Taken > 0;

        Pickup? key;
        Model? lit;
        bool found;

        protected override void OnCreate()
        {
            Audio.Preload(AcceptSound);
            Audio.Preload(DeniedSound);
            key = Key as Pickup;
            if (key == null)
                Log.Warn($"{Name}: its Key is no Pickup: the door can't be unlocked");
            lit = Lit?.GetComponent<Model>();
            ShowLit(false);
            Usables.Add(this);
        }

        protected override void OnFixedUpdate(float dt)
        {
            if (!found)
                Find();
            ShowLit(IsOpen);
        }

        void Find()
        {
            found = true;
            foreach (Door door in Door.All)
                if (door.Name == DoorName)
                {
                    Door = door;
                    door.Reader = this;
                    return;
                }
            Log.Warn($"{Name}: no door named '{DoorName}'");
        }

        void ShowLit(bool shown)
        {
            if (lit != null && lit.Visible != shown)
                lit.Visible = shown;
        }

        // --- IUsable

        public float UseReach => Reach;

        public Vector3 UsePoint(Vector3 eyes) => WorldPosition + new Vector3(0.0f, 0.08f, 0.0f);

        public string UseText => Door == null || IsOpen ? "" : HasKey ? UseWord : NeededWord;

        public bool CanUse => Door != null && !IsOpen && HasKey;

        public void Use(Player player) => TryUnlock(player);

        /// <summary>With the card: the door unlocked (true); without it the reader buzzes and the HUD says so (false).</summary>
        public bool TryUnlock(Player player)
        {
            if (Door == null || IsOpen)
                return IsOpen;
            if (!HasKey)
            {
                Audio.PlayOneShot(DeniedSound, WorldPosition, Volume);
                player.ShowMessage(NeededWord);
                Log.Info($"{Name}: no keycard");
                return false;
            }
            Door.SetLocked(false);
            ShowLit(true);
            Audio.PlayOneShot(AcceptSound, WorldPosition, Volume);
            Log.Info($"{Name}: {Door.Name} unlocked with the keycard");
            return true;
        }
    }
}
