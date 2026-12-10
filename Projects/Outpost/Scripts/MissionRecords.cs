using System;
using System.Collections.Generic;
using System.IO;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A finished mission's rating (Phase 7.3): a title, the most common kind in games, from the end screen's numbers. Points
    /// out of 100: the alarm 40 (none; raised once 20), the guards left alive 25, the accuracy 15 (no shots: all of it), the
    /// time 20 (up to the mission's par; none at 2.5 times it); Easy takes 10 off, Hard adds 10. Ghost: 90 and up with no
    /// alarm and no guard killed; Professional 75, Specialist 50, Soldier 30, Rookie below. A failed mission has none.
    /// </summary>
    public static class Rating
    {
        public const int None = -1, Rookie = 0, Soldier = 1, Specialist = 2, Professional = 3, Ghost = 4;

        static readonly string[] titles = { "Rookie", "Soldier", "Specialist", "Professional", "Ghost" };

        public static string Title(int rank) => rank >= 0 && rank < titles.Length ? titles[rank] : "-";

        public static float Points(float seconds, float parSeconds, int alarms, int killed, int guards, int hit, int fired, GameDifficulty difficulty)
        {
            float points = alarms == 0 ? 40.0f : alarms == 1 ? 20.0f : 0.0f;
            points += guards > 0 ? 25.0f * (1.0f - (float)killed / guards) : 25.0f;
            points += fired > 0 ? 15.0f * Math.Clamp((float)hit / fired, 0.0f, 1.0f) : 15.0f;
            float par = MathF.Max(parSeconds, 1.0f);
            points += 20.0f * Math.Clamp((2.5f * par - seconds) / (1.5f * par), 0.0f, 1.0f);
            points += difficulty switch { GameDifficulty.Easy => -10.0f, GameDifficulty.Hard => 10.0f, _ => 0.0f };
            return points;
        }

        public static int Rank(float points, int alarms, int killed)
        {
            if (points >= 90.0f && alarms == 0 && killed == 0)
                return Ghost;
            return points >= 75.0f ? Professional : points >= 50.0f ? Specialist : points >= 30.0f ? Soldier : Rookie;
        }
    }

    /// <summary>
    /// A mission's progress, kept between the game's runs (Phase 7.3, in SaveData): the times it was started and completed,
    /// and for each difficulty whether it was completed, the best time and the best rating. A mission's key is its scene's
    /// file name (Mission.MissionScene, MissionCard.MissionScene: "Base", "Greybox"). The mission writes them, the main menu's
    /// Missions screen shows them.
    /// </summary>
    public static class MissionRecords
    {
        public static readonly GameDifficulty[] Difficulties = { GameDifficulty.Easy, GameDifficulty.Normal, GameDifficulty.Hard };

        public static string Id(string scene) => Path.GetFileNameWithoutExtension(scene);

        static string Key(string id, string name) => $"Mission.{id}.{name}";
        static string Key(string id, GameDifficulty difficulty, string name) => $"Mission.{id}.{difficulty}.{name}";

        public static int Played(string id) => SaveData.GetInt(Key(id, "Played"));
        public static int Completions(string id) => SaveData.GetInt(Key(id, "Completed"));
        public static bool Completed(string id, GameDifficulty difficulty) => SaveData.GetBool(Key(id, difficulty, "Completed"));
        /// <summary>The best time in seconds (0: none).</summary>
        public static float BestTime(string id, GameDifficulty difficulty) => SaveData.GetFloat(Key(id, difficulty, "BestTime"));
        public static int BestRank(string id, GameDifficulty difficulty) => SaveData.GetInt(Key(id, difficulty, "BestRating"), Rating.None);

        /// <summary>The mission started (its scene loaded: a restart too).</summary>
        public static void Started(string id)
        {
            SaveData.SetInt(Key(id, "Played"), Played(id) + 1);
            SaveData.Save();
        }

        /// <summary>What a completion changed: a better time, a better rating (and the ones before: 0 and None the first time).</summary>
        public struct Result
        {
            public bool NewBestTime, NewBestRank;
            public float PreviousBestTime;
            public int PreviousBestRank;
        }

        /// <summary>The mission completed: its time and rating kept when better.</summary>
        public static Result Complete(string id, GameDifficulty difficulty, float seconds, int rank)
        {
            Result result = new Result { PreviousBestTime = BestTime(id, difficulty), PreviousBestRank = BestRank(id, difficulty) };
            SaveData.SetInt(Key(id, "Completed"), Completions(id) + 1);
            SaveData.SetBool(Key(id, difficulty, "Completed"), true);
            if (result.PreviousBestTime <= 0.0f || seconds < result.PreviousBestTime)
            {
                SaveData.SetFloat(Key(id, difficulty, "BestTime"), seconds);
                result.NewBestTime = true;
            }
            if (rank > result.PreviousBestRank)
            {
                SaveData.SetInt(Key(id, difficulty, "BestRating"), rank);
                result.NewBestRank = true;
            }
            if (!SaveData.Save())
                Log.Warn("Mission: the progress could not be saved");
            return result;
        }

        public static string FormatTime(float seconds)
        {
            int s = (int)MathF.Floor(seconds);
            return $"{s / 60}:{s % 60:00}";
        }

        /// <summary>The best rating over the difficulties, with its difficulty (the harder one when equal).</summary>
        public static (int Rank, GameDifficulty Difficulty) BestRankOverall(string id)
        {
            (int, GameDifficulty) best = (Rating.None, GameDifficulty.Normal);
            foreach (GameDifficulty d in Difficulties)
                if (BestRank(id, d) is int rank && rank >= best.Item1 && rank != Rating.None)
                    best = (rank, d);
            return best;
        }

        public static List<GameDifficulty> CompletedOn(string id)
        {
            List<GameDifficulty> done = new List<GameDifficulty>();
            foreach (GameDifficulty d in Difficulties)
                if (Completed(id, d))
                    done.Add(d);
            return done;
        }
    }
}
