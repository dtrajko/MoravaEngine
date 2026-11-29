using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>How the player is on a ladder: getting on (the glide to it), climbing, or not on one.</summary>
    public enum ClimbPhase { None, Mounting, Climbing }

    /// <summary>
    /// The player on a ladder (docs/games/Shooter_Plan.html, Phase 4.2), in the fixed step: Use got on (Player.Climb), from
    /// its foot or from the landing at its top; then the move's forward and back (W and S, the stick) climb up and down
    /// at the ladder's ClimbSpeed, Jump lets go (falling: from high it hurts). At the top, still climbing up (W held), it
    /// steps out onto the landing (Climb_Top, played forward by itself, as in GTA V: the hands onto the rails, a foot on the
    /// wall's top; no prompt, no key of its own); let go of W there and it waits on the rungs. At the foot it steps off
    /// once its feet are on the ground; got on at the top, it steps back onto the ladder (Climb_Top backward, by itself)
    /// and climbs from there.
    ///
    /// Where it is, is one number: Position, meters along the ladder's climb (Ladder.OriginAt: its feet; Ladder.ClipAt:
    /// the clip and its time). The character is moved there each step; the body and the arms show the clip at that time.
    /// </summary>
    public sealed class PlayerClimb
    {
        /// <summary>Seconds the glide onto the ladder takes (the body turning to it, the clip fading in).</summary>
        public float MountSeconds = 0.35f;

        /// <summary>Getting on from the landing: seconds the climber first turns on the spot to face the ladder (the user,
        /// 2026-11-29: turned toward it, then down; not spinning round while stepping onto it).</summary>
        public float TurnSeconds = 0.6f;

        /// <summary>Meters per second out from the wall when letting go (Jump).</summary>
        public float LetGoSpeed = 1.5f;

        Vector3 mountFrom;
        float mountTime;
        float headingFrom;
        int hop;  // Climb_Top playing by itself: 1 up onto the landing, -1 back onto the rungs (got on at the top)
        Vector3 placed;  // where the last step sent the character

        /// <summary>
        /// How fast (per second) a difference between where the character is and where the climb sent it is taken back
        /// (a bump). The velocity is the climb's own move from step to step plus this: "where it should be minus where it
        /// is" over one step overshot at a low frame rate (several fixed steps in a frame read the same place: the
        /// climber flew off the ladder at 18 fps).
        /// </summary>
        public float CorrectionRate = 4.0f;

        /// <summary>The ladder it is on (null: none).</summary>
        public Ladder? Ladder { get; private set; }

        public ClimbPhase Phase { get; private set; }
        public bool IsClimbing => Ladder != null;

        /// <summary>Meters along the ladder's climb: 0 at its foot, Ladder.ClimbLength on the landing.</summary>
        public float Position { get; private set; }

        /// <summary>Got on at the top (hopping back onto it).</summary>
        public bool FromTop { get; private set; }

        /// <summary>Climb_Top playing by itself (out onto the landing, or back onto the ladder): the commands wait.</summary>
        public bool Hopping => hop != 0;

        /// <summary>At Climb_Top's start: climbing on up (W) steps out onto the landing.</summary>
        public bool AtTop => Ladder != null && Phase == ClimbPhase.Climbing && hop == 0 && Position >= Ladder.TopAt - 0.01f;

        /// <summary>The step out onto the landing started (climbing on up at the top).</summary>
        public event Action? HopStarted;

        /// <summary>How far the glide onto it is (0 at Use, 1 on the ladder).</summary>
        public float MountBlend => Phase == ClimbPhase.Mounting ? Math.Clamp((mountTime - TurnTime) / MountSeconds, 0.0f, 1.0f) : IsClimbing ? 1.0f : 0.0f;

        // (getting on from the landing: the turn on the spot first, then the glide)
        float TurnTime => FromTop ? TurnSeconds : 0.0f;

        /// <summary>Getting on from the landing: how far the turn on the spot to face the ladder is (0 to 1; 1 otherwise).</summary>
        public float TurnBlend => FromTop && Phase == ClimbPhase.Mounting ? Math.Clamp(mountTime / TurnSeconds, 0.0f, 1.0f) : 1.0f;

        /// <summary>The body's heading now (degrees): turned from where it faced at Use to the ladder's, over the glide.</summary>
        public float Heading
        {
            get
            {
                if (Ladder == null)
                    return headingFrom;
                // From the foot, turned to it over the glide; from the landing, before it, on the spot
                float t = FromTop ? (Phase == ClimbPhase.Mounting ? Math.Clamp(mountTime / TurnSeconds, 0.0f, 1.0f) : 1.0f) : MountBlend;
                t = t * t * (3.0f - 2.0f * t);
                return headingFrom + PlayerBody.DeltaAngle(headingFrom, Ladder.ClimbHeading) * t;
            }
        }

        /// <summary>The clip for where it is, and its time (Ladder.ClipAt).</summary>
        public (string State, float Time) Clip => Ladder != null ? Ladder.ClipAt(Position) : ("", 0.0f);

        /// <summary>The climb ended: at the top (on the landing), at the foot, or let go (Jump), with the velocity to go on with.</summary>
        public event Action<ClimbEnd, Vector3>? Ended;

        /// <summary>
        /// On (Use): from the foot (Position 0) or, with the feet near its top, from the landing (Position: its end); the
        /// glide from the feet there starts. heading: the body's now.
        /// </summary>
        public void Start(Ladder ladder, Vector3 feet, float heading)
        {
            Ladder = ladder;
            FromTop = feet.Y > ladder.Foot.Y + ladder.Height - 1.0f;
            Position = FromTop ? ladder.ClimbLength : 0.0f;
            Phase = ClimbPhase.Mounting;
            hop = FromTop ? -1 : 0;
            mountFrom = feet;
            placed = feet;
            mountTime = 0.0f;
            headingFrom = heading;
        }

        /// <summary>Off at once, without an end (dying, a respawn).</summary>
        public void Cancel()
        {
            hop = 0;
            Ladder = null;
            Phase = ClimbPhase.None;
        }

        /// <summary>
        /// A fixed step: the climb by the command; returns the velocity the character should move with to be where it
        /// climbed to (feet: where it is now). The end (Ended) comes from here.
        /// </summary>
        public Vector3 Step(in PlayerCommand command, Vector3 feet, float dt)
        {
            Ladder? ladder = Ladder;
            if (ladder == null)
                return Vector3.Zero;
            if (Phase == ClimbPhase.Mounting)
            {
                mountTime += dt;
                float t = MountBlend;
                t = t * t * (3.0f - 2.0f * t);
                Vector3 to = Vector3.Lerp(mountFrom, ladder.OriginAt(Position), t);
                if (mountTime >= TurnTime + MountSeconds)
                    Phase = ClimbPhase.Climbing;
                return Toward(to, feet, dt);
            }

            // Climb_Top by itself: up onto the landing (the end), or back onto the rungs (climbing from the top)
            if (hop != 0)
            {
                Position += hop * Ladder.ClipSpeed * dt;
                if (hop > 0 && Position >= ladder.ClimbLength)
                {
                    Position = ladder.ClimbLength;
                    End(ClimbEnd.Top, Vector3.Zero);
                    return Toward(ladder.OriginAt(Position), feet, dt);
                }
                if (hop < 0 && Position <= ladder.TopAt)
                {
                    Position = ladder.TopAt;
                    hop = 0;
                }
                return Toward(ladder.OriginAt(Position), feet, dt);
            }

            // Letting go: Jump, while the hands are on the rungs
            if (command.Jump && Position > 0.05f)
            {
                End(ClimbEnd.LetGo, ladder.Out * LetGoSpeed);
                return ladder.Out * LetGoSpeed;
            }
            float move = Math.Clamp(command.Move.Y, -1.0f, 1.0f);
            if (MathF.Abs(move) < 0.2f)
                move = 0.0f;
            Position += move * ladder.ClimbSpeed * dt;
            if (Position <= 0.0f && move < 0.0f)
            {
                Position = 0.0f;
                End(ClimbEnd.Bottom, Vector3.Zero);
                return Toward(ladder.OriginAt(0.0f), feet, dt);
            }
            // At the top, still climbing up: the hop up onto the landing (by itself from here)
            if (move > 0.0f && Position >= ladder.TopAt)
            {
                Position = ladder.TopAt;
                hop = 1;
                HopStarted?.Invoke();
                return Toward(ladder.OriginAt(Position), feet, dt);
            }
            Position = Math.Clamp(Position, 0.0f, ladder.TopAt);
            return Toward(ladder.OriginAt(Position), feet, dt);
        }

        // The velocity to the climb's next place: its move since the last step, and a share of the difference to where the
        // character really is
        Vector3 Toward(Vector3 target, Vector3 feet, float dt)
        {
            Vector3 velocity = (target - placed) / dt + (placed - feet) * MathF.Min(1.0f, CorrectionRate * dt) / dt;
            placed = target;
            return velocity;
        }

        void End(ClimbEnd end, Vector3 velocity)
        {
            hop = 0;
            headingFrom = Heading;
            Ladder = null;
            Phase = ClimbPhase.None;
            Ended?.Invoke(end, velocity);
        }
    }

    /// <summary>How a climb ended.</summary>
    public enum ClimbEnd { Top, Bottom, LetGo }
}
