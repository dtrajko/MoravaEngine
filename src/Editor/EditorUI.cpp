// The game UI in the editor (docs/engine/Game_Engine_Runtime_Guide.html, 7.1 to 7.3): adding canvases and elements, the
// Inspector's UI section (canvas, rectangle with anchor presets, text, image, button), and selecting and dragging elements
// in the viewport. The layout is UI/UILayout's, at the viewport's size, as the renderer draws it.


#include "UI/UIFont.h"
#include "UI/UILayout.h"

#include "Project/Project.h"

#include "Scripting/ScriptHost.h"

#include "Core/FileDialogs.h"
#include "Core/Log.h"
#include "Core/ResourceManager.h"
#include "Core/Util.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>
#include <unordered_map>


#include "EditorState.h"


static const char* s_FontExtensions = "ttf,otf";
static const char* s_ImageExtensions = "png,jpg,jpeg,tga,bmp,mrtex";

// The viewport's size in pixels, as the renderer lays the UI out (the Viewport panel's image)
static glm::vec2 s_UIViewSize = glm::vec2(1280.0f, 720.0f);

// An element being dragged in the viewport: where the mouse and the element were when it started
static EntityID s_DraggedElement = NoEntity;
static glm::vec2 s_DragStartMouse = glm::vec2(0.0f);
static glm::vec2 s_DragStartPosition = glm::vec2(0.0f);
static float s_DragScale = 1.0f;
static glm::mat2 s_DragParentBasis = glm::mat2(1.0f);

static bool HasExtension(const std::filesystem::path& path, std::initializer_list<const char*> extensions)
{
	std::string extension = path.extension().u8string();
	std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return std::any_of(extensions.begin(), extensions.end(), [&](const char* e) { return extension == e; });
}

static const UIElementRect* FindElementRect(const UIDrawList& list, EntityID entity)
{
	for (const UIElementRect& element : list.Elements)
	{
		if (element.Entity == entity)
		{
			return &element;
		}
	}
	return nullptr;
}

// ---- Adding

// Where a new element goes: under the selected UI entity, else under the scene's first canvas, else under a new canvas
static EntityID GetUIParentForNewElement()
{
	const EntityID selected = s_EditorSelection.GetPrimary();
	const EntityKind kind = s_Scene.Exists(selected) ? GetEntityKind(selected) : EntityKind::Empty;
	if (kind == EntityKind::UICanvas || kind == EntityKind::UIElement)
	{
		return selected;
	}
	const EntityID canvas = s_Scene.FindFirst<UICanvasComponent>();
	if (canvas != NoEntity)
	{
		return canvas;
	}
	const EntityID created = s_Scene.CreateEntity("Canvas");
	s_Scene.Add<UICanvasComponent>(created);
	return created;
}

EntityID AddUIEntity(UIEntityPreset preset)
{
	if (preset == UIEntityPreset::Canvas)
	{
		const EntityID canvas = s_Scene.CreateEntity("Canvas");
		s_Scene.Add<UICanvasComponent>(canvas);
		s_EditorSelection.SetPrimary(canvas);
		return canvas;
	}
	const EntityID parent = GetUIParentForNewElement();
	const char* names[] = { "Canvas", "Panel", "Text", "Image", "Button", "Slider", "Dropdown", "Touch Control" };
	const EntityID entity = s_Scene.CreateEntity(names[(int)preset], parent);
	UIRectComponent& rect = s_Scene.Add<UIRectComponent>(entity);
	switch (preset)
	{
		case UIEntityPreset::Panel:
			rect.Size = glm::vec2(480.0f, 320.0f);
			s_Scene.Add<UIImageComponent>(entity).Color = glm::vec4(0.05f, 0.05f, 0.08f, 0.7f);
			break;
		case UIEntityPreset::Text:
			rect.Size = glm::vec2(480.0f, 60.0f);
			s_Scene.Add<UITextComponent>(entity);
			break;
		case UIEntityPreset::Image:
			rect.Size = glm::vec2(200.0f, 200.0f);
			s_Scene.Add<UIImageComponent>(entity);
			break;
		case UIEntityPreset::Button:
		{
			// Its image is its background (tinted by its state), its label a stretched child
			rect.Size = glm::vec2(320.0f, 72.0f);
			s_Scene.Add<UIImageComponent>(entity).Color = glm::vec4(0.16f, 0.42f, 0.78f, 1.0f);
			s_Scene.Add<UIButtonComponent>(entity);
			const EntityID label = s_Scene.CreateEntity("Label", entity);
			UIRectComponent& labelRect = s_Scene.Add<UIRectComponent>(label);
			labelRect.AnchorMin = glm::vec2(0.0f);
			labelRect.AnchorMax = glm::vec2(1.0f);
			labelRect.Size = glm::vec2(0.0f);
			UITextComponent& text = s_Scene.Add<UITextComponent>(label);
			text.Text = "Button";
			text.Size = 34.0f;
			break;
		}
		case UIEntityPreset::Slider:
			// Its image is its track; the slider draws the fill and the handle over it
			rect.Size = glm::vec2(400.0f, 16.0f);
			s_Scene.Add<UIImageComponent>(entity).Color = glm::vec4(0.12f, 0.13f, 0.17f, 0.9f);
			s_Scene.Add<UISliderComponent>(entity);
			break;
		case UIEntityPreset::Dropdown:
		{
			// Its image is its background (tinted by its state), its text the style of the chosen option
			rect.Size = glm::vec2(400.0f, 64.0f);
			s_Scene.Add<UIImageComponent>(entity).Color = glm::vec4(0.16f, 0.42f, 0.78f, 1.0f);
			UIDropdownComponent& dropdown = s_Scene.Add<UIDropdownComponent>(entity);
			dropdown.Options = { "Option A", "Option B", "Option C" };
			UITextComponent& text = s_Scene.Add<UITextComponent>(entity);
			text.Size = 34.0f;
			text.Align = UITextAlign::Left;
			break;
		}
		case UIEntityPreset::TouchControl:
			rect.AnchorMin = rect.AnchorMax = rect.Pivot = glm::vec2(0.0f, 1.0f);
			rect.Size = glm::vec2(700.0f, 600.0f);
			s_Scene.Add<UITouchControlComponent>(entity);
			break;
		default:
			break;
	}
	s_EditorSelection.SetPrimary(entity);
	return entity;
}

// ---- The Inspector

bool FileControls(const char* id, const char* label, std::string& path, const char* emptyText, const char* filterName,
	const char* extensions, std::initializer_list<const char*> dottedExtensions, const char* tooltip)
{
	ImGui::PushID(id);
	bool changed = false;
	const std::string shown = path.empty() ? std::string(emptyText) : ProjectPaths::ToStored(path);
	ImGui::SetNextItemWidth(-120.0f);
	ImGui::BeginDisabled(true);
	char buffer[512] = {};
	snprintf(buffer, sizeof(buffer), "%s", shown.c_str());
	ImGui::InputText("##Path", buffer, sizeof(buffer), ImGuiInputTextFlags_ReadOnly);
	ImGui::EndDisabled();
	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
		{
			std::error_code error;
			const std::filesystem::path dropped = std::filesystem::absolute(std::filesystem::u8path(Util::to_str((const wchar_t*)payload->Data)), error);
			if (HasExtension(dropped, dottedExtensions))
			{
				path = dropped.lexically_normal().generic_u8string();
				changed = true;
			}
			else
			{
				ShowNotification(std::string("Not a file of this kind: ") + extensions, true);
			}
		}
		ImGui::EndDragDropTarget();
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s\n%s", path.empty() ? emptyText : path.c_str(), tooltip);
	}
	ImGui::SameLine();
	if (ImGui::Button("..."))
	{
		const std::string file = FileDialogs::OpenFile({ { filterName, extensions } }, GetAssetFolderForDialog());
		if (!file.empty())
		{
			path = std::filesystem::u8path(file).lexically_normal().generic_u8string();
			changed = true;
		}
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(path.empty());
	if (ImGui::Button("X"))
	{
		path.clear();
		changed = true;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextUnformatted(label);
	ImGui::PopID();
	return changed;
}

static void CanvasControls(EntityID entity)
{
	UICanvasComponent& canvas = s_Scene.Get<UICanvasComponent>(entity);
	ImGui::DragFloat2("Reference Resolution", &canvas.ReferenceResolution.x, 1.0f, 1.0f, 16384.0f, "%.0f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The screen size the UI is laid out for, in its own pixels (the elements' Position and Size).\n"
			"On another screen everything is scaled, as Match says.");
	}
	ImGui::SliderFloat("Match", &canvas.MatchWidthOrHeight, 0.0f, 1.0f, "%.2f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("How the UI scales with the screen: 0 = with its width, 1 = with its height,\n"
			"0.5 = in between (a wider or a taller window changes the size equally)");
	}
	ImGui::InputInt("Sort Order", &canvas.SortOrder);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Canvases with a higher number are drawn over the others (a pause menu over the HUD)");
	}
	ImGui::TextDisabled("Scale now: %.3f (viewport %.0f x %.0f)", UILayout::GetCanvasScale(canvas, s_UIViewSize), s_UIViewSize.x, s_UIViewSize.y);
}

// The anchor presets: a 4 x 4 grid (rows: top, middle, bottom, stretched vertically; columns: left, center, right,
// stretched horizontally). Each button draws its anchors in a small parent rectangle
static bool AnchorPresetButton(int row, int column, bool current)
{
	const float size = 26.0f;
	ImGui::PushID(row * 4 + column);
	const bool pressed = ImGui::InvisibleButton("##Preset", ImVec2(size, size));
	const ImVec2 min = ImGui::GetItemRectMin();
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImU32 frame = ImGui::GetColorU32(current ? ImGuiCol_ButtonActive : ImGui::IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_Button);
	drawList->AddRectFilled(min, ImVec2(min.x + size, min.y + size), frame, 3.0f);
	const ImVec2 innerMin(min.x + 6.0f, min.y + 6.0f);
	const float inner = size - 12.0f;
	drawList->AddRect(innerMin, ImVec2(innerMin.x + inner, innerMin.y + inner), IM_COL32(200, 200, 200, 160));
	const ImU32 anchor = IM_COL32(255, 150, 40, 255);
	const float positions[3] = { 0.0f, 0.5f, 1.0f };
	if (row < 3 && column < 3)
	{
		const ImVec2 point(innerMin.x + positions[column] * inner, innerMin.y + positions[row] * inner);
		drawList->AddRectFilled(ImVec2(point.x - 2.5f, point.y - 2.5f), ImVec2(point.x + 2.5f, point.y + 2.5f), anchor);
	}
	else if (row == 3 && column == 3)
	{
		drawList->AddRect(ImVec2(innerMin.x - 2.0f, innerMin.y - 2.0f), ImVec2(innerMin.x + inner + 2.0f, innerMin.y + inner + 2.0f), anchor, 0.0f, 0, 2.0f);
	}
	else if (row == 3)
	{
		const float x = innerMin.x + positions[column] * inner;
		drawList->AddLine(ImVec2(x, innerMin.y - 3.0f), ImVec2(x, innerMin.y + inner + 3.0f), anchor, 2.0f);
	}
	else
	{
		const float y = innerMin.y + positions[row] * inner;
		drawList->AddLine(ImVec2(innerMin.x - 3.0f, y), ImVec2(innerMin.x + inner + 3.0f, y), anchor, 2.0f);
	}
	ImGui::PopID();
	return pressed;
}

// New anchors (and the pivot that goes with them), keeping the element where it is on the screen: Position and Size are
// worked out again from its current rectangle. moveThere: instead, to the anchor point (no offset), filling the stretched
// directions
static void ApplyAnchorPreset(UIRectComponent& rect, const UIElementRect* placed, glm::vec2 anchorMin, glm::vec2 anchorMax, bool moveThere)
{
	glm::vec2 pivot = rect.Pivot;
	for (int axis = 0; axis < 2; axis++)
	{
		pivot[axis] = anchorMin[axis] == anchorMax[axis] ? anchorMin[axis] : 0.5f;
	}
	if (moveThere || !placed || placed->Scale <= 0.0f)
	{
		for (int axis = 0; axis < 2; axis++)
		{
			const bool stretched = anchorMin[axis] != anchorMax[axis];
			const bool wasStretched = rect.AnchorMin[axis] != rect.AnchorMax[axis];
			if (stretched)
			{
				rect.Size[axis] = 0.0f;
			}
			else if (wasStretched && placed && placed->Scale > 0.0f)
			{
				rect.Size[axis] = (placed->Max[axis] - placed->Min[axis]) / placed->Scale; // the size it had on the screen
			}
		}
		if (moveThere)
		{
			rect.Position = glm::vec2(0.0f);
		}
	}
	else
	{
		const glm::vec2 parentSize = placed->ParentMax - placed->ParentMin;
		const glm::vec2 anchorMinPixels = placed->ParentMin + anchorMin * parentSize;
		const glm::vec2 anchorMaxPixels = placed->ParentMin + anchorMax * parentSize;
		const glm::vec2 sizePixels = placed->Max - placed->Min;
		rect.Size = (sizePixels - (anchorMaxPixels - anchorMinPixels)) / placed->Scale;
		const glm::vec2 pivotPixels = placed->Min + pivot * sizePixels;
		rect.Position = (pivotPixels - (anchorMinPixels + (anchorMaxPixels - anchorMinPixels) * pivot)) / placed->Scale;
	}
	rect.AnchorMin = anchorMin;
	rect.AnchorMax = anchorMax;
	rect.Pivot = pivot;
}

static void RectControls(EntityID entity, const UIDrawList& layout)
{
	UIRectComponent& rect = s_Scene.Get<UIRectComponent>(entity);
	const UIElementRect* placed = FindElementRect(layout, entity);

	ImGui::Checkbox("Visible", &rect.Visible);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Off hides the element and everything under it (a closed menu). Scripts: GetComponent<UIRect>().Visible");
	}

	// The presets
	const float points[3] = { 0.0f, 0.5f, 1.0f };
	ImGui::TextDisabled("Anchors");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Where in its parent the element is held. A point: it keeps its size and stays at Position from\n"
			"that point (a score in the top-left corner stays there in any window). Stretched: it grows with the parent.\n"
			"A preset keeps the element where it is; with Ctrl or Shift it also moves there (and fills the stretched sides).");
	}
	const bool moveThere = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
	for (int row = 0; row < 4; row++)
	{
		for (int column = 0; column < 4; column++)
		{
			const glm::vec2 anchorMin(column < 3 ? points[column] : 0.0f, row < 3 ? points[row] : 0.0f);
			const glm::vec2 anchorMax(column < 3 ? points[column] : 1.0f, row < 3 ? points[row] : 1.0f);
			if (column > 0)
			{
				ImGui::SameLine(0.0f, 3.0f);
			}
			if (AnchorPresetButton(row, column, rect.AnchorMin == anchorMin && rect.AnchorMax == anchorMax))
			{
				ApplyAnchorPreset(rect, placed, anchorMin, anchorMax, moveThere);
			}
			if (ImGui::IsItemHovered())
			{
				const char* rows[4] = { "top", "middle", "bottom", "stretched top to bottom" };
				const char* columns[4] = { "left", "center", "right", "stretched left to right" };
				ImGui::SetTooltip("%s, %s%s", rows[row], columns[column], moveThere ? " (moves there)" : "");
			}
		}
	}

	ImGui::DragFloat2("Anchor Min", &rect.AnchorMin.x, 0.005f, 0.0f, 1.0f, "%.3f");
	ImGui::DragFloat2("Anchor Max", &rect.AnchorMax.x, 0.005f, 0.0f, 1.0f, "%.3f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Points of the parent's rectangle, (0, 0) top-left to (1, 1) bottom-right. Equal: a point;\n"
			"apart: the element stretches between them");
	}
	ImGui::DragFloat2("Pivot", &rect.Pivot.x, 0.005f, 0.0f, 1.0f, "%.3f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The element's own point that Position places, and that it grows from: (0.5, 0.5) its center");
	}
	ImGui::DragFloat2("Position", &rect.Position.x, 1.0f, 0.0f, 0.0f, "%.1f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("From the anchors to the pivot, in the canvas's reference pixels (x right, y down).\n"
			"Drag the element in the viewport to move it.");
	}
	ImGui::DragFloat2("Size", &rect.Size.x, 1.0f, 0.0f, 0.0f, "%.1f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Reference pixels. Stretched sides: added to the span between the anchors (0: exactly the span,\n"
			"-20: 10 short of each edge)");
	}
	ImGui::DragFloat("Rotation", &rect.Rotation, 0.5f, -360.0f, 360.0f, "%.1f deg");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Turns the element and its children around its pivot, clockwise on the screen (a dial's needle).\n"
			"The mouse finds it where it is drawn. Scripts: GetComponent<UIRect>().Rotation");
	}
	if (placed)
	{
		ImGui::TextDisabled("On the screen: %.0f, %.0f, %.0f x %.0f pixels", placed->Min.x, placed->Min.y, placed->Max.x - placed->Min.x,
			placed->Max.y - placed->Min.y);
	}
	else
	{
		ImGui::TextDisabled(UILayout::FindCanvas(s_Scene, entity) == NoEntity ? "Not drawn: it isn't under a canvas" : "Not drawn: hidden");
	}
}

static void FontAtlasView(const UIFont& font)
{
	if (!ImGui::TreeNode("Font Atlas"))
	{
		return;
	}
	ImGui::TextDisabled("%u x %u texels, %.0f per em, distance range %.0f, %s", font.GetAtlasWidth(), font.GetAtlasHeight(), font.GetEmSize(),
		font.GetDistanceRange(), font.WasMadeNow() ? "made this session" : "from the cache");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Each glyph as a multi-channel signed distance field: every texel holds the distance to the glyph's\n"
			"outline in red, green and blue, each for a different set of its edges. Their median is the true distance,\n"
			"so corners stay sharp. The shader turns the distance into coverage: text is crisp at any size from this one image.\n"
			"Made by msdf-atlas-gen on first use and kept in a cache file (Library/FontCache of the project).");
	}
	if (Ref<Texture2D> atlas = font.GetAtlas()) // GetImTextureID registers it with ImGui: not const
	{
		const float width = std::min(ImGui::GetContentRegionAvail().x, (float)font.GetAtlasWidth());
		const float height = width * (float)font.GetAtlasHeight() / (float)std::max(font.GetAtlasWidth(), 1u);
		ImGui::Image((ImTextureID)atlas->GetImTextureID(), ImVec2(width, height));
	}
	ImGui::TreePop();
}

static void TextControls(UITextComponent& text)
{
	char buffer[4096] = {};
	snprintf(buffer, sizeof(buffer), "%s", text.Text.c_str());
	if (ImGui::InputTextMultiline("##Text", buffer, sizeof(buffer), ImVec2(-1.0f, ImGui::GetTextLineHeight() * 3.5f)))
	{
		text.Text = buffer;
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The text (Enter starts a new line). Scripts: GetComponent<UIText>().Text = $\"Score {score}\"");
	}
	FileControls("Font", "Font", text.Font, "(the engine's font: Open Sans)", "Font", s_FontExtensions, { ".ttf", ".otf" },
		"A TrueType or OpenType font. Drop one from the Content Browser here, or choose one with ...");
	ImGui::DragFloat("Size##TextSize", &text.Size, 0.25f, 1.0f, 1000.0f, "%.1f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The font's em size in the canvas's reference pixels (capital letters are about 0.7 of it)");
	}
	ImGui::ColorEdit4("Color##TextColor", &text.Color.x);
	int align = (int)text.Align;
	if (ImGui::Combo("Align", &align, "Left\0Center\0Right\0"))
	{
		text.Align = (UITextAlign)align;
	}
	int verticalAlign = (int)text.VerticalAlign;
	if (ImGui::Combo("Vertical Align", &verticalAlign, "Top\0Middle\0Bottom\0"))
	{
		text.VerticalAlign = (UITextVerticalAlign)verticalAlign;
	}
	ImGui::Checkbox("Wrap", &text.Wrap);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Lines are also broken between words where they would leave the rectangle");
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(120.0f);
	ImGui::DragFloat("Line Spacing", &text.LineSpacing, 0.01f, 0.5f, 3.0f, "%.2f");
	ImGui::DragFloat("Outline", &text.OutlineWidth, 0.05f, 0.0f, 16.0f, "%.2f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("An outline round the letters, this many reference pixels wide (0: none): text that stays readable\n"
			"on any background. At most about an eighth of the text's size.");
	}
	ImGui::ColorEdit4("Outline Color", &text.OutlineColor.x);
	ImGui::ColorEdit4("Shadow Color", &text.ShadowColor.x);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("A shadow under the letters (alpha 0: none), Shadow Offset reference pixels away (y down),\n"
			"Shadow Softness pixels soft, as wide as the outline");
	}
	ImGui::DragFloat2("Shadow Offset", &text.ShadowOffset.x, 0.1f, -32.0f, 32.0f, "%.1f");
	ImGui::DragFloat("Shadow Softness", &text.ShadowSoftness, 0.05f, 1.0f, 16.0f, "%.2f");
	if (const std::shared_ptr<UIFont> font = UIFont::Get(text.Font))
	{
		FontAtlasView(*font);
	}
	else
	{
		ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.3f, 1.0f), "The font can't be read (the log says why): nothing is drawn");
	}
}

static void ImageControls(EntityID entity, UIImageComponent& image)
{
	if (FileControls("Texture", "Texture", image.Texture, "(none: a plain rectangle)", "Image", s_ImageExtensions,
		{ ".png", ".jpg", ".jpeg", ".tga", ".bmp", ".mrtex" }, "A picture for the rectangle (or a render texture: what a camera draws into it). Drop one from the Content Browser here, or choose one with ..."))
	{
		UILayout::ClearImageCache(); // a file that couldn't be read before is tried again
	}
	ImGui::ColorEdit4("Color##ImageColor", &image.Color.x);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Multiplies the texture (white: as it is); without a texture, the rectangle's color.\n"
			"Alpha below 1 lets the game show through.");
	}
	UIRectComponent* rect = s_Scene.TryGet<UIRectComponent>(entity);
	ImGui::BeginDisabled(image.Texture.empty() || !rect);
	if (ImGui::Button("Native Size"))
	{
		Ref<Texture2D> texture = ResourceManager::LoadTexture2D(image.Texture, false);
		if (texture && texture->Loaded() && rect)
		{
			rect->Size = glm::vec2((float)texture->GetWidth(), (float)texture->GetHeight());
		}
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("Size = the texture's own size in pixels (one texel per reference pixel)");
	}
}

static std::string ButtonTargetLabel(EntityID target, const char* what = "button")
{
	if (target == NoEntity)
	{
		return std::string("(the ") + what + ", else a parent up to the canvas)";
	}
	const NameComponent* name = s_Scene.TryGet<NameComponent>(target);
	return name ? name->Name : "(missing)";
}

// The entities with a script, in the Scene Hierarchy's order, indented by depth
static void ButtonTargetChoices(const std::vector<EntityID>& entities, int depth, EntityID& target)
{
	for (EntityID entity : entities)
	{
		if (const ScriptComponent* script = s_Scene.TryGet<ScriptComponent>(entity))
		{
			const std::string label = std::string(depth * 2, ' ') + s_Scene.Get<NameComponent>(entity).Name + "  (" + script->ClassName + ")";
			ImGui::PushID((int)(entity & 0x7fffffff));
			if (ImGui::Selectable(label.c_str(), entity == target))
			{
				target = entity;
			}
			ImGui::PopID();
		}
		ButtonTargetChoices(s_Scene.GetChildren(entity), depth + 1, target);
	}
}

// ---- Who handles a UI element's event: the On Click / On Value Changed section's "Handled in code"

// A UI event as the sections name it: a button's Clicked (0), a slider's (1) or a drop-down's (2) ValueChanged
struct UIEventKind
{
	int Kind;               // ScriptHost::UIListener::Event, and DescribeMethods' parameters
	const char* What;       // "button"
	const char* EventName;  // "Clicked"
	const char* Happening;  // "click"
};

// The listeners each scene's UI had when Play stopped or the game loaded another scene, with their entities' names then
struct SeenUIListener
{
	ScriptHost::UIListener Listener;
	std::string EntityName;
};
static std::unordered_map<std::string, std::unordered_map<EntityID, std::vector<SeenUIListener>>> s_SeenUIListeners;

void RememberUIListeners(const std::string& scenePath)
{
	std::unordered_map<EntityID, std::vector<SeenUIListener>>& scene = s_SeenUIListeners[scenePath];
	scene.clear();
	for (const ScriptHost::UIListener& listener : ScriptHost::DescribeUIListeners())
	{
		const NameComponent* name = listener.Entity != NoEntity ? s_Scene.TryGet<NameComponent>(listener.Entity) : nullptr;
		scene[listener.Element].push_back({ listener, name ? name->Name : std::string() });
	}
	if (!scene.empty())
	{
		size_t count = 0;
		for (const auto& element : scene)
		{
			count += element.second.size();
		}
		Log::GetLogger()->info("UI: {0} listener(s) of {1} element(s) in code remembered for the Inspector ('{2}')", count, scene.size(),
			std::filesystem::u8path(scenePath).filename().u8string());
	}
}

// What a class's .cs file says about a field's event (FindScriptEventSubscription), read again at most every two seconds:
// the Inspector is drawn each frame
struct CodeSubscription
{
	bool Found = false;
	std::string Method; // empty: a lambda
	std::string File;
	int Line = 0;
	double ReadAt = -1.0;
};
static std::unordered_map<std::string, CodeSubscription> s_CodeSubscriptions;

static const CodeSubscription& FindCodeSubscription(const std::string& className, const std::string& field, const char* eventName)
{
	CodeSubscription& found = s_CodeSubscriptions[className + "\n" + field + "\n" + eventName];
	if (found.ReadAt < 0.0 || ImGui::GetTime() - found.ReadAt > 2.0)
	{
		found.ReadAt = ImGui::GetTime();
		found.Found = FindScriptEventSubscription(className, field, eventName, found.Method, found.File, found.Line);
	}
	return found;
}

static std::string ShortClassName(const std::string& className)
{
	const size_t dot = className.rfind('.');
	return dot == std::string::npos ? className : className.substr(dot + 1);
}

// A small Edit button opening the class's file at a member (or at a line already known)
static void EditCodeButton(const char* id, const std::string& className, const std::string& member, const std::string& knownFile = std::string(), int knownLine = 0)
{
	ImGui::SameLine();
	ImGui::PushID(id);
	if (ImGui::SmallButton("Edit"))
	{
		std::string file = knownFile;
		int line = knownLine;
		if (file.empty() && !FindScriptMemberLine(className, member, file, line))
		{
			ShowNotification("No file in the scripts' folder declares 'class " + ShortClassName(className) + "'", true);
		}
		else
		{
			OpenScriptFile(file, line);
		}
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Opens %s in the code editor (%s)", knownFile.empty() ? (ShortClassName(className) + "." + member).c_str() :
			(std::filesystem::u8path(knownFile).filename().u8string() + ":" + std::to_string(knownLine)).c_str(), GetResolvedCodeEditorName());
	}
	ImGui::PopID();
}

static std::string ListenerLabel(const ScriptHost::UIListener& listener, const std::string& entityName)
{
	const std::string who = entityName.empty() ? std::string() : entityName + "  ->  ";
	const std::string method = listener.Lambda ? "a lambda in " + listener.Method + "()" : listener.Method + "()";
	return who + ShortClassName(listener.ClassName) + "." + method;
}

// Scripts that listen to the element's event in code (Clicked += Race): during Play the listeners themselves, after Play
// those of the last Play, and always the scripts whose fields refer to the element, with what their code adds to the event
static void UIHandlersInCode(EntityID element, const UIEventKind& event)
{
	ImGui::TextDisabled("Handled in code");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Scripts can listen to the %s's %s event themselves, usually in OnCreate:\n"
			"  public Entity? RaceButton;  (a field: the Inspector's Script section points it at this %s)\n"
			"  RaceButton.GetComponent<UI%s>().%s += Race;\n"
			"During Play this lists the methods listening now; after Stop, those seen in the last Play.\n"
			"Referenced by: the scripts whose fields point at this entity (read from the scene, always shown).",
			event.What, event.EventName, event.What, event.Kind == 0 ? "Button" : event.Kind == 1 ? "Slider" : "Dropdown", event.EventName);
	}
	ImGui::Indent();
	bool any = false;

	// The listeners: now, or in the last Play of this scene
	std::vector<SeenUIListener> listeners;
	const bool playing = IsPlaying();
	if (playing)
	{
		for (const ScriptHost::UIListener& listener : ScriptHost::DescribeUIListeners(element))
		{
			const NameComponent* name = listener.Entity != NoEntity ? s_Scene.TryGet<NameComponent>(listener.Entity) : nullptr;
			listeners.push_back({ listener, name ? name->Name : std::string() });
		}
	}
	else
	{
		const auto scene = s_SeenUIListeners.find(s_SceneFilePath);
		if (scene != s_SeenUIListeners.end())
		{
			const auto seen = scene->second.find(element);
			if (seen != scene->second.end())
			{
				listeners = seen->second;
			}
		}
	}
	int index = 0;
	for (const SeenUIListener& seen : listeners)
	{
		if (seen.Listener.Event != event.Kind)
		{
			continue;
		}
		any = true;
		ImGui::PushID(index++);
		ImGui::TextUnformatted(ListenerLabel(seen.Listener, seen.EntityName).c_str());
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s.%s%s %s the %s's %s event%s", seen.Listener.ClassName.c_str(), seen.Listener.Method.c_str(),
				seen.Listener.Lambda ? " (a lambda in it)" : "()", playing ? "listens to" : "listened to", event.What, event.EventName,
				playing ? "" : " in the last Play");
		}
		EditCodeButton("method", seen.Listener.ClassName, seen.Listener.Method);
		ImGui::SameLine();
		ImGui::TextDisabled(playing ? "(listening now)" : "(seen in the last Play)");
		ImGui::PopID();
	}

	// The scripts whose fields refer to the element, and the line of their code that listens (read from the .cs file)
	s_Scene.Each<ScriptComponent>([&](EntityID owner, ScriptComponent& ownerScript)
	{
		const ScriptComponent* script = &ownerScript;
		if (script->ClassName.empty())
		{
			return;
		}
		for (const ScriptComponent::Field& field : script->Fields)
		{
			if (field.Value.Type != ScriptFieldType::Entity || field.Value.Entity != element)
			{
				continue;
			}
			any = true;
			ImGui::PushID(index++);
			const std::string ownerName = s_Scene.Get<NameComponent>(owner).Name;
			const std::string className = ShortClassName(script->ClassName);
			ImGui::Text("Referenced by %s  ->  %s.%s", ownerName.c_str(), className.c_str(), field.Name.c_str());
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("The script %s on the entity '%s' has a field %s pointing at this %s\n(select '%s': its Inspector's Script section shows the field)",
					script->ClassName.c_str(), ownerName.c_str(), field.Name.c_str(), event.What, ownerName.c_str());
			}
			EditCodeButton("field", script->ClassName, field.Name);
			if (listeners.empty())
			{
				// No Play has shown the listeners yet: what the code says
				const CodeSubscription& code = FindCodeSubscription(script->ClassName, field.Name, event.EventName);
				if (code.Found)
				{
					const std::string where = std::filesystem::u8path(code.File).filename().u8string() + ":" + std::to_string(code.Line);
					ImGui::Indent();
					if (code.Method.empty())
					{
						ImGui::Text("%s += a lambda", event.EventName);
					}
					else
					{
						ImGui::Text("%s += %s  ->  %s.%s()", event.EventName, code.Method.c_str(), className.c_str(), code.Method.c_str());
					}
					EditCodeButton("method", script->ClassName, code.Method, code.Method.empty() ? code.File : std::string(), code.Method.empty() ? code.Line : 0);
					ImGui::SameLine();
					ImGui::TextDisabled("(found in %s)", where.c_str());
					if (ImGui::IsItemHovered())
					{
						ImGui::SetTooltip("Read from the script's code, line %d. Play shows the listeners for certain", code.Line);
					}
					ImGui::Unindent();
				}
			}
			ImGui::PopID();
		}
	});

	if (!any)
	{
		ImGui::TextDisabled(playing ? "No script listens to it now" : "No script refers to it (a script may still find it by name: Play shows that)");
	}
	ImGui::Unindent();
}

static void UIMethodControls(EntityID element, const UIEventKind& event, EntityID& target, std::string& methodName,
	const char* methodTooltip);

static void ButtonControls(EntityID entity, UIButtonComponent& button, const SceneUI* gameUI)
{
	if (gameUI)
	{
		const char* state = !button.Interactable ? "Disabled" : gameUI->GetPressed() == entity ? "Pressed" :
			gameUI->GetSelected() == entity ? "Highlighted (selected)" : "Normal";
		ImGui::TextDisabled("Now: %s", state);
	}
	ImGui::Checkbox("Interactable", &button.Interactable);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Off: the button shows its Disabled color and can't be clicked or selected (C#: button.Interactable)");
	}
	if (!s_Scene.Has<UIImageComponent>(entity))
	{
		ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "No image: the button takes clicks but shows no state (check Image)");
	}
	ImGui::ColorEdit4("Normal", &button.Normal.x);
	ImGui::ColorEdit4("Highlighted", &button.Highlighted.x);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Under the mouse, or selected with the keyboard or the gamepad (UI_Navigate)");
	}
	ImGui::ColorEdit4("Pressed", &button.Pressed.x);
	ImGui::ColorEdit4("Disabled", &button.Disabled.x);
	ImGui::DragFloat("Fade Duration", &button.FadeDuration, 0.005f, 0.0f, 2.0f, "%.2f s");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The colors multiply the image's own color. The change from one to the next takes this long,\n"
			"in real time: a pause menu fades too while the game stands still (time scale 0)");
	}
	// Edit shows the state the game starts in: its tint follows the colors as they are edited
	if (!gameUI)
	{
		button.TintSet = false;
	}

	ImGui::SeparatorText("On Click");
	UIMethodControls(entity, { 0, "button", "Clicked", "click" }, button.OnClickTarget, button.OnClickMethod,
		"A method of the script without parameters, public or not: OnPlay for void OnPlay().\n"
		"Scripts can also listen: GetComponent<UIButton>().Clicked += OnPlay");
}

// The scripts a method without a target is looked for in: the element's and its parents' up to its canvas, nearest first
static std::vector<EntityID> ScriptsUpToCanvas(EntityID element)
{
	std::vector<EntityID> scripts;
	for (EntityID entity = element; entity != NoEntity; entity = s_Scene.GetParent(entity))
	{
		if (s_Scene.Has<ScriptComponent>(entity) && !s_Scene.Get<ScriptComponent>(entity).ClassName.empty())
		{
			scripts.push_back(entity);
		}
		if (s_Scene.Has<UICanvasComponent>(entity))
		{
			break;
		}
	}
	return scripts;
}

// The script method a UI element calls (a button's On Click, a slider's On Value Changed): its target and its name, then
// the scripts that listen to it in code
static void UIMethodControls(EntityID element, const UIEventKind& event, EntityID& target, std::string& methodName,
	const char* methodTooltip)
{
	// Target: none set reads "(none)" while there is no method either (nothing is called); with a method, where it is looked for
	const std::string searched = std::string("(the ") + event.What + ", else a parent up to the canvas)";
	const std::string preview = target != NoEntity ? ButtonTargetLabel(target, event.What) : methodName.empty() ? std::string("(none)") : searched;
	if (ImGui::BeginCombo("Target", preview.c_str()))
	{
		if (ImGui::Selectable(("(none) " + searched).c_str(), target == NoEntity))
		{
			target = NoEntity;
		}
		ButtonTargetChoices(s_Scene.GetRoots(), 0, target);
		ImGui::EndCombo();
	}
	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("VULKAN_SCENE_ENTITY"))
		{
			target = *static_cast<const EntityID*>(payload->Data);
		}
		ImGui::EndDragDropTarget();
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Whose script's method it calls (an entity can be dropped here from the Scene Hierarchy). The list\n"
			"offers every entity with a script. None: the first script that has the method, from the %s up to its canvas\n"
			"(a menu's script on the canvas)", event.What);
	}

	// Method: chosen from the methods the target's script (or the scripts up to the canvas) has with the right parameters
	struct Choice
	{
		std::string Method;
		std::string ClassName;
	};
	std::vector<Choice> choices;
	const std::vector<EntityID> scripts = target != NoEntity ? std::vector<EntityID>{ target } : ScriptsUpToCanvas(element);
	for (EntityID entity : scripts)
	{
		const ScriptComponent* script = s_Scene.TryGet<ScriptComponent>(entity);
		if (!script || script->ClassName.empty())
		{
			continue;
		}
		for (const std::string& method : ScriptHost::DescribeMethods(script->ClassName, event.Kind))
		{
			const bool known = std::any_of(choices.begin(), choices.end(), [&](const Choice& choice) { return choice.Method == method; });
			if (!known && !method.empty())
			{
				choices.push_back({ method, script->ClassName });
			}
		}
	}
	const auto chosen = std::find_if(choices.begin(), choices.end(), [&](const Choice& choice) { return choice.Method == methodName; });
	const bool scriptsLoaded = ScriptHost::IsGameAssemblyLoaded();
	if (scriptsLoaded)
	{
		const std::string methodPreview = methodName.empty() ? std::string("(none)") : chosen != choices.end() ?
			methodName + "()   " + ShortClassName(chosen->ClassName) : methodName + "()   (not found)";
		if (ImGui::BeginCombo("Method", methodPreview.c_str()))
		{
			if (ImGui::Selectable("(none)", methodName.empty()))
			{
				methodName.clear();
			}
			for (const Choice& choice : choices)
			{
				const std::string label = choice.Method + "()   " + ShortClassName(choice.ClassName);
				if (ImGui::Selectable(label.c_str(), choice.Method == methodName))
				{
					methodName = choice.Method;
				}
			}
			if (choices.empty())
			{
				ImGui::TextDisabled(scripts.empty() ? "No script to call: choose a Target" : event.Kind == 0 ? "Its script has no method without parameters" :
					event.Kind == 1 ? "Its script has no method with one float parameter" : "Its script has no method with one int parameter");
			}
			ImGui::EndCombo();
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s\nThe list: the methods of the target's script (or of the scripts up to the canvas) that it can call", methodTooltip);
		}
		if (chosen != choices.end())
		{
			EditCodeButton("method", chosen->ClassName, chosen->Method);
		}
	}
	else
	{
		// Without the game's scripts there is no list: the name as text
		char method[256] = {};
		snprintf(method, sizeof(method), "%s", methodName.c_str());
		if (ImGui::InputText("Method", method, sizeof(method)))
		{
			methodName = method;
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s\n(the game's scripts aren't loaded: no list of methods)", methodTooltip);
		}
	}

	if (target != NoEntity && !s_Scene.Exists(target))
	{
		ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.3f, 1.0f), "The target entity is gone: choose another");
	}
	else if (target != NoEntity && !s_Scene.Has<ScriptComponent>(target))
	{
		ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "The target has no script");
	}
	else if (scriptsLoaded && !methodName.empty() && chosen == choices.end())
	{
		ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "No script %s has a method %s with these parameters", target != NoEntity ? "of the target" : "up to the canvas", methodName.c_str());
	}
	else if (methodName.empty())
	{
		ImGui::TextDisabled("Not set here: no method is called from the Inspector");
	}

	UIHandlersInCode(element, event);
}

static void SliderControls(EntityID entity, UISliderComponent& slider, const SceneUI* gameUI)
{
	if (gameUI)
	{
		const char* state = !slider.Interactable ? "Disabled" : gameUI->GetPressed() == entity ? "Pressed (dragged)" :
			gameUI->GetSelected() == entity ? "Highlighted (selected)" : "Normal";
		ImGui::TextDisabled("Now: %s", state);
	}
	const float low = std::min(slider.Min, slider.Max), high = std::max(slider.Min, slider.Max);
	if (ImGui::SliderFloat("Value", &slider.Value, low, high, slider.WholeNumbers ? "%.0f" : "%.3f"))
	{
		slider.Value = slider.Constrain(slider.Value);
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The value the game starts with (C#: slider.Value; set there, it calls no On Value Changed)");
	}
	bool rangeChanged = ImGui::DragFloat("Min", &slider.Min, 0.01f);
	rangeChanged |= ImGui::DragFloat("Max", &slider.Max, 0.01f);
	rangeChanged |= ImGui::Checkbox("Whole Numbers", &slider.WholeNumbers);
	if (rangeChanged)
	{
		slider.Value = slider.Constrain(slider.Value);
	}
	ImGui::DragFloat("Step", &slider.Step, 0.01f, 0.0f, FLT_MAX, slider.Step > 0.0f ? "%.3f" : "0 (a tenth)");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The change per push of the keyboard's or gamepad's left and right while it is selected\n"
			"(UI_Navigate; held, it repeats). 0: a tenth of the range, now %.3f", slider.GetStep());
	}
	slider.Step = std::max(slider.Step, 0.0f);
	ImGui::Checkbox("Interactable", &slider.Interactable);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Off: the slider is dimmed (its Disabled color) and can't be moved or selected (C#: slider.Interactable)");
	}

	ImGui::SeparatorText("Look");
	if (!s_Scene.Has<UIImageComponent>(entity))
	{
		ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "No image: no track behind the fill (check Image)");
	}
	ImGui::ColorEdit4("Fill", &slider.FillColor.x);
	ImGui::ColorEdit4("Handle", &slider.HandleColor.x);
	ImGui::DragFloat2("Handle Size", &slider.HandleSize.x, 0.5f, 0.0f, 4096.0f, "%.0f");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Reference pixels, centered on the track's height; the handle stays inside the rectangle");
	}
	ImGui::ColorEdit4("Normal", &slider.Normal.x);
	ImGui::ColorEdit4("Highlighted", &slider.Highlighted.x);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Under the mouse, or selected with the keyboard or the gamepad (UI_Navigate)");
	}
	ImGui::ColorEdit4("Pressed", &slider.Pressed.x);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("While the mouse drags it");
	}
	ImGui::ColorEdit4("Disabled", &slider.Disabled.x);
	ImGui::DragFloat("Fade Duration", &slider.FadeDuration, 0.005f, 0.0f, 2.0f, "%.2f s");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The state colors multiply the handle's color; Disabled also dims the track and the fill.\n"
			"The change from one to the next takes this long, in real time");
	}
	if (!gameUI)
	{
		slider.TintSet = false;
	}

	ImGui::SeparatorText("On Value Changed");
	UIMethodControls(entity, { 1, "slider", "ValueChanged", "change" }, slider.OnValueChangedTarget, slider.OnValueChangedMethod,
		"A method of the script with one float parameter, public or not: OnVolume for void OnVolume(float value).\n"
		"Called when the player changes the value (at most once a frame).\n"
		"Scripts can also listen: GetComponent<UISlider>().ValueChanged += OnVolume");
}

static void TouchControlControls(EntityID entity, UITouchControlComponent& touch, const SceneUI* gameUI)
{
	if (gameUI)
	{
		ImGui::TextDisabled("Now: %s", !touch.Shown ? "Hidden" : touch.Held ? "A finger is on it" : "Free");
	}
	static constexpr const char* Kinds[] = { "Stick", "Look Area", "Button" };
	int kind = (int)touch.Kind;
	if (ImGui::Combo("Kind", &kind, Kinds, IM_ARRAYSIZE(Kinds)))
	{
		touch.Kind = (TouchControlKind)kind;
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Stick: comes up where the finger lands in the rectangle; its value is as a gamepad stick's.\n"
			"Look Area: nothing is drawn; the finger's motion, as a rate like the mouse's (a binding's Scale 0.2:\n"
			"about 200 degrees for a finger moved from the bottom of the screen to its top).\n"
			"Button: a disc as large as the rectangle allows; Text and Image of the same element are drawn on it");
	}
	char name[64] = {};
	snprintf(name, sizeof(name), "%s", touch.Control.c_str());
	if (ImGui::InputText("Control", name, sizeof(name)))
	{
		touch.Control = name;
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Its name in the project's input file, among the Bindings of the action it gives a value:\n{ Touch: %s }\n"
			"A stick tapped without a push is a button too, with Tap after its name: { Touch: RightStickTap }",
			touch.Control.empty() ? "LeftStick" : touch.Control.c_str());
	}
	if (touch.Kind == TouchControlKind::Button)
	{
		char drag[64] = {};
		snprintf(drag, sizeof(drag), "%s", touch.DragControl.c_str());
		if (ImGui::InputText("Drag Control", drag, sizeof(drag)))
		{
			touch.DragControl = drag;
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Empty: nothing. A look area's name (Look): the finger that holds the button also turns the view\n"
				"while it moves, as on that area: a shooter's Fire, which the same thumb aims");
		}
	}
	if (touch.Kind == TouchControlKind::Stick)
	{
		ImGui::DragFloat("Radius", &touch.Radius, 1.0f, 10.0f, 1000.0f, "%.0f");
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Reference pixels from where the finger landed to the stick fully pushed");
		}
	}
	if (touch.Kind != TouchControlKind::LookArea)
	{
		ImGui::ColorEdit4("Color", &touch.Color.x);
		ImGui::ColorEdit4("Pressed", &touch.Pressed.x);
	}
	ImGui::TextDisabled("Shown on a phone (View > Play as on a Phone), not while\nthe game is paused or a gamepad is used");
}

static void DropdownControls(EntityID entity, UIDropdownComponent& dropdown, const SceneUI* gameUI)
{
	if (gameUI)
	{
		const char* state = !dropdown.Interactable ? "Disabled" : gameUI->GetOpenDropdown() == entity ? "Open" :
			gameUI->GetPressed() == entity ? "Pressed" : gameUI->GetSelected() == entity ? "Highlighted (selected)" : "Normal";
		ImGui::TextDisabled("Now: %s", state);
	}
	// The options: one per line
	std::string joined;
	for (size_t i = 0; i < dropdown.Options.size(); i++)
	{
		joined += (i ? "\n" : "") + dropdown.Options[i];
	}
	char buffer[4096] = {};
	snprintf(buffer, sizeof(buffer), "%s", joined.c_str());
	const float lines = (float)std::clamp((int)dropdown.Options.size() + 1, 3, 10);
	if (ImGui::InputTextMultiline("Options", buffer, sizeof(buffer), ImVec2(0.0f, ImGui::GetTextLineHeight() * lines + 8.0f)))
	{
		dropdown.Options.clear();
		std::string text = buffer;
		for (size_t begin = 0; begin <= text.size();)
		{
			size_t end = text.find('\n', begin);
			std::string option = text.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
			if (!option.empty() && option.back() == '\r')
			{
				option.pop_back();
			}
			if (!option.empty() || end != std::string::npos)
			{
				dropdown.Options.push_back(option);
			}
			if (end == std::string::npos)
			{
				break;
			}
			begin = end + 1;
		}
		// A last empty line is where the next one is typed: not an option yet
		while (!dropdown.Options.empty() && dropdown.Options.back().empty())
		{
			dropdown.Options.pop_back();
		}
		dropdown.Value = dropdown.Constrain(dropdown.Value);
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("One option per line, in the list's order (C#: dropdown.Options, which a script can fill: the\n"
			"monitor's resolutions)");
	}
	const char* chosen = dropdown.Options.empty() ? "(no options)" : dropdown.GetChosen().c_str();
	if (ImGui::BeginCombo("Value", chosen))
	{
		for (int i = 0; i < (int)dropdown.Options.size(); i++)
		{
			ImGui::PushID(i);
			if (ImGui::Selectable(dropdown.Options[(size_t)i].empty() ? "(empty)" : dropdown.Options[(size_t)i].c_str(), i == dropdown.Value))
			{
				dropdown.Value = i;
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The option the game starts with (C#: dropdown.Value, the index; set there, it calls no On Value Changed)");
	}
	ImGui::Checkbox("Interactable", &dropdown.Interactable);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Off: the drop-down shows its Disabled color and can't be opened or selected (C#: dropdown.Interactable)");
	}

	ImGui::SeparatorText("Look");
	if (!s_Scene.Has<UIImageComponent>(entity))
	{
		ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "No image: no background, no state shown (check Image)");
	}
	if (!s_Scene.Has<UITextComponent>(entity))
	{
		ImGui::TextDisabled("No text: the options in the engine's font, white (check Text for a style)");
	}
	else
	{
		ImGui::TextDisabled("Its Text gives the options' style; the text itself is the chosen option's");
	}
	ImGui::ColorEdit4("List", &dropdown.ListColor.x);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The open list's background: one row of the element's height per option");
	}
	ImGui::ColorEdit4("Row Highlight", &dropdown.ItemHighlight.x);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The list's row under the mouse, or the one the keyboard or gamepad is on");
	}
	ImGui::ColorEdit4("Normal", &dropdown.Normal.x);
	ImGui::ColorEdit4("Highlighted", &dropdown.Highlighted.x);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Under the mouse, selected with the keyboard or the gamepad (UI_Navigate), or open");
	}
	ImGui::ColorEdit4("Pressed", &dropdown.Pressed.x);
	ImGui::ColorEdit4("Disabled", &dropdown.Disabled.x);
	ImGui::DragFloat("Fade Duration", &dropdown.FadeDuration, 0.005f, 0.0f, 2.0f, "%.2f s");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The state colors multiply the image's own color. The change from one to the next takes this long,\n"
			"in real time");
	}
	if (!gameUI)
	{
		dropdown.TintSet = false;
		dropdown.Expanded = false;
	}

	ImGui::SeparatorText("On Value Changed");
	UIMethodControls(entity, { 2, "drop-down", "ValueChanged", "choice" }, dropdown.OnValueChangedTarget, dropdown.OnValueChangedMethod,
		"A method of the script with one int parameter, public or not: OnQuality for void OnQuality(int option).\n"
		"Called when the player chooses another option (its index).\n"
		"Scripts can also listen: GetComponent<UIDropdown>().ValueChanged += OnQuality");
}

void UIControls(EntityID entity)
{
	const EntityKind kind = GetEntityKind(entity);
	if (kind != EntityKind::UICanvas && kind != EntityKind::UIElement)
	{
		return;
	}
	ImGui::PushID("UI");
	const SceneUI* gameUI = GetGameUI();
	UIDrawList layout;
	UILayout::Build(s_Scene, s_UIViewSize, layout);

	if (kind == EntityKind::UICanvas && ImGui::CollapsingHeader("Canvas", ImGuiTreeNodeFlags_DefaultOpen))
	{
		CanvasControls(entity);
	}
	if (s_Scene.Has<UIRectComponent>(entity) && ImGui::CollapsingHeader("Rectangle", ImGuiTreeNodeFlags_DefaultOpen))
	{
		RectControls(entity, layout);
	}

	// Image and Text: added or removed here (a button is both: its background and its label)
	if (kind == EntityKind::UIElement)
	{
		bool hasImage = s_Scene.Has<UIImageComponent>(entity);
		if (ImGui::Checkbox("Image", &hasImage))
		{
			hasImage ? (void)s_Scene.Add<UIImageComponent>(entity) : s_Scene.Remove<UIImageComponent>(entity);
		}
		ImGui::SameLine();
		bool hasText = s_Scene.Has<UITextComponent>(entity);
		if (ImGui::Checkbox("Text", &hasText))
		{
			hasText ? (void)s_Scene.Add<UITextComponent>(entity) : s_Scene.Remove<UITextComponent>(entity);
		}
		ImGui::SameLine();
		bool hasButton = s_Scene.Has<UIButtonComponent>(entity);
		if (ImGui::Checkbox("Button", &hasButton))
		{
			hasButton ? (void)s_Scene.Add<UIButtonComponent>(entity) : s_Scene.Remove<UIButtonComponent>(entity);
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("The element takes clicks and the keyboard's and gamepad's selection; its image shows its state");
		}
		ImGui::SameLine();
		bool hasSlider = s_Scene.Has<UISliderComponent>(entity);
		if (ImGui::Checkbox("Slider", &hasSlider))
		{
			hasSlider ? (void)s_Scene.Add<UISliderComponent>(entity) : s_Scene.Remove<UISliderComponent>(entity);
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("A value the player sets along the element's width; its image is the track");
		}
		ImGui::SameLine();
		bool hasDropdown = s_Scene.Has<UIDropdownComponent>(entity);
		if (ImGui::Checkbox("Dropdown", &hasDropdown))
		{
			hasDropdown ? (void)s_Scene.Add<UIDropdownComponent>(entity) : s_Scene.Remove<UIDropdownComponent>(entity);
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("One of a list of options, chosen from a list that opens over the UI; its image is its background");
		}
		bool hasTouch = s_Scene.Has<UITouchControlComponent>(entity);
		if (ImGui::Checkbox("Touch Control", &hasTouch))
		{
			hasTouch ? (void)s_Scene.Add<UITouchControlComponent>(entity) : s_Scene.Remove<UITouchControlComponent>(entity);
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("A stick, a look area or a button for a finger, on a phone's screen");
		}
		if (!s_Scene.Has<UIRectComponent>(entity))
		{
			ImGui::SameLine();
			if (ImGui::SmallButton("Add Rectangle"))
			{
				s_Scene.Add<UIRectComponent>(entity);
			}
		}
	}
	if (UIImageComponent* image = s_Scene.TryGet<UIImageComponent>(entity))
	{
		if (ImGui::CollapsingHeader("Image##Section", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImageControls(entity, *image);
		}
	}
	if (UITextComponent* text = s_Scene.TryGet<UITextComponent>(entity))
	{
		if (ImGui::CollapsingHeader("Text##Section", ImGuiTreeNodeFlags_DefaultOpen))
		{
			TextControls(*text);
		}
	}
	if (UIButtonComponent* button = s_Scene.TryGet<UIButtonComponent>(entity))
	{
		if (ImGui::CollapsingHeader("Button##Section", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ButtonControls(entity, *button, gameUI);
		}
	}
	if (UISliderComponent* slider = s_Scene.TryGet<UISliderComponent>(entity))
	{
		if (ImGui::CollapsingHeader("Slider##Section", ImGuiTreeNodeFlags_DefaultOpen))
		{
			SliderControls(entity, *slider, gameUI);
		}
	}
	if (UIDropdownComponent* dropdown = s_Scene.TryGet<UIDropdownComponent>(entity))
	{
		if (ImGui::CollapsingHeader("Dropdown##Section", ImGuiTreeNodeFlags_DefaultOpen))
		{
			DropdownControls(entity, *dropdown, gameUI);
		}
	}
	if (UITouchControlComponent* touch = s_Scene.TryGet<UITouchControlComponent>(entity))
	{
		if (ImGui::CollapsingHeader("Touch Control##Section", ImGuiTreeNodeFlags_DefaultOpen))
		{
			TouchControlControls(entity, *touch, gameUI);
		}
	}
	ImGui::PopID();
}

// ---- The viewport

void SetUIViewSize(const glm::vec2& size)
{
	if (size.x >= 1.0f && size.y >= 1.0f)
	{
		s_UIViewSize = glm::floor(size);
	}
}

// The element under the mouse that shows something (an image or text), the topmost: drawn last
static const UIElementRect* PickElement(const UIDrawList& layout, const glm::vec2& point)
{
	for (auto it = layout.Elements.rbegin(); it != layout.Elements.rend(); ++it)
	{
		const bool shows = s_Scene.Has<UIImageComponent>(it->Entity) || s_Scene.Has<UITextComponent>(it->Entity) ||
			s_Scene.Has<UITouchControlComponent>(it->Entity);
		if (shows && it->Contains(point))
		{
			return &*it;
		}
	}
	return nullptr;
}

bool HandleViewportUIMouse(const glm::vec2& mouseInView, bool clicked, bool toggle)
{
	// A drag in progress: the element follows the mouse (in its canvas's reference pixels)
	if (s_DraggedElement != NoEntity)
	{
		UIRectComponent* rect = s_Scene.TryGet<UIRectComponent>(s_DraggedElement);
		if (!rect || !ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			s_DraggedElement = NoEntity;
			return false;
		}
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f))
		{
			// Position is in the parent's space: a turned parent turns the mouse's move back first
			const glm::vec2 move = glm::transpose(s_DragParentBasis) * (mouseInView - s_DragStartMouse);
			rect->Position = glm::round(s_DragStartPosition + move / s_DragScale);
		}
		return true;
	}
	if (!clicked || !s_ViewOptions.UI || IsGameRunning())
	{
		return false;
	}
	UIDrawList layout;
	UILayout::Build(s_Scene, s_UIViewSize, layout);
	const UIElementRect* picked = PickElement(layout, mouseInView);
	if (!picked)
	{
		return false;
	}
	if (toggle)
	{
		s_EditorSelection.Toggle(picked->Entity);
		return true;
	}
	s_EditorSelection.SelectOnly(picked->Entity);
	if (const UIRectComponent* rect = s_Scene.TryGet<UIRectComponent>(picked->Entity))
	{
		s_DraggedElement = picked->Entity;
		s_DragStartMouse = mouseInView;
		s_DragStartPosition = rect->Position;
		s_DragScale = std::max(picked->Scale, 0.0001f);
		s_DragParentBasis = picked->ParentTransform.Basis;
	}
	return true;
}
