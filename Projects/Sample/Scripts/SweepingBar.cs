using System;
using System.Numerics;
using Morava;

namespace Sample
{
    /// <summary>
    /// Moves a UI element across its parent from left to right at a steady speed, again and again (the PresentModes scene:
    /// on an upright bar that moves fast, one sees at once whether the picture tears or stutters).
    /// </summary>
    public class SweepingBar : Entity
    {
        /// <summary>How many times per second it crosses the parent's width.</summary>
        public float WidthsPerSecond = 0.8f;

        /// <summary>Where it starts, from 0 (the left edge) to 1 (the right edge).</summary>
        public float Start = 0.0f;

        UIRect rect = null!;
        float place;

        protected override void OnCreate()
        {
            rect = GetComponent<UIRect>()!;
            place = Start;
        }

        protected override void OnUpdate(float dt)
        {
            place += WidthsPerSecond * dt;
            place -= MathF.Floor(place);
            // Both anchors at one x: the bar keeps its width and stands there, whatever the window's size
            rect.AnchorMin = new Vector2(place, 0.0f);
            rect.AnchorMax = new Vector2(place, 1.0f);
        }
    }
}
