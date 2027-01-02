using System;
using System.Numerics;
using Morava;

namespace Racing
{
    /// <summary>
    /// A phone's controls on the screen (Assets/Prefabs/TouchControls.mprefab; the actions behind them: Settings/Input.minput):
    /// the steering stick for the left thumb, Gas, Brake and Drift for the right one. The engine shows them on a phone only
    /// (Application.IsMobile), not while the game is paused.
    /// The manual gearbox: the thumb holds a pedal, so it shifts without letting go of it. Gas slid up towards the + shifts up,
    /// Brake slid up towards the - shifts down (back down a little, then up again: the next gear); + and - can be tapped too.
    /// The + lights up when the engine is ready for the next gear.
    /// This script hides what isn't needed now: the gears with the
    /// automatic gearbox, all of them under the finish screen. The dials make room for the right thumb: to the top right.
    /// </summary>
    public class TouchControls : Entity
    {
        static readonly string[] Driving = { "Look Area", "Steering Stick", "Gas Button", "Brake Button", "Drift Button", "Pause Button", "Reset Button" };

        UIRect? gearUp, gearDown;
        UIRect?[] driving = Array.Empty<UIRect?>();

        /// <summary>A pedal's finger up by this much shifts, and down again by BackDistance makes it ready for the next one (in
        /// 1080ths of the screen's height).</summary>
        public float SlideDistance = 75.0f, BackDistance = 35.0f;

        static readonly Vector4 Plain = new(1.0f, 1.0f, 1.0f, 0.9f), Ready = new(1.0f, 0.62f, 0.15f, 1.0f);

        // A pedal's finger: how far up it is, from the lowest place it was at since the last shift
        sealed class Slide
        {
            public float Up, Top;
            public bool Shifted;
        }
        readonly Slide gas = new(), brake = new();
        static bool shiftUp, shiftDown;
        UIText? gearUpText;

        /// <summary>Gas was slid up since the last call.</summary>
        public static bool TakeShiftUp() => Take(ref shiftUp);

        /// <summary>Brake was slid up since the last call.</summary>
        public static bool TakeShiftDown() => Take(ref shiftDown);

        static bool Take(ref bool shift)
        {
            bool was = shift;
            shift = false;
            return was;
        }

        protected override void OnCreate()
        {
            shiftUp = shiftDown = false;
            gearUp = Scene.FindEntityByName("Gear Up Button")?.GetComponent<UIRect>();
            gearDown = Scene.FindEntityByName("Gear Down Button")?.GetComponent<UIRect>();
            gearUpText = gearUp?.Entity.GetComponent<UIText>();
            driving = Array.ConvertAll(Driving, name => Scene.FindEntityByName(name)?.GetComponent<UIRect>());
            if (!Application.IsMobile)
                return;
            MoveToTopRight("Speedometer", new Vector2(-175.0f, 24.0f));
            MoveToTopRight("Rev Counter", new Vector2(-520.0f, 70.0f)); // (room for the gear paddles over it)
        }

        protected override void OnUpdate(float dt)
        {
            foreach (UIRect? control in driving)
                Show(control, !RaceHud.FinishShown);
            bool manual = GameOptions.ManualGearbox && !RaceHud.FinishShown;
            Show(gearUp, manual);
            Show(gearDown, manual);
            shiftUp = manual && (shiftUp | Slid(gas, "Accelerate", "GasSlide", dt));
            shiftDown = manual && (shiftDown | Slid(brake, "Brake", "BrakeSlide", dt));
            if (manual && gearUpText != null && CarController.Current?.GetComponent<Vehicle>() is Vehicle vehicle)
            {
                bool ready = vehicle.Gear >= 1 && vehicle.Gear < vehicle.GearCount && vehicle.EngineRpm >= vehicle.ShiftUpRpm;
                gearUpText.Color = ready ? Ready : Plain;
            }
        }

        // The pedal's finger has just been slid up far enough
        bool Slid(Slide slide, string pedal, string motion, float dt)
        {
            if (!Input.FromTouch(pedal) || !Input.IsHeld(pedal))
            {
                slide.Up = slide.Top = 0.0f;
                slide.Shifted = false;
                return false;
            }
            slide.Up = MathF.Max(0.0f, slide.Up + Input.GetAxis2D(motion).Y * dt);
            slide.Top = MathF.Max(slide.Top, slide.Up);
            if (slide.Shifted && slide.Top - slide.Up >= BackDistance)
            {
                slide.Up = slide.Top = 0.0f;
                slide.Shifted = false;
            }
            if (slide.Shifted || slide.Up < SlideDistance)
                return false;
            slide.Shifted = true;
            return true;
        }

        static void MoveToTopRight(string name, Vector2 place)
        {
            if (Scene.FindEntityByName(name)?.GetComponent<UIRect>() is not UIRect rect)
                return;
            rect.AnchorMin = rect.AnchorMax = rect.Pivot = new Vector2(1.0f, 0.0f);
            rect.Position = place;
        }

        static void Show(UIRect? rect, bool shown)
        {
            if (rect != null && rect.Visible != shown)
                rect.Visible = shown;
        }
    }
}
