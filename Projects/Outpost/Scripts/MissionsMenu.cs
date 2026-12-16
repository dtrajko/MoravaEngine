using System;
using Morava;

namespace Outpost
{
    /// <summary>
    /// The main menu's Missions screen (Phase 7.3): Play opens it. A card for each mission (MissionCard: The Outpost, Lights Out by
    /// night (Phase 10.2) and Training in the greybox) with its saved progress; a card's button starts its mission. The difficulty under them
    /// (saved at once, the same setting as in Settings: Difficulty) with its line, and Back (Pause too) to the menu.
    /// </summary>
    public class MissionsMenu : Entity
    {
        /// <summary>The screen (a UI Rect: hidden while the menu shows).</summary>
        public Entity? Panel;
        /// <summary>The cards, left to right (the first is selected when the screen opens).</summary>
        public Entity? FirstCard, SecondCard, ThirdCard;
        public Entity? DifficultyDropdown, DifficultyNote;
        public Entity? BackButton;

        public bool IsOpen { get; private set; }

        Action? closed;

        protected override void OnCreate()
        {
            foreach (MissionCard card in Cards())
            {
                MissionCard c = card;
                if (c.StartButton is UIButton start)
                    start.Clicked += () => Start(c);
            }
            if (Dropdown(DifficultyDropdown) is UIDropdown difficulty)
                difficulty.ValueChanged += v =>
                {
                    Difficulty.Set((GameDifficulty)Math.Clamp(v, 0, 2));
                    ShowDifficulty();
                };
            if (BackButton?.GetComponent<UIButton>() is UIButton back)
                back.Clicked += Back;
            Show(false);
        }

        /// <summary>Shows the screen with the progress as saved; onClosed when Back closes it.</summary>
        public void Open(Action? onClosed)
        {
            closed = onClosed;
            foreach (MissionCard card in Cards())
                card.Refresh();
            if (Dropdown(DifficultyDropdown) is UIDropdown difficulty)
                difficulty.Value = (int)Difficulty.Current; // (from code: no ValueChanged)
            ShowDifficulty();
            IsOpen = true;
            Show(true);
            (FirstCard as MissionCard)?.StartButton?.Select();
            Log.Info("Missions opened");
        }

        /// <summary>Back and Pause: to the menu (an open list closes first: it takes Pause itself).</summary>
        public void Back()
        {
            if (!IsOpen || Dropdown(DifficultyDropdown)?.IsOpen == true)
                return;
            IsOpen = false;
            Show(false);
            Log.Info("Missions closed");
            closed?.Invoke();
        }

        void Start(MissionCard card)
        {
            Log.Info($"Missions: start '{card.MissionId}' ({Difficulty.Current})");
            Scene.Load(card.MissionScene);
        }

        void ShowDifficulty()
        {
            if (DifficultyNote?.GetComponent<UIText>() is UIText note)
                note.Text = SettingsMenu.Describe(Difficulty.Current, false, Difficulty.Current);
        }

        System.Collections.Generic.IEnumerable<MissionCard> Cards()
        {
            if (FirstCard is MissionCard first) yield return first;
            if (SecondCard is MissionCard second) yield return second;
            if (ThirdCard is MissionCard third) yield return third;
        }

        void Show(bool shown)
        {
            if (Panel?.GetComponent<UIRect>() is UIRect rect && rect.Visible != shown)
                rect.Visible = shown;
        }

        static UIDropdown? Dropdown(Entity? entity) => entity?.GetComponent<UIDropdown>();
    }
}
