using System;
using System.Collections.Generic;
using Morava;

namespace Outpost
{
    /// <summary>
    /// One mission on the main menu's Missions screen (Phase 7.3, MissionsMenu): its button (the mission's name: it starts
    /// it), its line under it (the scene's text), and its saved progress (MissionRecords): the best rating, the best time,
    /// the difficulties it was completed on, the times played. Each mission is one more card (Lights Out, Phase 10.2: BaseNight).
    /// </summary>
    public class MissionCard : Entity
    {
        /// <summary>The mission's scene (its records' key: the file's name).</summary>
        public string MissionScene = "Scenes/Base.mscene";
        public Entity? Button;
        /// <summary>The progress: its names and values, in two columns.</summary>
        public Entity? RecordNames, RecordValues;

        public string MissionId => MissionRecords.Id(MissionScene);

        /// <summary>The progress as saved now (the screen opens).</summary>
        public void Refresh()
        {
            string id = MissionId;
            int played = MissionRecords.Played(id), completions = MissionRecords.Completions(id);
            List<GameDifficulty> done = MissionRecords.CompletedOn(id);
            string rating = "-", time = "-";
            if (done.Count > 0)
            {
                (int rank, GameDifficulty on) = MissionRecords.BestRankOverall(id);
                if (rank != Rating.None)
                    rating = $"{Rating.Title(rank)}   ({on})";
                // The best time on the hardest difficulty completed
                GameDifficulty hardest = done[done.Count - 1];
                time = $"{MissionRecords.FormatTime(MissionRecords.BestTime(id, hardest))}   ({hardest})";
            }
            string completed = done.Count == 0 ? "Not yet" : string.Join(", ", done);
            string times = played == 0 ? "Never" : $"{played} {(played == 1 ? "time" : "times")}, {completions} completed";
            SetText(RecordNames, "Best rating\nBest time\nCompleted on\nPlayed");
            SetText(RecordValues, $"{rating}\n{time}\n{completed}\n{times}");
        }

        public UIButton? StartButton => Button?.GetComponent<UIButton>();

        static void SetText(Entity? entity, string text)
        {
            if (entity?.GetComponent<UIText>() is UIText t && t.Text != text)
                t.Text = text;
        }
    }
}
