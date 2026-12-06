using System;
using System.Collections.Generic;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A part of the base its guards answer for (docs/games/Shooter_Plan.html, Phase 7.2.2; the user: "it should not be
    /// possible that basically all guards from the base gather at the same place"): a rectangle on the ground (all its
    /// floors, its basement too), its middle at the entity, HalfX by HalfZ meters each way. The level builder writes one
    /// from each of the level's Sections (Tools/LevelBuilder, "Section &lt;Name&gt;"). A guard (Guard.Section, else the
    /// one it starts in) chases, searches, investigates and takes cover only within its reach: its own section and, into
    /// each neighbor (one that shares a side with it), half the neighbor's depth from the shared side; all of a neighbor
    /// less than half its own section's size (the user, 2026-12-06: 50%, a small neighbor 100%). The fence is a hard
    /// border: nothing outside the sections is in a guard's reach, so the guards inside hold the gates from inside.
    /// The debug views (Script Drawings): each section's outline and a dot at its middle.
    /// </summary>
    public class GuardSection : Entity
    {
        /// <summary>Meters from its middle to its sides, along X and along Z.</summary>
        public float HalfX = 10.0f, HalfZ = 10.0f;

        static readonly List<GuardSection> all = new();

        /// <summary>The scene's sections.</summary>
        public static IReadOnlyList<GuardSection> All
        {
            get
            {
                all.RemoveAll(s => !s.IsAlive);
                return all;
            }
        }

        /// <summary>Its name without the builder's "Section " ("Section Yard": "Yard").</summary>
        public string Title => Name.StartsWith("Section ", StringComparison.Ordinal) ? Name.Substring(8) : Name;

        public float MinX => WorldPosition.X - HalfX;
        public float MaxX => WorldPosition.X + HalfX;
        public float MinZ => WorldPosition.Z - HalfZ;
        public float MaxZ => WorldPosition.Z + HalfZ;
        public float Area => 4.0f * HalfX * HalfZ;

        /// <summary>Its rectangle on the ground.</summary>
        public Area2 Rect => new(MinX, MinZ, MaxX, MaxZ);

        protected override void OnCreate() => all.Add(this);

        /// <summary>The section a point is in (by its X and Z), null when it is in none (outside the fence).</summary>
        public static GuardSection? At(Vector3 point)
        {
            foreach (GuardSection s in All)
                if (s.Rect.Contains(point.X, point.Z))
                    return s;
            return null;
        }

        /// <summary>The section of that name (Title), null when there is none.</summary>
        public static GuardSection? Find(string title)
        {
            foreach (GuardSection s in All)
                if (string.Equals(s.Title, title, StringComparison.OrdinalIgnoreCase))
                    return s;
            return null;
        }

        /// <summary>Meters two sections share of a side (0: they don't touch, or only at a corner).</summary>
        static float Shared(Area2 a, Area2 b, out bool alongX, out float at)
        {
            const float Touch = 0.05f;
            alongX = false;
            at = 0.0f;
            // A side along Z (they meet at an X)
            if (MathF.Abs(a.MaxX - b.MinX) < Touch || MathF.Abs(b.MaxX - a.MinX) < Touch)
            {
                float overlap = MathF.Min(a.MaxZ, b.MaxZ) - MathF.Max(a.MinZ, b.MinZ);
                if (overlap > Touch)
                {
                    at = MathF.Abs(a.MaxX - b.MinX) < Touch ? a.MaxX : a.MinX;
                    return overlap;
                }
            }
            // A side along X (they meet at a Z)
            if (MathF.Abs(a.MaxZ - b.MinZ) < Touch || MathF.Abs(b.MaxZ - a.MinZ) < Touch)
            {
                float overlap = MathF.Min(a.MaxX, b.MaxX) - MathF.Max(a.MinX, b.MinX);
                if (overlap > Touch)
                {
                    alongX = true;
                    at = MathF.Abs(a.MaxZ - b.MinZ) < Touch ? a.MaxZ : a.MinZ;
                    return overlap;
                }
            }
            return 0.0f;
        }

        /// <summary>The sections that share a side with this one.</summary>
        public List<GuardSection> Neighbors()
        {
            List<GuardSection> list = new();
            foreach (GuardSection s in All)
                if (!ReferenceEquals(s, this) && Shared(Rect, s.Rect, out _, out _) > 0.0f)
                    list.Add(s);
            return list;
        }

        /// <summary>
        /// Where a guard of this section may go: its rectangle, and the part of each neighbor next to the shared side, half
        /// the neighbor's depth (all of a neighbor under half this one's area).
        /// </summary>
        public List<Area2> Reach()
        {
            List<Area2> reach = new() { Rect };
            foreach (GuardSection n in Neighbors())
            {
                Area2 r = n.Rect;
                if (n.Area < 0.5f * Area)
                {
                    reach.Add(r);
                    continue;
                }
                Shared(Rect, r, out bool alongX, out float at);
                if (alongX)
                {
                    float depth = (r.MaxZ - r.MinZ) * 0.5f;
                    reach.Add(MathF.Abs(r.MinZ - at) < 0.05f ? new Area2(r.MinX, r.MinZ, r.MaxX, r.MinZ + depth)
                                                               : new Area2(r.MinX, r.MaxZ - depth, r.MaxX, r.MaxZ));
                }
                else
                {
                    float depth = (r.MaxX - r.MinX) * 0.5f;
                    reach.Add(MathF.Abs(r.MinX - at) < 0.05f ? new Area2(r.MinX, r.MinZ, r.MinX + depth, r.MaxZ)
                                                               : new Area2(r.MaxX - depth, r.MinZ, r.MaxX, r.MaxZ));
                }
            }
            return reach;
        }

        protected override void OnUpdate(float dt)
        {
            if (!Debug.Enabled)
                return;
            // Its outline on the ground (a little over it), a dot at its middle
            Vector4 color = new(0.95f, 0.75f, 0.2f, 0.75f);
            float y = 0.15f;
            Vector3 a = new(MinX, y, MinZ), b = new(MaxX, y, MinZ), c = new(MaxX, y, MaxZ), d = new(MinX, y, MaxZ);
            Debug.DrawLine(a, b, color, 2.0f);
            Debug.DrawLine(b, c, color, 2.0f);
            Debug.DrawLine(c, d, color, 2.0f);
            Debug.DrawLine(d, a, color, 2.0f);
            Debug.DrawDot(new Vector3(WorldPosition.X, y, WorldPosition.Z), color, 6.0f);
        }
    }

    /// <summary>A rectangle on the ground (X and Z).</summary>
    public readonly struct Area2
    {
        public readonly float MinX, MinZ, MaxX, MaxZ;

        public Area2(float minX, float minZ, float maxX, float maxZ)
        {
            MinX = minX;
            MinZ = minZ;
            MaxX = maxX;
            MaxZ = maxZ;
        }

        public bool Contains(float x, float z, float margin = 0.0f) =>
            x >= MinX - margin && x <= MaxX + margin && z >= MinZ - margin && z <= MaxZ + margin;

        /// <summary>The point of it nearest to (x, z), at least inset meters in from its sides (where it is that wide).</summary>
        public Vector2 Nearest(float x, float z, float inset = 0.0f)
        {
            float ix = MathF.Min(inset, (MaxX - MinX) * 0.5f), iz = MathF.Min(inset, (MaxZ - MinZ) * 0.5f);
            return new Vector2(Math.Clamp(x, MinX + ix, MaxX - ix), Math.Clamp(z, MinZ + iz, MaxZ - iz));
        }
    }
}
