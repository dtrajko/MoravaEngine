using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>Where the mission is.</summary>
    public enum MissionState
    {
        Playing,
        Complete,
        Failed,
    }

    /// <summary>
    /// The mission (docs/games/Shooter_Plan.html, Phase 7.1; 7.3 its saved progress and the rating, MissionRecords): the briefing at the start (the HUD's banner: what to do and where), then the objectives (Objective). When
    /// the Final one is done (the exit, after the rest) the mission is complete; when the player dies, or one kept to the
    /// end fails (NoAlarm: the alarm, on Hard), it has failed. Either way, a moment later its screen: the title, why, the
    /// numbers (the time, the accuracy, the guards killed, the alarm, the difficulty) and its buttons; the game stops under
    /// it (Time.TimeScale 0) with the mouse free. Complete: Play again, Main menu. Dead: Last checkpoint (the mission goes on
    /// from there, what is done stays done), Restart mission, Main menu. The alarm: Restart mission, Main menu (a failed
    /// objective can't be done again). One a scene, on a canvas of its own (over the HUD). Complete: the rating (Rating) first
    /// among the numbers, the rating and the time kept when better (MissionRecords), "new best" beside them.
    /// </summary>
    public class Mission : Entity
    {
        public Entity? Player;
        /// <summary>The HUD (Hud): the briefing is its banner.</summary>
        public Entity? Hud;

        /// <summary>The briefing: its title and its line, shown BriefingDelay seconds after the start for BriefingSeconds.</summary>
        public string BriefingTitle = "MISSION";
        public string Briefing = "";
        public float BriefingDelay = 1.0f, BriefingSeconds = 8.0f;

        /// <summary>The screen (a UI Rect: hidden while playing), its title, the reason under it, the numbers' names and values.</summary>
        public Entity? Screen, Title, Reason, StatNames, StatValues;
        /// <summary>The buttons: the first (Last checkpoint, or Play again), Restart mission, Main menu.</summary>
        public Entity? FirstButton, RestartButton, MainMenuButton;
        /// <summary>The first and the last buttons' distance from the middle (three of them; two: closer).</summary>
        public float ButtonsApart = 300.0f;

        /// <summary>The scene started again (Restart, Play again), and the main menu's.</summary>
        public string MissionScene = "Scenes/Greybox.mscene";

        /// <summary>The complete screen's line under its title (Phase 7.2: the base's: the documents and the data).</summary>
        public string CompleteLine = "The documents are out of the outpost.";
        public string MainMenuScene = "Scenes/MainMenu.mscene";

        /// <summary>The time the rating takes as a good one (all its time points; none at 2.5 times it).</summary>
        public float ParSeconds = 300.0f;

        /// <summary>Seconds from the end to the screen: complete (the banner heard), dead (the fall seen), the alarm (heard).</summary>
        public float CompleteDelay = 1.5f, DeadDelay = 1.5f, AlarmDelay = 3.0f;

        /// <summary>
        /// It ends the mission (off: the objectives go on, nothing ends it; the test player's sections die and raise the
        /// alarm on purpose).
        /// </summary>
        public bool Watching = true;

        /// <summary>Seconds (real time) the game's keys still wait after the screen goes (Last checkpoint: its click).</summary>
        public float CloseBlockSeconds = 0.15f;

        public Vector4 CompleteColor = new Vector4(0.55f, 0.9f, 0.5f, 1.0f), FailedColor = new Vector4(0.95f, 0.3f, 0.22f, 1.0f);

        public static MissionState State { get; private set; }

        /// <summary>The mission's screen is up (the HUD makes way, the pause menu waits).</summary>
        public static bool ScreenShown { get; private set; }

        /// <summary>The game's keys wait: the screen is up, or it just went (PauseMenu.BlocksGame).</summary>
        public static bool BlocksGame => ScreenShown || Time.UnscaledTime < closedAt + closeBlock;

        /// <summary>Why it failed (empty: it didn't), and the seconds it took (the clock stops at the end).</summary>
        public static string FailReason { get; private set; } = "";
        public static float Seconds => (float)((endedAt >= 0.0 ? endedAt : Time.GameTime) - startedAt);

        /// <summary>Times its screen came up (a test reads it).</summary>
        public static int ScreensShown { get; private set; }

        static double startedAt, endedAt = -1.0, closedAt = double.MinValue;
        static float closeBlock;

        Player? player;
        Hud? hud;
        float briefingIn, screenIn;
        bool briefed, cursorWasLocked;
        bool leaving; // another scene is asked for: it loads at the end of this frame, and the screen must not come up again
        Action? firstAction, restartAction;
        GameDifficulty difficulty; // (the level's, from its start: Settings may change it later, the guards' number not)
        string missionId = "";
        int rank = Rating.None;
        MissionRecords.Result records;

        protected override void OnCreate()
        {
            // (the scripts' statics outlive a Play in the editor)
            State = MissionState.Playing;
            ScreenShown = false;
            FailReason = "";
            ScreensShown = 0;
            startedAt = Time.GameTime;
            endedAt = -1.0;
            closedAt = double.MinValue;
            difficulty = Difficulty.Current;
            missionId = MissionRecords.Id(MissionScene);
            rank = Rating.None;
            MissionRecords.Started(missionId);
            player = Player as Player;
            hud = Hud as Hud;
            if (player == null)
                Log.Warn($"{Name}: no Player: the mission can't end");
            briefingIn = BriefingDelay;
            if (Button(FirstButton) is UIButton first) first.Clicked += () => firstAction?.Invoke();
            if (Button(RestartButton) is UIButton restart) restart.Clicked += () => restartAction?.Invoke();
            if (Button(MainMenuButton) is UIButton mainMenu) mainMenu.Clicked += ToMainMenu;
            Show(Screen, false);
        }

        protected override void OnUpdate(float dt)
        {
            if (player == null)
                return;
            if (!briefed && Briefing.Length > 0 && (briefingIn -= dt) <= 0.0f)
            {
                briefed = true;
                hud?.ShowBanner(BriefingTitle, Briefing, BriefingSeconds);
                Log.Info($"Mission: briefing: {Briefing}");
            }

            if (!Watching || leaving)
                return;
            if (State == MissionState.Playing)
                CheckEnd();
            else if (!ScreenShown && (screenIn -= dt) <= 0.0f && !player.DeathCamActive) // (the death cam first: who killed)
                ShowScreen();
        }

        void CheckEnd()
        {
            IReadOnlyList<Objective> all = Objectives.All;
            foreach (Objective o in all)
            {
                if (o.IsFailed && !o.Optional) // (7.1.1: an optional one failed only says so: the greybox's alarm on Hard)
                {
                    End(MissionState.Failed, Alarm.Why.Length > 0 ? $"THE ALARM WAS RAISED: {Alarm.Why.ToUpperInvariant()}" : "THE ALARM WAS RAISED", AlarmDelay);
                    return;
                }
            }
            if (player!.IsDead)
            {
                End(MissionState.Failed, "KILLED IN ACTION", DeadDelay);
                return;
            }
            bool anyFinal = false;
            foreach (Objective o in all)
            {
                if (!o.Final)
                    continue;
                anyFinal = true;
                if (!o.IsComplete)
                    return;
            }
            if (!anyFinal && !Objectives.AllRequiredComplete)
                return; // (no exit: done when every required one is)
            if (!anyFinal && all.Count == 0)
                return;
            foreach (Objective o in all)
                if (o.Kind == ObjectiveKind.NoAlarm)
                    o.Complete(); // kept to the end
            End(MissionState.Complete, "", CompleteDelay);
        }

        void End(MissionState state, string reason, float delay)
        {
            State = state;
            FailReason = reason;
            endedAt = Time.GameTime;
            screenIn = delay;
            Log.Info($"Mission: {(state == MissionState.Complete ? "complete" : $"failed ({reason})")} after {Seconds:0.0} s");
            if (state == MissionState.Complete)
                Rate();
        }

        // Complete: the rating, kept with the time when better (at the end: leaving before the screen still keeps it)
        void Rate()
        {
            (int hit, int fired, int killed, int guards) = Numbers();
            float points = Rating.Points(Seconds, ParSeconds, Alarm.Count, killed, guards, hit, fired, difficulty);
            rank = Rating.Rank(points, Alarm.Count, killed);
            records = MissionRecords.Complete(missionId, difficulty, Seconds, rank);
            Log.Info($"Mission: rating {Rating.Title(rank)} ({points:0} points, par {ParSeconds:0} s){(records.NewBestRank ? ", new best rating" : "")}{(records.NewBestTime ? ", new best time" : "")}");
        }

        (int Hit, int Fired, int Killed, int Guards) Numbers()
        {
            int guards = 0, killed = 0;
            foreach (Guard g in Guard.All)
            {
                guards++;
                if (g.IsDead)
                    killed++;
            }
            return (player?.ShotsHit ?? 0, player?.ShotsFired ?? 0, killed, guards);
        }

        void ShowScreen()
        {
            bool complete = State == MissionState.Complete;
            bool dead = !complete && player != null && player.IsDead;
            SetText(Title, complete ? "MISSION COMPLETE" : "MISSION FAILED");
            if (Title?.GetComponent<UIText>() is UIText title)
                title.Color = complete ? CompleteColor : FailedColor;
            SetText(Reason, complete ? CompleteLine : FailReason);
            SetStats();

            // The buttons: complete, dead, the alarm
            if (complete)
                SetButtons("Play again", Restart, null, null);
            else if (dead)
                SetButtons("Last checkpoint", ToCheckpoint, "Restart mission", Restart);
            else
                SetButtons("Restart mission", Restart, null, null);

            ScreenShown = true;
            ScreensShown++;
            Time.TimeScale = 0;
            cursorWasLocked = Input.CursorLocked;
            Input.CursorLocked = false;
            Show(Screen, true);
            Button(FirstButton)?.Select();
            Log.Info($"Mission: the screen ({(complete ? "complete" : "failed")})");
        }

        void SetStats()
        {
            (int hit, int fired, int killed, int guards) = Numbers();
            int seconds = (int)MathF.Floor(Seconds);
            string accuracy = fired > 0 ? $"{100.0f * hit / fired:0} %   ({hit} of {fired} shots)" : "-   (no shots)";
            string alarm = Alarm.Count == 0 ? "Not raised" : Alarm.Count == 1 ? "Raised" : $"Raised {Alarm.Count} times";
            string names = "Time\nAccuracy\nGuards killed\nAlarm\nDifficulty";
            string time = MissionRecords.FormatTime(Seconds);
            if (rank != Rating.None)
            {
                // Complete: the rating first; beside it and the time, a new best or the best before (nothing the first time)
                string rating = Rating.Title(rank).ToUpperInvariant();
                if (records.NewBestRank && records.PreviousBestRank != Rating.None)
                    rating += "   new best";
                else if (!records.NewBestRank)
                    rating += $"   (best {Rating.Title(records.PreviousBestRank)})";
                if (records.NewBestTime && records.PreviousBestTime > 0.0f)
                    time += "   new best";
                else if (!records.NewBestTime)
                    time += $"   (best {MissionRecords.FormatTime(records.PreviousBestTime)})";
                names = "Rating\n" + names;
                time = rating + "\n" + time;
            }
            SetText(StatNames, names);
            SetText(StatValues, $"{time}\n{accuracy}\n{killed} of {guards}\n{alarm}\n{difficulty}");
            Log.Info($"Mission: time {seconds} s, accuracy {hit}/{fired}, guards killed {killed}/{guards}, alarms {Alarm.Count}, {difficulty}");
        }

        void SetButtons(string first, Action firstDoes, string? second, Action? secondDoes)
        {
            SetText(FirstButton, first);
            firstAction = firstDoes;
            restartAction = secondDoes;
            if (second != null)
                SetText(RestartButton, second);
            Show(RestartButton, second != null);
            // In a row: three across the box, or two closer together
            float apart = second != null ? ButtonsApart : ButtonsApart * 0.55f;
            Place(FirstButton, -apart);
            Place(MainMenuButton, apart);
        }

        static void Place(Entity? entity, float x)
        {
            if (entity?.GetComponent<UIRect>() is UIRect rect && rect.Position.X != x)
                rect.Position = rect.Position with { X = x };
        }

        // Dead: on from the last checkpoint; the mission's clock goes on (it stopped while the screen showed)
        void ToCheckpoint()
        {
            Log.Info("Mission: back to the last checkpoint");
            startedAt += Time.GameTime - endedAt; // (none of it is the screen's: the game stood still)
            endedAt = -1.0;
            State = MissionState.Playing;
            FailReason = "";
            Close();
            player?.Respawn();
        }

        void Restart()
        {
            Log.Info($"Mission: restart ({MissionScene})");
            leaving = true;
            Close();
            Scene.Load(MissionScene);
        }

        void ToMainMenu()
        {
            Log.Info("Mission: main menu");
            leaving = true;
            Close();
            Scene.Load(MainMenuScene);
        }

        void Close()
        {
            ScreenShown = false;
            closedAt = Time.UnscaledTime;
            closeBlock = CloseBlockSeconds;
            Time.TimeScale = 1;
            Input.CursorLocked = cursorWasLocked;
            Show(Screen, false);
        }

        static void SetText(Entity? entity, string text)
        {
            if (entity?.GetComponent<UIText>() is UIText t && t.Text != text)
                t.Text = text;
        }

        static void Show(Entity? entity, bool shown)
        {
            if (entity?.GetComponent<UIRect>() is UIRect rect && rect.Visible != shown)
                rect.Visible = shown;
        }

        static UIButton? Button(Entity? entity) => entity?.GetComponent<UIButton>();
    }
}
