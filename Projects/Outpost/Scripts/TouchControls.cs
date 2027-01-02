using System;
using System.Numerics;
using Morava;

namespace Outpost
{
    /// <summary>
    /// A phone's controls on the screen (Assets/Prefabs/TouchControls.mprefab; the actions behind them: Settings/Input.minput):
    /// the stick for the left thumb (pushed a little: quiet steps, all the way forward: running), the view, Fire and the other
    /// buttons for the right one. The finger on Fire or Aim also turns the view. The minimap is a button too (the big map), and
    /// the ammunition (the rifle's fire mode). With the sniper rifle Aim says what its next tap does (4x, 10x, Exit), and the left
    /// thumb can hold the breath. Reload lights up when the magazine runs low; Fire on an empty one reloads too. The engine shows them on a phone only (Application.IsMobile), not while the game
    /// is paused. This script hides what does nothing now (Use, Drag, the flashlight by day), and moves the parts of the HUD that
    /// are in the way: the objectives' list beside Pause, the weapon slots to the middle.
    /// </summary>
    public class TouchControls : Entity
    {
        Player? player;
        HudMap? map;
        UIRect? use, drag, light, breath, jump;
        UIText? mapText, aimText, reloadText, breathText;

        static readonly Vector4 Plain = new(1.0f, 1.0f, 1.0f, 0.9f), Urgent = new(1.0f, 0.62f, 0.15f, 1.0f);

        protected override void OnCreate()
        {
            player = Scene.FindEntityByName("Player") as Player;
            map = Scene.FindEntityByName("Map") as HudMap;
            use = Scene.FindEntityByName("Use Button")?.GetComponent<UIRect>();
            drag = Scene.FindEntityByName("Drag Button")?.GetComponent<UIRect>();
            light = Scene.FindEntityByName("Light Button")?.GetComponent<UIRect>();
            breath = Scene.FindEntityByName("Breath Button")?.GetComponent<UIRect>();
            jump = Scene.FindEntityByName("Jump Button")?.GetComponent<UIRect>();
            breathText = breath?.Entity.GetComponent<UIText>();
            aimText = Scene.FindEntityByName("Aim Button")?.GetComponent<UIText>();
            reloadText = Scene.FindEntityByName("Reload Button")?.GetComponent<UIText>();
            mapText = Scene.FindEntityByName("Map Area")?.GetComponent<UIText>();
            if (!Application.IsMobile)
                return;
            if (Scene.FindEntityByName("Objective List")?.GetComponent<UIRect>() is UIRect list)
                list.Position -= new Vector2(122.0f, 0.0f);
            if (Scene.FindEntityByName("Weapon Slots")?.GetComponent<UIRect>() is UIRect slots)
            {
                slots.AnchorMin = slots.AnchorMax = slots.Pivot = new Vector2(0.5f, 1.0f);
                slots.Position = new Vector2(60.0f, -130.0f);
            }
        }

        protected override void OnUpdate(float dt)
        {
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
            if (breathText != null && scoped)
                breathText.Color = weapon != null && weapon.Breath < 0.35f ? Urgent : Plain;

            // Low: the last quarter of the magazine; it pulses once there is nothing left to fire
            bool low = weapon != null && !weapon.IsMelee && weapon.Reserve > 0 && !weapon.IsReloading && weapon.Ammo <= weapon.Data.Magazine / 4;
            Vector4 color = low ? Urgent : Plain;
            if (low && weapon!.Ammo <= 0)
                color.W = 0.6f + 0.4f * MathF.Sin((float)Time.UnscaledTime * 8.0f);
            if (reloadText != null && reloadText.Color != color)
                reloadText.Color = color;
        }

        // What Aim does next with a scope: the next zoom above the one now, past the last one down
        static string NextZoom(PlayerWeapon weapon)
        {
            foreach (float level in weapon.Data.ScopeZooms)
                if (level > weapon.Zoom + 0.01f)
                    return $"{level:0.#}x";
            return "Exit";
        }

        static void SetText(UIText? text, string value)
        {
            if (text != null && text.Text != value)
                text.Text = value;
        }

        static void Show(UIRect? rect, bool shown)
        {
            if (rect != null && rect.Visible != shown)
                rect.Visible = shown;
        }
    }
}
