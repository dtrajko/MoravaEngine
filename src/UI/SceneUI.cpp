#include "SceneUI.h"

#include "Scene/Scene.h"

#include "Core/Log.h"

#include "Input/InputSystem.h"

#include <algorithm>
#include <cmath>


// UI_Navigate held: the selection moves again after this long, then at this interval (seconds of real time)
static constexpr float s_NavigateRepeatDelay = 0.4f;
static constexpr float s_NavigateRepeatInterval = 0.12f;

// How far beside a button a finger still has it, as a part of the view's shorter side (on a phone held sideways about 3 mm)
static constexpr float s_FingerReach = 0.045f;
// A tap on a stick: lifted within this time (seconds), never pushed further than this
static constexpr double s_TapSeconds = 0.3;
static constexpr float s_TapPush = 0.2f;

void SceneUI::Start(Scene& scene, const InputMap& map)
{
	Stop();
	m_Scene = &scene;
	m_HasNavigate = map.Find(InputMap::UINavigateAction) != nullptr;
	m_HasSubmit = map.Find(InputMap::UISubmitAction) != nullptr;
	// No list open from an earlier run of the scene
	scene.Each<UIDropdownComponent>([](EntityID, UIDropdownComponent& dropdown) { dropdown.Expanded = false; });
	const bool selectables = scene.FindFirst<UIButtonComponent>() != NoEntity || scene.FindFirst<UISliderComponent>() != NoEntity ||
		scene.FindFirst<UIDropdownComponent>() != NoEntity;
	if (selectables && (!m_HasNavigate || !m_HasSubmit))
	{
		Log::GetLogger()->info("UI: the input map has no {0}: the buttons, sliders and drop-downs work with the mouse only (Project Settings: Input)",
			!m_HasNavigate && !m_HasSubmit ? "UI_Navigate and UI_Submit" : !m_HasNavigate ? "UI_Navigate" : "UI_Submit");
	}
}

void SceneUI::Stop()
{
	m_Scene = nullptr;
	m_Layout.Clear();
	m_Pointer = UIPointer();
	m_PointerMoved = false;
	m_PointerTouch = 0;
	m_TouchesOnUI.clear();
	m_HeldControls.clear();
	m_TouchControls.clear();
	m_TouchControlsShown = false;
	m_PreviousButtons = m_HeldButtons = 0;
	m_LeftPressed = m_LeftReleased = false;
	m_Hovered = m_HoveredButton = m_Selected = m_MousePressed = m_SubmitPressed = m_DraggedSlider = m_OpenDropdown = NoEntity;
	m_DropdownPressedRow = -1;
	m_SelectedByMouse = false;
	m_NavigateDirection = glm::ivec2(0);
	m_NavigateRepeat = 0.0f;
	m_Clicks.clear();
	m_ValueChanges.clear();
	m_DropdownChanges.clear();
}

uint32_t SceneUI::UpdatePointer(const UIPointer& mouse, const std::vector<InputTouch>& touches, const glm::vec2& viewSize)
{
	if (!m_Scene)
	{
		return 0;
	}
	m_ViewSize = viewSize;
	m_Scene->Each<UITouchControlComponent>([&](EntityID, UITouchControlComponent& control) { control.Shown = m_TouchControlsShown; });
	UILayout::Build(*m_Scene, viewSize, m_Layout, true);
	UpdateTouchControls(touches);

	// The finger that is the pointer until it is lifted, else the first new one on the UI, else the mouse
	const auto find = [&](int id)
	{
		return std::find_if(touches.begin(), touches.end(), [id](const InputTouch& touch) { return touch.Id == id; });
	};
	m_TouchesOnUI.erase(std::remove_if(m_TouchesOnUI.begin(), m_TouchesOnUI.end(), [&](int id) { return find(id) == touches.end(); }), m_TouchesOnUI.end());
	if (find(m_PointerTouch) == touches.end())
	{
		m_PointerTouch = 0;
	}
	for (const InputTouch& touch : touches)
	{
		if (touch.Phase == InputTouchPhase::Began && !IsTouchOnUI(touch.Id) && (m_OpenDropdown != NoEntity || HitTestFinger(touch.Position)))
		{
			m_TouchesOnUI.push_back(touch.Id);
			m_PointerTouch = m_PointerTouch == 0 ? touch.Id : m_PointerTouch;
		}
	}
	UIPointer pointer = mouse;
	if (m_PointerTouch != 0)
	{
		const InputTouch& finger = *find(m_PointerTouch);
		pointer.Inside = finger.Phase != InputTouchPhase::Canceled;
		pointer.Position = finger.Position;
		pointer.Buttons = pointer.Inside && finger.Phase != InputTouchPhase::Ended ? 1u : 0u;
	}

	m_PointerMoved = pointer.Inside != m_Pointer.Inside || (pointer.Inside && pointer.Position != m_Pointer.Position);
	// An open drop-down's list has every press (one outside it closes it)
	const bool overUI = pointer.Inside && (m_OpenDropdown != NoEntity || m_PointerTouch != 0 || HitTest(pointer.Position));
	const uint32_t pressed = pointer.Buttons & ~m_PreviousButtons;
	const uint32_t released = m_PreviousButtons & ~pointer.Buttons;
	// A press that begins over the UI is the UI's until its release
	m_HeldButtons = (m_HeldButtons & pointer.Buttons) | (overUI ? pressed : 0u);
	m_LeftPressed |= (pressed & 1u) != 0;
	m_LeftReleased |= (released & 1u) != 0;
	m_PreviousButtons = pointer.Buttons;
	m_Pointer = pointer;
	return m_HeldButtons;
}

void SceneUI::UpdateTouchControls(const std::vector<InputTouch>& touches)
{
	m_TouchControls.clear();
	// Given back: lifted, canceled, or the control isn't there any more
	m_HeldControls.erase(std::remove_if(m_HeldControls.begin(), m_HeldControls.end(), [&](const HeldControl& held)
	{
		const auto touch = std::find_if(touches.begin(), touches.end(), [&](const InputTouch& other) { return other.Id == held.Touch; });
		const bool isThere = FindElement(held.Control) != nullptr;
		if (isThere && touch != touches.end() && touch->Phase == InputTouchPhase::Ended && !held.Pushed &&
			std::chrono::duration<double>(std::chrono::steady_clock::now() - held.Since).count() < s_TapSeconds)
		{
			const UITouchControlComponent& control = m_Scene->Get<UITouchControlComponent>(held.Control);
			if (control.Kind != TouchControlKind::Button)
			{
				InputTouchControl tap;
				tap.Name = control.Control + "Tap";
				tap.Value.x = 1.0f;
				m_TouchControls.push_back(std::move(tap));
			}
		}
		return !isThere || touch == touches.end() || touch->Phase == InputTouchPhase::Ended || touch->Phase == InputTouchPhase::Canceled;
	}), m_HeldControls.end());

	for (const InputTouch& touch : touches)
	{
		if (touch.Phase != InputTouchPhase::Began || m_OpenDropdown != NoEntity)
		{
			continue;
		}
		const UIElementRect* hit = HitTestFinger(touch.Position);
		EntityID control = hit ? FindTouchControl(hit->Entity) : NoEntity;
		if (hit && control == NoEntity)
		{
			continue; // the rest of the UI has it
		}
		control = FindNearTouchButton(touch.Position, control);
		if (control == NoEntity)
		{
			continue;
		}
		m_TouchesOnUI.push_back(touch.Id);
		const auto isHeld = [&](const HeldControl& held) { return held.Control == control; };
		if (m_Scene->Get<UITouchControlComponent>(control).Kind == TouchControlKind::Button ||
			std::none_of(m_HeldControls.begin(), m_HeldControls.end(), isHeld))
		{
			m_HeldControls.push_back({ control, touch.Id, touch.Position, std::chrono::steady_clock::now() });
		}
	}

	m_Scene->Each<UITouchControlComponent>([](EntityID, UITouchControlComponent& control)
	{
		control.Held = false;
		control.Push = glm::vec2(0.0f);
	});
	for (HeldControl& held : m_HeldControls)
	{
		const InputTouch& touch = *std::find_if(touches.begin(), touches.end(), [&](const InputTouch& other) { return other.Id == held.Touch; });
		UITouchControlComponent& control = m_Scene->Get<UITouchControlComponent>(held.Control);
		InputTouchControl state;
		state.Name = control.Control;
		const auto setMotion = [&](InputTouchControl& area)
		{
			area.Value = glm::vec2(touch.Delta.x, -touch.Delta.y) * 1080.0f / std::max(std::min(m_ViewSize.x, m_ViewSize.y), 1.0f);
			area.Motion = true;
		};
		control.Held = true;
		control.Base = held.Base;
		const glm::vec2 way = (touch.Position - held.Base) / std::max(control.Radius * FindElement(held.Control)->Scale, 1.0f);
		held.Pushed |= glm::length(way) > s_TapPush;
		switch (control.Kind)
		{
			case TouchControlKind::Stick:
				control.Push = way / std::max(glm::length(way), 1.0f);
				state.Value = glm::vec2(control.Push.x, -control.Push.y);
				break;
			case TouchControlKind::LookArea:
				setMotion(state);
				break;
			case TouchControlKind::Button:
				state.Value.x = 1.0f;
				if (!control.DragControl.empty())
				{
					InputTouchControl area;
					area.Name = control.DragControl;
					setMotion(area);
					m_TouchControls.push_back(std::move(area));
				}
				break;
		}
		m_TouchControls.push_back(std::move(state));
	}
}

EntityID SceneUI::FindTouchControl(EntityID element) const
{
	for (EntityID id = element; id != NoEntity && !m_Scene->Has<UICanvasComponent>(id); id = m_Scene->GetParent(id))
	{
		if (m_Scene->Has<UITouchControlComponent>(id))
		{
			return id;
		}
	}
	return NoEntity;
}

EntityID SceneUI::FindNearTouchButton(const glm::vec2& point, EntityID control) const
{
	if (control != NoEntity && m_Scene->Get<UITouchControlComponent>(control).Kind == TouchControlKind::Button)
	{
		return control;
	}
	float nearest = std::min(m_ViewSize.x, m_ViewSize.y) * s_FingerReach;
	for (const UIElementRect& element : m_Layout.Elements)
	{
		const UITouchControlComponent* button = m_Scene->TryGet<UITouchControlComponent>(element.Entity);
		if (button && button->Kind == TouchControlKind::Button)
		{
			const glm::vec2 local = element.Transform.ToLocal(point);
			const float distance = glm::length(local - glm::clamp(local, element.Min, element.Max));
			if (distance < nearest)
			{
				nearest = distance;
				control = element.Entity;
			}
		}
	}
	return control;
}

bool SceneUI::SelfTestTouchControls()
{
	// A view of 1000 x 500 pixels: a stick on the left half, a look area on the right one with a jump button in its corner, and a
	// menu's button over the stick
	Scene scene;
	const EntityID canvas = scene.CreateEntity("Canvas");
	scene.Add<UICanvasComponent>(canvas).ReferenceResolution = glm::vec2(1000.0f, 500.0f);
	const auto add = [&](const char* name, const glm::vec2& min, const glm::vec2& size)
	{
		const EntityID entity = scene.CreateEntity(name, canvas);
		UIRectComponent& rect = scene.Add<UIRectComponent>(entity);
		rect.AnchorMin = rect.AnchorMax = rect.Pivot = glm::vec2(0.0f);
		rect.Position = min;
		rect.Size = size;
		return entity;
	};
	const auto addControl = [&](const char* name, TouchControlKind kind, const glm::vec2& min, const glm::vec2& size, const char* drag = "")
	{
		UITouchControlComponent& control = scene.Add<UITouchControlComponent>(add(name, min, size));
		control.Kind = kind;
		control.Control = name;
		control.Radius = 100.0f;
		control.DragControl = drag;
	};
	addControl("Stick", TouchControlKind::Stick, glm::vec2(0.0f), glm::vec2(500.0f, 500.0f));
	addControl("Look", TouchControlKind::LookArea, glm::vec2(500.0f, 0.0f), glm::vec2(500.0f, 500.0f));
	addControl("Jump", TouchControlKind::Button, glm::vec2(800.0f, 300.0f), glm::vec2(100.0f, 100.0f));
	addControl("Fire", TouchControlKind::Button, glm::vec2(600.0f, 300.0f), glm::vec2(100.0f, 100.0f), "Look");
	scene.Add<UIButtonComponent>(add("Menu", glm::vec2(0.0f), glm::vec2(100.0f, 50.0f)));

	SceneUI ui;
	ui.Start(scene, InputMap::Default());
	ui.ShowTouchControls(true);
	const auto finger = [](int id, InputTouchPhase phase, const glm::vec2& position, const glm::vec2& delta = glm::vec2(0.0f))
	{
		InputTouch touch;
		touch.Id = id;
		touch.Phase = phase;
		touch.Position = position;
		touch.Delta = delta;
		return touch;
	};
	const auto update = [&](const std::vector<InputTouch>& touches) { ui.UpdatePointer(UIPointer(), touches, glm::vec2(1000.0f, 500.0f)); };
	const auto is = [&](const char* name, const glm::vec2& value)
	{
		return std::any_of(ui.GetTouchControls().begin(), ui.GetTouchControls().end(), [&](const InputTouchControl& control)
		{
			return control.Name == name && glm::length(control.Value - value) < 0.001f;
		});
	};
	const char* failed = nullptr;
	const auto expect = [&](bool ok, const char* what) { failed = !ok && !failed ? what : failed; };

	update({ finger(1, InputTouchPhase::Began, glm::vec2(200.0f, 300.0f)), finger(2, InputTouchPhase::Began, glm::vec2(600.0f, 100.0f)) });
	expect(ui.GetTouchControls().size() == 2 && is("Stick", glm::vec2(0.0f)) && ui.IsTouchOnUI(1), "two fingers, a control each");
	update({ finger(1, InputTouchPhase::Moved, glm::vec2(200.0f, 250.0f)), finger(2, InputTouchPhase::Moved, glm::vec2(650.0f, 100.0f), glm::vec2(50.0f, 0.0f)),
		finger(3, InputTouchPhase::Began, glm::vec2(790.0f, 350.0f)) });
	expect(is("Stick", glm::vec2(0.0f, 0.5f)), "a stick pushed halfway up");
	expect(is("Look", glm::vec2(108.0f, 0.0f)), "a look area's motion");
	expect(is("Jump", glm::vec2(1.0f, 0.0f)), "a button just missed");
	update({ finger(1, InputTouchPhase::Moved, glm::vec2(900.0f, 300.0f)), finger(2, InputTouchPhase::Ended, glm::vec2(650.0f, 100.0f)),
		finger(3, InputTouchPhase::Ended, glm::vec2(790.0f, 350.0f)) });
	expect(ui.GetTouchControls().size() == 1 && is("Stick", glm::vec2(1.0f, 0.0f)), "a stick pushed past its edge, the other fingers lifted");
	update({ finger(1, InputTouchPhase::Ended, glm::vec2(900.0f, 300.0f)), finger(5, InputTouchPhase::Began, glm::vec2(200.0f, 300.0f)) });
	expect(!is("StickTap", glm::vec2(1.0f, 0.0f)) && is("Stick", glm::vec2(0.0f)), "a stick let go after a push is no tap");
	update({ finger(5, InputTouchPhase::Ended, glm::vec2(205.0f, 300.0f)) });
	expect(ui.GetTouchControls().size() == 1 && is("StickTap", glm::vec2(1.0f, 0.0f)), "a tap on a stick");
	update({ finger(1, InputTouchPhase::Began, glm::vec2(200.0f, 300.0f)) });
	expect(ui.GetTouchControls().size() == 1 && is("Stick", glm::vec2(0.0f)), "a tap lasts one frame");
	update({ finger(7, InputTouchPhase::Began, glm::vec2(600.0f, 100.0f)) });
	update({ finger(7, InputTouchPhase::Ended, glm::vec2(605.0f, 100.0f)), finger(8, InputTouchPhase::Began, glm::vec2(600.0f, 100.0f)) });
	expect(is("LookTap", glm::vec2(1.0f, 0.0f)), "a tap on a look area");
	update({ finger(8, InputTouchPhase::Moved, glm::vec2(650.0f, 100.0f), glm::vec2(50.0f, 0.0f)) });
	update({ finger(8, InputTouchPhase::Ended, glm::vec2(600.0f, 100.0f)) });
	expect(ui.GetTouchControls().empty(), "a finger that moved over a look area is no tap");
	update({ finger(1, InputTouchPhase::Began, glm::vec2(200.0f, 300.0f)) });
	update({ finger(1, InputTouchPhase::Stationary, glm::vec2(200.0f, 300.0f)), finger(6, InputTouchPhase::Began, glm::vec2(650.0f, 350.0f)) });
	update({ finger(1, InputTouchPhase::Stationary, glm::vec2(200.0f, 300.0f)), finger(6, InputTouchPhase::Moved, glm::vec2(700.0f, 350.0f), glm::vec2(50.0f, 0.0f)) });
	expect(is("Fire", glm::vec2(1.0f, 0.0f)) && is("Look", glm::vec2(108.0f, 0.0f)), "a button whose finger turns the view");
	update({ finger(1, InputTouchPhase::Stationary, glm::vec2(200.0f, 300.0f)) });
	ui.ShowTouchControls(false);
	update({ finger(1, InputTouchPhase::Stationary, glm::vec2(900.0f, 300.0f)) });
	expect(ui.GetTouchControls().empty(), "controls that are hidden");
	ui.ShowTouchControls(true);
	update({ finger(1, InputTouchPhase::Stationary, glm::vec2(900.0f, 300.0f)), finger(4, InputTouchPhase::Began, glm::vec2(50.0f, 25.0f)) });
	expect(ui.GetTouchControls().empty() && ui.IsTouchOnUI(4), "a menu's button over a stick");
	if (failed)
	{
		Log::GetLogger()->error("Touch controls self-test failed: {0}", failed);
		return false;
	}
	Log::GetLogger()->info("Touch controls self-test passed");
	return true;
}

bool SceneUI::IsTouchOnUI(int touch) const
{
	return std::find(m_TouchesOnUI.begin(), m_TouchesOnUI.end(), touch) != m_TouchesOnUI.end();
}

void SceneUI::Update(const InputSystem* input, float unscaledFrameTime)
{
	m_Clicks.clear();
	m_ValueChanges.clear();
	m_DropdownChanges.clear();
	if (!m_Scene)
	{
		return;
	}
	// Laid out again: the fixed steps' scripts may have opened a menu
	UILayout::Build(*m_Scene, m_ViewSize, m_Layout, true);
	if (m_OpenDropdown != NoEntity && !IsSelectable(m_OpenDropdown))
	{
		CloseDropdown(); // hidden, no longer Interactable, or gone
	}
	if (m_OpenDropdown != NoEntity)
	{
		UpdateOpenDropdown(input, unscaledFrameTime);
		UpdateTints(unscaledFrameTime);
		return;
	}
	// A click: a button's, or a drop-down opens
	auto click = [&](EntityID element)
	{
		if (m_Scene->Has<UIDropdownComponent>(element))
		{
			OpenDropdown(element);
		}
		else
		{
			m_Clicks.push_back({ element });
		}
	};

	const UIElementRect* hit = !m_Pointer.Inside ? nullptr : m_PointerTouch != 0 ? HitTestFinger(m_Pointer.Position) : HitTest(m_Pointer.Position);
	m_Hovered = hit ? hit->Entity : NoEntity;
	m_HoveredButton = hit ? FindSelectable(hit->Entity) : NoEntity;
	if (m_Selected != NoEntity && !IsSelectable(m_Selected))
	{
		m_Selected = NoEntity; // hidden, no longer Interactable, or gone
	}
	if (m_DraggedSlider != NoEntity && !IsSelectable(m_DraggedSlider))
	{
		m_DraggedSlider = NoEntity;
	}

	// The mouse: moving onto a button or slider selects it, off it drops what the mouse selected (not while it drags a
	// slider); a click is a press and a release over the same button; a press on a slider drags it
	const bool hoveringSelectable = m_HoveredButton != NoEntity && IsSelectable(m_HoveredButton);
	if ((m_PointerMoved || m_LeftPressed) && m_DraggedSlider == NoEntity)
	{
		if (hoveringSelectable)
		{
			m_Selected = m_HoveredButton;
			m_SelectedByMouse = true;
		}
		else if (m_SelectedByMouse)
		{
			m_Selected = NoEntity;
		}
	}
	if (m_LeftPressed)
	{
		const bool slider = hoveringSelectable && m_Scene->Has<UISliderComponent>(m_HoveredButton);
		m_MousePressed = hoveringSelectable && !slider ? m_HoveredButton : NoEntity;
		m_DraggedSlider = slider ? m_HoveredButton : NoEntity;
	}
	if (m_DraggedSlider != NoEntity)
	{
		DragSlider();
	}
	if (m_LeftReleased || !(m_Pointer.Buttons & 1u))
	{
		m_DraggedSlider = NoEntity;
	}
	if (m_LeftReleased)
	{
		if (m_MousePressed != NoEntity && m_MousePressed == m_HoveredButton && hoveringSelectable)
		{
			click(m_MousePressed);
		}
		m_MousePressed = NoEntity;
	}
	m_LeftPressed = m_LeftReleased = false;
	m_PointerMoved = false;

	// The keyboard and the gamepad
	glm::ivec2 direction(0);
	if (ReadNavigate(input, unscaledFrameTime, direction))
	{
		Navigate(direction);
	}
	if (input && input->IsEnabled() && m_HasSubmit)
	{
		const InputActionState& submit = input->Get(InputMap::UISubmitAction);
		const bool pressable = m_Selected != NoEntity && (m_Scene->Has<UIButtonComponent>(m_Selected) || m_Scene->Has<UIDropdownComponent>(m_Selected));
		if (submit.PressedThisFrame && pressable)
		{
			click(m_Selected);
			m_SubmitPressed = m_Selected;
		}
		if (!submit.Held)
		{
			m_SubmitPressed = NoEntity;
		}
	}
	UpdateTints(unscaledFrameTime);
}

bool SceneUI::ReadNavigate(const InputSystem* input, float unscaledFrameTime, glm::ivec2& direction)
{
	direction = glm::ivec2(0);
	if (!input || !input->IsEnabled() || !m_HasNavigate)
	{
		return false;
	}
	const glm::vec2 value = input->Get(InputMap::UINavigateAction).Value;
	if (glm::length(value) >= 0.5f)
	{
		// The stronger axis, in the view's directions (y down: up on the stick is -y)
		direction = std::abs(value.x) > std::abs(value.y) ? glm::ivec2(value.x > 0.0f ? 1 : -1, 0) : glm::ivec2(0, value.y > 0.0f ? -1 : 1);
	}
	bool moves = false;
	if (direction != glm::ivec2(0))
	{
		if (direction != m_NavigateDirection)
		{
			moves = true;
			m_NavigateRepeat = s_NavigateRepeatDelay;
		}
		else if ((m_NavigateRepeat -= unscaledFrameTime) <= 0.0f)
		{
			moves = true;
			m_NavigateRepeat = s_NavigateRepeatInterval;
		}
	}
	m_NavigateDirection = direction;
	return moves;
}

bool SceneUI::OpenDropdown(EntityID entity)
{
	UIDropdownComponent* dropdown = m_Scene ? m_Scene->TryGet<UIDropdownComponent>(entity) : nullptr;
	if (!dropdown || dropdown->Options.empty() || !IsSelectable(entity))
	{
		return false;
	}
	if (m_OpenDropdown != entity)
	{
		CloseDropdown();
	}
	m_OpenDropdown = entity;
	dropdown->Expanded = true;
	dropdown->HighlightedOption = dropdown->Constrain(dropdown->Value);
	m_Selected = entity;
	m_MousePressed = m_SubmitPressed = NoEntity;
	m_DropdownPressedRow = -1;
	return true;
}

void SceneUI::CloseDropdown()
{
	if (m_Scene && m_OpenDropdown != NoEntity)
	{
		if (UIDropdownComponent* dropdown = m_Scene->TryGet<UIDropdownComponent>(m_OpenDropdown))
		{
			dropdown->Expanded = false;
		}
	}
	m_OpenDropdown = NoEntity;
	m_DropdownPressedRow = -1;
}

void SceneUI::ChooseOption(int option)
{
	UIDropdownComponent* dropdown = m_Scene->TryGet<UIDropdownComponent>(m_OpenDropdown);
	if (dropdown && !dropdown->Options.empty())
	{
		option = dropdown->Constrain(option);
		const bool changed = option != dropdown->Constrain(dropdown->Value);
		dropdown->Value = option;
		if (changed)
		{
			m_DropdownChanges.push_back({ m_OpenDropdown, option });
		}
	}
	// The selection stays on the drop-down: the keyboard goes on from there
	m_Selected = m_OpenDropdown;
	m_SelectedByMouse = false;
	CloseDropdown();
}

void SceneUI::UpdateOpenDropdown(const InputSystem* input, float unscaledFrameTime)
{
	UIDropdownComponent* dropdown = m_Scene->TryGet<UIDropdownComponent>(m_OpenDropdown);
	const UIElementRect* element = FindElement(m_OpenDropdown);
	if (!dropdown || !element || dropdown->Options.empty())
	{
		CloseDropdown();
		return;
	}
	const UIDropdownListGeometry list = UILayout::GetDropdownList(*dropdown, element->Min, element->Max, m_ViewSize);
	const glm::vec2 point = element->Transform.ToLocal(m_Pointer.Position); // the list turns with its element
	const int row = m_Pointer.Inside ? list.RowAt(point) : -1;
	const bool onElement = m_Pointer.Inside && element->Contains(m_Pointer.Position);
	m_Hovered = m_HoveredButton = row >= 0 || onElement ? m_OpenDropdown : NoEntity;
	dropdown->HighlightedOption = dropdown->Constrain(dropdown->HighlightedOption);

	// The mouse: the row under it is highlighted; a press and a release on a row chooses it; a click on the drop-down
	// itself closes the list, a press anywhere else closes it at once (and does nothing more)
	if (m_PointerMoved && row >= 0)
	{
		dropdown->HighlightedOption = row;
	}
	const EntityID open = m_OpenDropdown;
	if (m_LeftPressed)
	{
		m_DropdownPressedRow = row >= 0 ? row : onElement ? -2 : -1;
		if (row < 0 && !onElement)
		{
			CloseDropdown();
		}
	}
	if (m_LeftReleased && m_OpenDropdown == open)
	{
		if (m_DropdownPressedRow >= 0 && row == m_DropdownPressedRow)
		{
			ChooseOption(row);
		}
		else if (m_DropdownPressedRow == -2 && onElement)
		{
			CloseDropdown();
		}
		m_DropdownPressedRow = -1;
	}
	m_LeftPressed = m_LeftReleased = false;
	m_PointerMoved = false;

	// The keyboard and the gamepad: up and down along the list (held, it repeats), UI_Submit chooses
	glm::ivec2 direction(0);
	if (ReadNavigate(input, unscaledFrameTime, direction) && direction.y != 0 && m_OpenDropdown == open)
	{
		dropdown->HighlightedOption = dropdown->Constrain(dropdown->HighlightedOption + direction.y);
	}
	if (input && input->IsEnabled() && m_HasSubmit)
	{
		const InputActionState& submit = input->Get(InputMap::UISubmitAction);
		if (submit.PressedThisFrame && m_OpenDropdown == open)
		{
			ChooseOption(dropdown->HighlightedOption);
			m_SubmitPressed = open;
		}
		if (!submit.Held)
		{
			m_SubmitPressed = NoEntity;
		}
	}
}

bool SceneUI::Select(EntityID entity)
{
	if (entity == NoEntity)
	{
		m_Selected = NoEntity;
		return true;
	}
	if (!IsSelectable(entity))
	{
		return false;
	}
	m_Selected = entity;
	m_SelectedByMouse = false;
	return true;
}

EntityID SceneUI::GetPressed() const
{
	if (m_SubmitPressed != NoEntity)
	{
		return m_SubmitPressed;
	}
	if (m_DraggedSlider != NoEntity)
	{
		return m_DraggedSlider;
	}
	return m_MousePressed != NoEntity && m_MousePressed == m_HoveredButton ? m_MousePressed : NoEntity;
}

const UIElementRect* SceneUI::FindElement(EntityID entity) const
{
	for (const UIElementRect& element : m_Layout.Elements)
	{
		if (element.Entity == entity)
		{
			return &element;
		}
	}
	return nullptr;
}

const UIElementRect* SceneUI::HitTest(const glm::vec2& point) const
{
	// The topmost: drawn last
	for (auto it = m_Layout.Elements.rbegin(); it != m_Layout.Elements.rend(); ++it)
	{
		const bool catches = m_Scene->Has<UIImageComponent>(it->Entity) || m_Scene->Has<UIButtonComponent>(it->Entity) ||
			m_Scene->Has<UISliderComponent>(it->Entity) || m_Scene->Has<UIDropdownComponent>(it->Entity) || m_Scene->Has<UITouchControlComponent>(it->Entity);
		if (catches && it->Contains(point))
		{
			return &*it;
		}
	}
	return nullptr;
}

const UIElementRect* SceneUI::HitTestFinger(const glm::vec2& point) const
{
	const UIElementRect* hit = HitTest(point);
	if (hit && FindSelectable(hit->Entity) != NoEntity)
	{
		return hit;
	}
	// Only what is drawn over the element hit: a menu's panel covers the buttons behind it
	float nearest = std::min(m_ViewSize.x, m_ViewSize.y) * s_FingerReach;
	for (size_t i = hit ? (size_t)(hit - m_Layout.Elements.data()) + 1 : 0; i < m_Layout.Elements.size(); i++)
	{
		const UIElementRect& element = m_Layout.Elements[i];
		if (FindSelectable(element.Entity) == element.Entity && IsSelectable(element.Entity))
		{
			const glm::vec2 local = element.Transform.ToLocal(point);
			const float distance = glm::length(local - glm::clamp(local, element.Min, element.Max));
			if (distance < nearest)
			{
				nearest = distance;
				hit = &element;
			}
		}
	}
	return hit;
}

EntityID SceneUI::FindSelectable(EntityID element) const
{
	for (EntityID id = element; id != NoEntity; id = m_Scene->GetParent(id))
	{
		if (m_Scene->Has<UIButtonComponent>(id) || m_Scene->Has<UISliderComponent>(id) || m_Scene->Has<UIDropdownComponent>(id))
		{
			return id;
		}
		if (m_Scene->Has<UICanvasComponent>(id))
		{
			break;
		}
	}
	return NoEntity;
}

bool SceneUI::IsSelectable(EntityID entity) const
{
	if (!m_Scene->Exists(entity))
	{
		return false;
	}
	const UIButtonComponent* button = m_Scene->TryGet<UIButtonComponent>(entity);
	const UISliderComponent* slider = m_Scene->TryGet<UISliderComponent>(entity);
	const UIDropdownComponent* dropdown = m_Scene->TryGet<UIDropdownComponent>(entity);
	if (!(button ? button->Interactable : slider ? slider->Interactable : dropdown && dropdown->Interactable))
	{
		return false;
	}
	// Shown: under a canvas, no hidden rectangle on the way (from the scene, not this frame's layout: a script may have
	// opened the menu and selected its first button in the same update)
	for (EntityID id = entity; id != NoEntity; id = m_Scene->GetParent(id))
	{
		const UIRectComponent* rect = m_Scene->TryGet<UIRectComponent>(id);
		if (rect && !rect->Visible)
		{
			return false;
		}
		if (m_Scene->Has<UICanvasComponent>(id))
		{
			return true;
		}
	}
	return false;
}

void SceneUI::Navigate(const glm::ivec2& direction)
{
	// A selected slider takes left and right: its value moves by its step, towards Max on the right
	if (direction.x != 0 && m_Selected != NoEntity)
	{
		if (const UISliderComponent* slider = m_Scene->TryGet<UISliderComponent>(m_Selected))
		{
			const float sign = slider->Max >= slider->Min ? 1.0f : -1.0f;
			SetSliderValue(m_Selected, slider->Constrain(slider->Value) + float(direction.x) * sign * slider->GetStep());
			return;
		}
	}
	MoveSelection(glm::vec2(direction));
}

void SceneUI::MoveSelection(const glm::vec2& direction)
{
	auto center = [](const UIElementRect& element) { return element.GetCenter(); };
	const UIElementRect* from = m_Selected != NoEntity ? FindElement(m_Selected) : nullptr;

	const UIElementRect* best = nullptr;
	float bestScore = 0.0f;
	for (const UIElementRect& element : m_Layout.Elements)
	{
		if (element.Entity == m_Selected || !IsSelectable(element.Entity))
		{
			continue;
		}
		float score = 0.0f;
		if (from)
		{
			// Ahead in the direction, nearest, and off its line counting double: the button below, not the one below and aside
			const glm::vec2 offset = center(element) - center(*from);
			const float along = glm::dot(offset, direction);
			if (along < 1.0f)
			{
				continue;
			}
			score = along + 2.0f * glm::length(offset - along * direction);
		}
		else
		{
			// Nothing selected: the top-left button (a menu's first)
			const glm::vec2 c = center(element);
			score = c.y * 4.0f + c.x;
		}
		if (!best || score < bestScore)
		{
			best = &element;
			bestScore = score;
		}
	}
	if (best)
	{
		m_Selected = best->Entity;
		m_SelectedByMouse = false;
	}
}

void SceneUI::SetSliderValue(EntityID entity, float value)
{
	UISliderComponent* slider = m_Scene->TryGet<UISliderComponent>(entity);
	if (!slider)
	{
		return;
	}
	value = slider->Constrain(value);
	if (value == slider->Value)
	{
		return;
	}
	slider->Value = value;
	for (ValueChange& change : m_ValueChanges)
	{
		if (change.Slider == entity)
		{
			change.Value = value; // once per frame, with the last value
			return;
		}
	}
	m_ValueChanges.push_back({ entity, value });
}

void SceneUI::DragSlider()
{
	const UISliderComponent* slider = m_Scene->TryGet<UISliderComponent>(m_DraggedSlider);
	const UIElementRect* element = FindElement(m_DraggedSlider);
	if (!slider || !element)
	{
		return;
	}
	// The mouse's x along the handle's travel (beyond its ends: the end)
	const UISliderGeometry geometry = UILayout::GetSliderGeometry(*slider, element->Min, element->Max, element->Scale);
	const float travel = geometry.TravelMax - geometry.TravelMin;
	const float x = element->Transform.ToLocal(m_Pointer.Position).x; // along the slider when it is turned
	const float t = travel > 0.0f ? glm::clamp((x - geometry.TravelMin) / travel, 0.0f, 1.0f) : 0.0f;
	SetSliderValue(m_DraggedSlider, slider->Min + (slider->Max - slider->Min) * t);
}

// A button's or a slider's color of its state, faded over its FadeDuration
template<typename T>
static void FadeTint(T& component, bool pressed, bool selected, float unscaledFrameTime)
{
	const glm::vec4 target = !component.Interactable ? component.Disabled : pressed ? component.Pressed :
		selected ? component.Highlighted : component.Normal;
	if (!component.TintSet || component.FadeDuration <= 0.0f)
	{
		component.Tint = target;
		component.TintSet = true;
		return;
	}
	// Most of the way there in FadeDuration seconds, whatever the frame rate
	const float k = 1.0f - std::exp(-3.0f * unscaledFrameTime / component.FadeDuration);
	component.Tint += (target - component.Tint) * k;
}

void SceneUI::UpdateTints(float unscaledFrameTime)
{
	const EntityID pressed = GetPressed();
	m_Scene->Each<UIButtonComponent>([&](EntityID entity, UIButtonComponent& button)
	{
		FadeTint(button, entity == pressed, entity == m_Selected, unscaledFrameTime);
	});
	m_Scene->Each<UISliderComponent>([&](EntityID entity, UISliderComponent& slider)
	{
		FadeTint(slider, entity == pressed, entity == m_Selected, unscaledFrameTime);
	});
	m_Scene->Each<UIDropdownComponent>([&](EntityID entity, UIDropdownComponent& dropdown)
	{
		FadeTint(dropdown, entity == pressed, entity == m_Selected || entity == m_OpenDropdown, unscaledFrameTime);
	});
}
