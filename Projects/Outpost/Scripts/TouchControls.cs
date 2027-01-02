using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A phone's controls on the screen (Assets/Prefabs/TouchControls.mprefab; the actions behind them: Settings/Input.minput):
    /// the stick for the left thumb (pushed a little: quiet steps) and Run above it, which switches between walking and running
    /// (a tap on the stick does too), the view, Fire and the other buttons for the right one. The finger on Fire or Aim also turns
    /// the view. The minimap is a button too (the big map), and the ammunition (the rifle's fire mode). With the sniper rifle Aim
    /// says what its next tap does (4x, 10x, Exit), and the left thumb can hold the breath. Reload lights up when the magazine runs
    /// low; Fire on an empty one reloads too. The engine shows them on a phone only (Application.IsMobile), not while the game is
    /// paused. This script hides what does nothing now (Use, Drag, the flashlight by day), and moves the parts of the HUD that are
    /// in the way: the objectives' list beside Pause and larger, the weapon slots to the middle.
    /// </summary>
    public class TouchControls : Entity
    {
        Player? player;
        HudMap? map;
        UIRect? use, drag, light, breath, jump, run;
        UIText? mapText, aimText, reloadText, breathText, runText;

        const float ObjectivesSize = 1.45f; // the objectives' list on a phone: times its size on a monitor

        float objectivesSize = 1.0f; // in place
        static readonly Vector4 Plain = new(1.0f, 1.0f, 1.0f, 0.9f), Urgent = new(1.0f, 0.62f, 0.15f, 1.0f), On = new(1.0f, 0.82f, 0.25f, 1.0f);

        protected override void OnCreate()
        {
            player = Scene.FindEntityByName("Player") as Player;
            map = Scene.FindEntityByName("Map") as HudMap;
            use = Scene.FindEntityByName("Use Button")?.GetComponent<UIRect>();
            drag = Scene.FindEntityByName("Drag Button")?.GetComponent<UIRect>();
            light = Scene.FindEntityByName("Light Button")?.GetComponent<UIRect>();
            breath = Scene.FindEntityByName("Breath Button")?.GetComponent<UIRect>();
            jump = Scene.FindEntityByName("Jump Button")?.GetComponent<UIRect>();
            run = Scene.FindEntityByName("Run Button")?.GetComponent<UIRect>();
            runText = run?.Entity.GetComponent<UIText>();
            breathText = breath?.Entity.GetComponent<UIText>();
            aimText = Scene.FindEntityByName("Aim Button")?.GetComponent<UIText>();
            reloadText = Scene.FindEntityByName("Reload Button")?.GetComponent<UIText>();
            mapText = Scene.FindEntityByName("Map Area")?.GetComponent<UIText>();
            if (!Application.IsMobile)
                return;
            if (Scene.FindEntityByName("Objective List")?.GetComponent<UIRect>() is UIRect list)
            {
                list.Position -= new Vector2(122.0f, 0.0f);
                SizeObjectives();
                // The messages in the middle out of its way: one below it, one between the minimap and it
                if (Scene.FindEntityByName("Objective Banner")?.GetComponent<UIRect>() is UIRect banner)
                    banner.Position = new Vector2(0.0f, 335.0f);
                if (Scene.FindEntityByName("Notice")?.GetComponent<UIRect>() is UIRect notice)
                    notice.Position -= new Vector2(365.0f, 0.0f);
            }
            if (Scene.FindEntityByName("Weapon Slots")?.GetComponent<UIRect>() is UIRect slots)
            {
                slots.AnchorMin = slots.AnchorMax = slots.Pivot = new Vector2(0.5f, 1.0f);
                slots.Position = new Vector2(60.0f, -130.0f);
            }
        }

        // Larger on a phone; not while the full statistics take the right half of the screen and the list moves aside
        // (Hud.KeepListOffDebugOverlay): its lines would reach under the minimap
        void SizeObjectives()
        {
            float size = Screen.DebugOverlay == DebugOverlayMode.Full ? 1.0f : ObjectivesSize;
            if (size == objectivesSize)
                return;
            float factor = size / objectivesSize;
            objectivesSize = size;
            Enlarge(Scene.FindEntityByName("Objective List")?.GetComponent<UIRect>(), factor);
            Enlarge(Scene.FindEntityByName("Objective List Title")?.GetComponent<UIRect>(), factor);
            for (int i = 1; Scene.FindEntityByName($"Objective Line {i}") is Entity line; i++)
                Enlarge(line.GetComponent<UIRect>(), factor);
        }

        protected override void OnUpdate(float dt)
        {
            if (Application.IsMobile)
                SizeObjectives();
            if (player == null)
                return;
            bool acts = !player.IsDead && !player.ScopeShown;
            bool uses = acts && player.UseTarget != null;
            Show(use, uses);
            Show(drag, uses && player.DragTarget != null && !ReferenceEquals(player.UseTarget, player.DragTarget));
            Show(light, player.ByNight);
            SetText(mapText, map != null && map.BigMapShown ? "Close map" : "");

            PlayerWeapon? weapon = player.Weapon;
            SetText(aimText, weapon != null && weapon.Data.HasScope ? NextZoom(weapon) : "Aim");
            bool scoped = player.ScopeShown && !player.IsDead;
            Show(breath, scoped);
            Show(jump, !scoped);
            Show(run, !scoped);
            SetColor(runText, player.RunsOn ? On : Plain);
            if (scoped)
                SetColor(breathText, weapon != null && weapon.Breath < 0.35f ? Urgent : Plain);

            // Low: the last quarter of the magazine; it pulses once there is nothing left to fire
            bool low = weapon != null && !weapon.IsMelee && weapon.Reserve > 0 && !weapon.IsReloading && weapon.Ammo <= weapon.Data.Magazine / 4;
            Vector4 color = low ? Urgent : Plain;
            if (low && weapon!.Ammo <= 0)
                color.W = 0.6f + 0.4f * MathF.Sin((float)Time.UnscaledTime * 8.0f);
            SetColor(reloadText, color);
        }

        // What Aim does next with a scope: the next zoom above the one now, past the last one down
        static string NextZoom(PlayerWeapon weapon)
        {
            foreach (float level in weapon.Data.ScopeZooms)
                if (level > weapon.Zoom + 0.01f)
                    return $"{level:0.#}x";
            return "Exit";
        }

        // An element and its text times this; a child's place in its parent grows too (the list itself keeps its corner)
        static void Enlarge(UIRect? rect, float factor)
        {
            if (rect == null)
                return;
            rect.Size *= factor;
            if (rect.Entity.GetComponent<UIText>() is UIText text)
            {
                rect.Position *= factor;
                text.Size *= factor;
            }
        }

        static void SetText(UIText? text, string value)
        {
            if (text != null && text.Text != value)
                text.Text = value;
        }

        static void SetColor(UIText? text, Vector4 color)
        {
            if (text != null && text.Color != color)
                text.Color = color;
        }

        static void Show(UIRect? rect, bool shown)
        {
            if (rect != null && rect.Visible != shown)
                rect.Visible = shown;
        }
    }
}
