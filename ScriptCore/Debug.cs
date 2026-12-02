using System;
using System.Numerics;

namespace Morava
{
    /// <summary>
    /// Drawings in the world for seeing what a script thinks (Shooter Phase 5.2: the guards' sight, hearing and paths): lines,
    /// dots and triangles drawn over the game in the editor's viewport while its Script Drawings view is on (Scripts menu),
    /// hidden by the scene where it is in front of them (shown faintly through it). What a frame draws (in its fixed steps
    /// and its update) shows until the next frame; a paused game keeps showing its last frame's. Outside the editor, and
    /// while the view is off, they are not kept: check Enabled before working out much to draw.
    /// </summary>
    public static unsafe class Debug
    {
        /// <summary>The editor's Script Drawings view is on (a script may switch it, a debug key of the game's).</summary>
        public static bool Enabled
        {
            get => Interop.Game->Debug_IsEnabled() != 0;
            set => Interop.Game->Debug_SetEnabled(value ? 1 : 0);
        }

        /// <summary>A line from a to b, width pixels wide; color in 0 to 1 (W the opacity).</summary>
        public static void DrawLine(Vector3 a, Vector3 b, Vector4 color, float width = 1.5f)
        {
            Interop.Game->Debug_DrawLine(&a, &b, Pack(color), width);
        }

        /// <summary>A disc facing the screen, radius pixels across, with a thin dark outline.</summary>
        public static void DrawDot(Vector3 center, Vector4 color, float radius = 4.0f)
        {
            Interop.Game->Debug_DrawDot(&center, Pack(color), radius);
        }

        /// <summary>A filled triangle (both sides).</summary>
        public static void DrawTriangle(Vector3 a, Vector3 b, Vector3 c, Vector4 color)
        {
            Interop.Game->Debug_DrawTriangle(&a, &b, &c, Pack(color));
        }

        /// <summary>A circle on the level around center (in the XZ plane), of segments lines.</summary>
        public static void DrawCircle(Vector3 center, float radius, Vector4 color, float width = 1.5f, int segments = 24)
        {
            Vector3 previous = center + new Vector3(radius, 0.0f, 0.0f);
            for (int i = 1; i <= segments; i++)
            {
                float a = 2.0f * MathF.PI * i / segments;
                Vector3 next = center + new Vector3(MathF.Cos(a) * radius, 0.0f, MathF.Sin(a) * radius);
                DrawLine(previous, next, color, width);
                previous = next;
            }
        }

        // 0xAABBGGRR, as the renderer's debug drawings read colors
        static uint Pack(Vector4 color)
        {
            static uint Byte(float v) => (uint)Math.Clamp((int)MathF.Round(v * 255.0f), 0, 255);
            return Byte(color.X) | (Byte(color.Y) << 8) | (Byte(color.Z) << 16) | (Byte(color.W) << 24);
        }
    }
}
