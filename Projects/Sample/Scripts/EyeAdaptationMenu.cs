using System;
using System.Globalization;
using Morava;

namespace Sample
{
    /// <summary>
    /// The EyeAdaptation scene's menu: switches eye adaptation on and off, to see the difference, and shows what it does now.
    /// </summary>
    public class EyeAdaptationMenu : Entity
    {
        public Entity? SwitchButton;
        public Entity? SwitchLabel;
        public Entity? StatusText;

        protected override void OnCreate() => ShowSwitch();

        // The button's On Click
        void Switch()
        {
            EyeAdaptation.Enabled = !EyeAdaptation.Enabled;
            ShowSwitch();
        }

        void ShowSwitch()
        {
            if (SwitchLabel?.GetComponent<UIText>() is UIText label)
                label.Text = $"Eye adaptation: {(EyeAdaptation.Enabled ? "On" : "Off")}";
        }

        protected override void OnUpdate(float dt)
        {
            if (StatusText?.GetComponent<UIText>() is not UIText status)
                return;
            float stops = EyeAdaptation.Stops;
            string factor = MathF.Pow(2.0f, MathF.Abs(stops)).ToString("0.0", CultureInfo.InvariantCulture);
            status.Text = MathF.Abs(stops) < 0.05f ? "The picture as it is, unchanged"
                : $"The picture is made {factor} times {(stops > 0.0f ? "brighter" : "darker")}";
        }
    }
}
