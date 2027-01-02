#pragma once

#include "UILayout.h"

#include "Scene/Components.h"

#include <glm/glm.hpp>

#include <chrono>
#include <cstdint>
#include <vector>

#include "Input/InputSystem.h"


class Scene;

// The mouse as the game's UI sees it: where it is in the view (pixels from the top-left corner, as the UI is laid out),
// and its buttons. Inside false: not over the view, or captured by the game (no cursor), or the game has no input
struct UIPointer
{
	bool Inside = false;
	glm::vec2 Position = glm::vec2(0.0f);
	uint32_t Buttons = 0; // bit i: MouseCode i held down (InputBackend::ReadMouseButtons)
};

/**
 * The game UI's input (docs/engine/Game_Engine_Runtime_Guide.html, 7.3), run by GameSystems while the game runs.
 *
 * The mouse first: a press that begins over an element that catches the mouse (one with an image or a button) belongs to
 * the UI until it is released; InputSystem reads that button as released for the game (UpdatePointer, before the input is
 * sampled), so a click on a button doesn't also fire the gun. A button clicks when it is pressed and released over it.
 *
 * Fingers: one at a time works as the mouse's left button does, the first that comes down on the UI; the others, and those that come
 * down beside it, are the game's (IsTouchOnUI says which). A finger is less exact than a mouse: one that misses a button, a slider
 * or a drop-down by a little still has it. Lifted, it points at nothing any more, so nothing stays highlighted under it.
 *
 * A phone's sticks, look areas and buttons (UITouchControlComponent) have a finger each, several at once, whatever the pointer does; what
 * is drawn over them comes first. A button is found by a near miss too. GetTouchControls is what InputSystem reads the Touch bindings from.
 * A stick or a look area touched shortly without a push is a tap: a button of its own for a frame, called as the control with Tap after
 * it (LeftStickTap, LookTap), as a gamepad's stick can be pressed.
 *
 * Keyboard and gamepad: UI_Navigate moves the selection to the nearest button or slider in its direction (the first push
 * selects the top-left one, held it repeats), UI_Submit presses the selected button. The mouse moving onto a button or a
 * slider selects it, and moving off it drops a selection the mouse made.
 *
 * Sliders (Milestone 2): a mouse press on one moves its value to the mouse and drags it until the release (also off the
 * slider); selected, UI_Navigate's left and right change its value by its step (held, it repeats), up and down move the
 * selection. Each change the player makes is reported once per frame (GetValueChanges).
 *
 * Drop-downs (11.4): selected like buttons; a click or UI_Submit opens the list (UIDropdownComponent). While one is open it
 * has the mouse, the keyboard and the gamepad to itself: UI_Navigate's up and down move along the list, UI_Submit or a
 * click on a row chooses it and closes the list, a press outside the list closes it unchanged (CloseDropdown: a script's
 * way, as for Escape). A choice that changes the value is reported (GetDropdownChanges).
 *
 * Real time: the buttons' color fades and the navigation's repeat use the frame's unscaled time, so a pause menu (time
 * scale 0) still works and fades.
 */
class SceneUI
{
public:
	struct Click
	{
		EntityID Button = NoEntity;
	};
	struct ValueChange
	{
		EntityID Slider = NoEntity;
		float Value = 0.0f;
	};
	struct DropdownChange
	{
		EntityID Dropdown = NoEntity;
		int Value = 0;
	};

	// The game starts (map: the actions the UI reads, when it has them) or stops
	void Start(Scene& scene, const InputMap& map);
	void Stop();
	bool IsRunning() const { return m_Scene != nullptr; }

	// Each frame, before the input is sampled: the mouse over a view of viewSize pixels, and the fingers on it. Returns the mouse
	// buttons the UI holds (bit i: MouseCode i) for InputSystem::SetBlockedMouseButtons
	uint32_t UpdatePointer(const UIPointer& mouse, const std::vector<InputTouch>& touches, const glm::vec2& viewSize);
	// The controls on the screen are there from the next UpdatePointer on, or not (then nothing is held on them)
	void ShowTouchControls(bool shown) { m_TouchControlsShown = shown; }
	// Those held in this frame, for InputSystem::SetTouchControls
	const std::vector<InputTouchControl>& GetTouchControls() const { return m_TouchControls; }
	static bool SelfTestTouchControls();
	// The touch (InputTouch::Id) began on the UI, a control on the screen too, which has it until it ends
	bool IsTouchOnUI(int touch) const;

	// The frame's UI, before the scripts' OnUpdate: the selection, the presses, the clicks (GetClicks), the buttons' colors.
	// input: the game's actions (nullptr: none); unscaledFrameTime: the frame's real time
	void Update(const InputSystem* input, float unscaledFrameTime);
	const std::vector<Click>& GetClicks() const { return m_Clicks; }
	// The sliders the player changed in this frame, each once, with its new value
	const std::vector<ValueChange>& GetValueChanges() const { return m_ValueChanges; }
	// The drop-downs the player chose a new option of in this frame
	const std::vector<DropdownChange>& GetDropdownChanges() const { return m_DropdownChanges; }

	// The drop-down whose list is open (NoEntity: none). Open: false when it can't be selected now or has no options
	EntityID GetOpenDropdown() const { return m_OpenDropdown; }
	bool OpenDropdown(EntityID dropdown);
	void CloseDropdown();

	// The selected button or slider (NoEntity: none); Select(NoEntity) drops it. False: not a button or slider that can be
	// selected now (it isn't shown, or isn't Interactable)
	EntityID GetSelected() const { return m_Selected; }
	bool Select(EntityID button);
	// The element under the mouse that catches it (NoEntity: none), and whether there is one
	EntityID GetHovered() const { return m_Hovered; }
	bool IsPointerOverUI() const { return m_Hovered != NoEntity; }
	// The button pressed now (by the mouse or by UI_Submit), or the slider the mouse drags; NoEntity: none
	EntityID GetPressed() const;

private:
	const UIElementRect* FindElement(EntityID entity) const;
	// The topmost element under the point that catches the mouse
	const UIElementRect* HitTest(const glm::vec2& point) const;
	// The same for a finger: a button, slider or drop-down near it, when it is on none
	const UIElementRect* HitTestFinger(const glm::vec2& point) const;
	// The control on the screen an element is, or is on (its label), NoEntity: none; and the button a finger beside it means, else control
	EntityID FindTouchControl(EntityID element) const;
	EntityID FindNearTouchButton(const glm::vec2& point, EntityID control) const;
	void UpdateTouchControls(const std::vector<InputTouch>& touches);
	// The button, slider or drop-down an element belongs to: itself, else the nearest ancestor up to its canvas (NoEntity: none)
	EntityID FindSelectable(EntityID element) const;
	bool IsSelectable(EntityID entity) const;
	// UI_Navigate pushed: the selection moves, or a selected slider's value with left and right
	void Navigate(const glm::ivec2& direction);
	void MoveSelection(const glm::vec2& direction);
	// A slider's value from the player (reported once per frame when it changed)
	void SetSliderValue(EntityID entity, float value);
	void DragSlider();
	// The frame's mouse, keyboard and gamepad while a drop-down's list is open
	void UpdateOpenDropdown(const InputSystem* input, float unscaledFrameTime);
	void ChooseOption(int option);
	// UI_Navigate's direction now, and whether it moves this frame (a new push, or held past the repeat's delay)
	bool ReadNavigate(const InputSystem* input, float unscaledFrameTime, glm::ivec2& direction);
	void UpdateTints(float unscaledFrameTime);

	Scene* m_Scene = nullptr;
	bool m_HasNavigate = false, m_HasSubmit = false;
	UIDrawList m_Layout;  // this frame's (UpdatePointer and Update)
	glm::vec2 m_ViewSize = glm::vec2(0.0f);

	UIPointer m_Pointer;
	int m_PointerTouch = 0;            // the finger it is (InputTouch::Id; 0: the mouse)
	std::vector<int> m_TouchesOnUI;
	struct HeldControl
	{
		EntityID Control = NoEntity;
		int Touch = 0;
		glm::vec2 Base = glm::vec2(0.0f); // where the finger landed
		std::chrono::steady_clock::time_point Since; // and when
		bool Pushed = false;              // a stick: moved far enough to mean it (not a tap)
	};
	bool m_TouchControlsShown = false;
	std::vector<HeldControl> m_HeldControls;
	std::vector<InputTouchControl> m_TouchControls; // this frame's
	bool m_PointerMoved = false;
	uint32_t m_PreviousButtons = 0;
	uint32_t m_HeldButtons = 0;      // presses that began over the UI
	bool m_LeftPressed = false, m_LeftReleased = false; // this frame's (UpdatePointer to Update)

	EntityID m_Hovered = NoEntity;
	EntityID m_HoveredButton = NoEntity; // the button or slider m_Hovered belongs to
	EntityID m_Selected = NoEntity;
	bool m_SelectedByMouse = false;
	EntityID m_MousePressed = NoEntity;  // the left button went down on it
	EntityID m_SubmitPressed = NoEntity; // UI_Submit held on it
	EntityID m_DraggedSlider = NoEntity; // the left button went down on it and is held
	EntityID m_OpenDropdown = NoEntity;
	int m_DropdownPressedRow = -1;                   // the left button went down on this row of the open list

	glm::ivec2 m_NavigateDirection = glm::ivec2(0); // held now: one of four, or none
	float m_NavigateRepeat = 0.0f;                  // seconds until it moves again

	std::vector<Click> m_Clicks;
	std::vector<ValueChange> m_ValueChanges;
	std::vector<DropdownChange> m_DropdownChanges;
};
