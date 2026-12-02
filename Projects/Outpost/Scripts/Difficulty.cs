using System;
using Morava;

namespace Outpost
{
    /// <summary>The game's difficulties (Phase 5.4), chosen in the main menu after Play.</summary>
    public enum GameDifficulty
    {
        Easy,
        Normal,
        Hard,
    }

    /// <summary>
    /// The difficulty (Phase 5.4, the plan's "Difficulty changes the guards' accuracy, reaction time, damage and numbers"):
    /// chosen in the main menu after Play, kept in the game's settings (the key Difficulty: Normal at first), read by the
    /// guards when they aim, react, hit and see (a change counts at once), and at a level's start by each guard's
    /// MinDifficulty (a guard only on the harder ones isn't there on an easier one). The objectives that change with it come
    /// with the mission (Phase 7).
    /// </summary>
    public static class Difficulty
    {
        public const string Key = "Difficulty";

        public static GameDifficulty Current { get; private set; } = GameDifficulty.Normal;

        /// <summary>The guards' aim spread times this (Easy wider, Hard tighter).</summary>
        public static float AimSpreadScale => Pick(1.6f, 1.0f, 0.7f);

        /// <summary>The guards' reaction (spotting the player to the first shot) times this.</summary>
        public static float ReactionScale => Pick(1.5f, 1.0f, 0.65f);

        /// <summary>The guards' hits on the player times this.</summary>
        public static float DamageScale => Pick(0.6f, 1.0f, 1.5f);

        /// <summary>How fast a guard grows sure of what it sees, times this.</summary>
        public static float SightScale => Pick(0.75f, 1.0f, 1.3f);

        static float Pick(float easy, float normal, float hard) =>
            Current switch { GameDifficulty.Easy => easy, GameDifficulty.Hard => hard, _ => normal };

        /// <summary>The saved choice (GameOptions.ApplyAtStart, once per run).</summary>
        public static void Load()
        {
            int saved = Settings.GetInt(Key, (int)GameDifficulty.Normal);
            Current = Enum.IsDefined(typeof(GameDifficulty), saved) ? (GameDifficulty)saved : GameDifficulty.Normal;
        }

        /// <summary>Chooses (and saves) the difficulty.</summary>
        public static void Set(GameDifficulty difficulty)
        {
            Current = difficulty;
            Settings.SetInt(Key, (int)difficulty);
            Settings.Save();
            Log.Info($"Difficulty: {difficulty}");
        }
    }
}
