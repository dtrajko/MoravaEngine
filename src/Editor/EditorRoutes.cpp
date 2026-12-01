// Routes and point handles in the editor (docs/games/Shooter_Plan.html, Phase 5.1: the user, 2026-11-16, Nav Link ends and
// patrol routes placed in the viewport, not by numbers): a Route entity (Scene Hierarchy: Add > Route) and its Inspector
// section; in the viewport the selected Route's points and the selected Nav Link's two ends are handles: dragged with the
// mouse over the level under the cursor, a Route's points added by clicking on the level (Add Points), inserted by
// dragging the mark halfway along a stretch, removed with a right click


#include "EnvMapVulkan/EnvMapVulkanSceneData.h"

#include "imgui.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <vector>


#include "EditorState.h"


namespace
{
	constexpr float HandleRadius = 6.0f;  // pixels: a point's handle
	constexpr float PickRadius = 9.0f;    // pixels: the mouse this near a handle takes it

	// What the mouse holds: a Route's point (or a new one inserted before Index), a Nav Link's start or end
	enum class HandleKind { None, RoutePoint, RouteInsert, LinkStart, LinkEnd };

	struct Handle
	{
		HandleKind Kind = HandleKind::None;
		EnvMapVulkanEntityID Entity = NoEntity;
		int Index = 0;
	};

	Handle s_Dragged;                         // held by the mouse (Kind None: nothing)
	EnvMapVulkanEntityID s_AddingTo = NoEntity; // the Route that a click on the level adds a point to (Add Points)

	struct ViewportView
	{
		glm::mat4 ViewProjection;
		glm::vec2 Min, Size;
	};

	bool Project(const ViewportView& view, const glm::vec3& position, ImVec2& pixel)
	{
		const glm::vec4 clip = view.ViewProjection * glm::vec4(position, 1.0f);
		if (clip.w <= 1e-4f)
		{
			return false;
		}
		const glm::vec2 ndc = glm::vec2(clip) / clip.w;
		pixel = ImVec2(view.Min.x + (ndc.x + 1.0f) * 0.5f * view.Size.x, view.Min.y + (1.0f - ndc.y) * 0.5f * view.Size.y);
		return true;
	}

	float PixelDistance(const ImVec2& a, const ImVec2& b)
	{
		return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
	}

	glm::vec2 MouseNdc(const ViewportView& view)
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		return glm::vec2((mouse.x - view.Min.x) / view.Size.x * 2.0f - 1.0f, 1.0f - (mouse.y - view.Min.y) / view.Size.y * 2.0f);
	}

	// The level's surface under the cursor (a model's mesh); none: the level plane at height (the point keeps its height)
	glm::vec3 SurfaceUnderMouse(const ViewportView& view, float height, bool* onSurface = nullptr)
	{
		const glm::vec2 ndc = MouseNdc(view);
		EnvMapVulkanEntityID model = NoEntity;
		int mesh = -1;
		glm::vec3 hit(0.0f);
		RaycastMesh(ndc.x, ndc.y, model, mesh, &hit);
		if (onSurface)
		{
			*onSurface = model != NoEntity;
		}
		if (model != NoEntity)
		{
			return hit;
		}
		glm::vec3 origin, direction;
		GetCameraRay(ndc.x, ndc.y, origin, direction);
		if (std::abs(direction.y) > 1e-4f)
		{
			const float t = (height - origin.y) / direction.y;
			if (t > 0.0f && t < 1000.0f)
			{
				return origin + direction * t;
			}
		}
		return origin + direction * 10.0f;
	}

	glm::vec3 RouteWorldPoint(EnvMapVulkanEntityID entity, const RouteComponent& route, int index)
	{
		return glm::vec3(s_Scene.GetWorldTransform(entity) * glm::vec4(route.Points[index].Position, 1.0f));
	}

	void SetRouteWorldPoint(EnvMapVulkanEntityID entity, RouteComponent& route, int index, const glm::vec3& world)
	{
		route.Points[index].Position = glm::vec3(glm::inverse(s_Scene.GetWorldTransform(entity)) * glm::vec4(world, 1.0f));
	}

	// The halfway mark of the stretch that ends at point index (the last one back to the first when it loops)
	glm::vec3 InsertMark(EnvMapVulkanEntityID entity, const RouteComponent& route, int index)
	{
		const int count = (int)route.Points.size();
		return (RouteWorldPoint(entity, route, (index + count - 1) % count) + RouteWorldPoint(entity, route, index)) * 0.5f;
	}

	int InsertMarkCount(const RouteComponent& route)
	{
		const int count = (int)route.Points.size();
		return count < 2 ? 0 : route.Loop && count > 2 ? count : count - 1;
	}

	// Insert mark i: before point i + 1 (or, the loop's closing stretch, after the last)
	int InsertMarkPoint(const RouteComponent& route, int mark)
	{
		const int count = (int)route.Points.size();
		return mark + 1 < count ? mark + 1 : count; // count: the closing stretch (between the last and the first)
	}

	glm::vec3 InsertMarkPosition(EnvMapVulkanEntityID entity, const RouteComponent& route, int mark)
	{
		const int count = (int)route.Points.size();
		const int before = InsertMarkPoint(route, mark);
		return before < count ? InsertMark(entity, route, before) : (RouteWorldPoint(entity, route, count - 1) + RouteWorldPoint(entity, route, 0)) * 0.5f;
	}

	ImU32 WithAlpha(ImU32 color, int alpha)
	{
		return (color & ~IM_COL32_A_MASK) | ((ImU32)alpha << IM_COL32_A_SHIFT);
	}

	const ImU32 RouteColor = IM_COL32(255, 200, 60, 255);
	const ImU32 LinkColor = IM_COL32(110, 240, 110, 255);

	// A route: its stretches (with arrows along them), its points numbered (and their waits)
	void DrawRoute(ImDrawList* drawList, const ViewportView& view, EnvMapVulkanEntityID entity, const RouteComponent& route, bool selected,
		const Handle& hovered)
	{
		const int count = (int)route.Points.size();
		const int alpha = selected ? 255 : 120;
		const ImU32 color = WithAlpha(RouteColor, alpha);
		std::vector<ImVec2> pixels(count);
		std::vector<bool> shown(count);
		for (int i = 0; i < count; i++)
		{
			shown[i] = Project(view, RouteWorldPoint(entity, route, i), pixels[i]);
		}
		const int stretches = count < 2 ? 0 : route.Loop && count > 2 ? count : count - 1;
		for (int s = 0; s < stretches; s++)
		{
			const int a = s, b = (s + 1) % count;
			if (!shown[a] || !shown[b])
			{
				continue;
			}
			drawList->AddLine(pixels[a], pixels[b], color, selected ? 2.5f : 1.5f);
			// An arrowhead a little past halfway: the way the route goes
			const float dx = pixels[b].x - pixels[a].x, dy = pixels[b].y - pixels[a].y;
			const float length = std::sqrt(dx * dx + dy * dy);
			if (length > 40.0f)
			{
				const float ux = dx / length, uy = dy / length;
				const ImVec2 tip(pixels[a].x + dx * 0.62f, pixels[a].y + dy * 0.62f);
				drawList->AddTriangleFilled(tip, ImVec2(tip.x - ux * 9.0f - uy * 5.0f, tip.y - uy * 9.0f + ux * 5.0f),
					ImVec2(tip.x - ux * 9.0f + uy * 5.0f, tip.y - uy * 9.0f - ux * 5.0f), color);
			}
		}
		if (!selected)
		{
			return;
		}
		// The insert marks: small hollow squares halfway along each stretch
		for (int m = 0; m < InsertMarkCount(route); m++)
		{
			ImVec2 pixel;
			if (Project(view, InsertMarkPosition(entity, route, m), pixel))
			{
				const bool hot = hovered.Kind == HandleKind::RouteInsert && hovered.Entity == entity && hovered.Index == m;
				const float r = hot ? 5.0f : 3.5f;
				drawList->AddRect(ImVec2(pixel.x - r, pixel.y - r), ImVec2(pixel.x + r, pixel.y + r), hot ? IM_COL32(255, 255, 255, 255) : color, 0.0f, 0, 1.5f);
			}
		}
		for (int i = 0; i < count; i++)
		{
			if (!shown[i])
			{
				continue;
			}
			const bool hot = (hovered.Kind == HandleKind::RoutePoint && hovered.Entity == entity && hovered.Index == i) ||
				(s_Dragged.Kind == HandleKind::RoutePoint && s_Dragged.Entity == entity && s_Dragged.Index == i);
			drawList->AddCircleFilled(pixels[i], hot ? HandleRadius + 2.0f : HandleRadius, hot ? IM_COL32(255, 255, 255, 255) : color);
			drawList->AddCircle(pixels[i], hot ? HandleRadius + 2.0f : HandleRadius, IM_COL32(40, 30, 0, 255), 0, 1.5f);
			char label[48];
			if (route.Points[i].Wait > 0.0f)
			{
				std::snprintf(label, sizeof(label), "%d  %.3g s", i + 1, route.Points[i].Wait);
			}
			else
			{
				std::snprintf(label, sizeof(label), "%d", i + 1);
			}
			const ImVec2 at(pixels[i].x + HandleRadius + 4.0f, pixels[i].y - 8.0f);
			drawList->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 200), label);
			drawList->AddText(at, IM_COL32(255, 235, 170, 255), label);
		}
	}

	void DrawLinkHandles(ImDrawList* drawList, const ViewportView& view, EnvMapVulkanEntityID entity, const NavLinkComponent& link, const Handle& hovered)
	{
		const glm::mat4 world = s_Scene.GetWorldTransform(entity);
		const glm::vec3 ends[2] = { glm::vec3(world[3]), glm::vec3(world * glm::vec4(link.End, 1.0f)) };
		const char* names[2] = { "Start", "End" };
		for (int i = 0; i < 2; i++)
		{
			ImVec2 pixel;
			if (!Project(view, ends[i], pixel))
			{
				continue;
			}
			const HandleKind kind = i == 0 ? HandleKind::LinkStart : HandleKind::LinkEnd;
			const bool hot = (hovered.Kind == kind && hovered.Entity == entity) || (s_Dragged.Kind == kind && s_Dragged.Entity == entity);
			drawList->AddCircleFilled(pixel, hot ? HandleRadius + 2.0f : HandleRadius, hot ? IM_COL32(255, 255, 255, 255) : LinkColor);
			drawList->AddCircle(pixel, hot ? HandleRadius + 2.0f : HandleRadius, IM_COL32(0, 40, 0, 255), 0, 1.5f);
			const ImVec2 at(pixel.x + HandleRadius + 4.0f, pixel.y - 8.0f);
			drawList->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 200), names[i]);
			drawList->AddText(at, IM_COL32(200, 255, 200, 255), names[i]);
		}
	}

	// The handle under the mouse: the selected Route's points first, then its insert marks, then the selected Nav Link's ends
	Handle HandleUnderMouse(const ViewportView& view)
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		Handle best;
		float bestDistance = PickRadius;
		const EnvMapVulkanEntityID primary = s_EditorSelection.GetPrimary();
		if (!s_Scene.Exists(primary))
		{
			return best;
		}
		if (const RouteComponent* route = s_Scene.TryGet<RouteComponent>(primary))
		{
			for (int i = 0; i < (int)route->Points.size(); i++)
			{
				ImVec2 pixel;
				if (Project(view, RouteWorldPoint(primary, *route, i), pixel) && PixelDistance(pixel, mouse) < bestDistance)
				{
					bestDistance = PixelDistance(pixel, mouse);
					best = { HandleKind::RoutePoint, primary, i };
				}
			}
			if (best.Kind == HandleKind::None)
			{
				for (int m = 0; m < InsertMarkCount(*route); m++)
				{
					ImVec2 pixel;
					if (Project(view, InsertMarkPosition(primary, *route, m), pixel) && PixelDistance(pixel, mouse) < bestDistance)
					{
						bestDistance = PixelDistance(pixel, mouse);
						best = { HandleKind::RouteInsert, primary, m };
					}
				}
			}
		}
		if (const NavLinkComponent* link = s_Scene.TryGet<NavLinkComponent>(primary))
		{
			const glm::mat4 world = s_Scene.GetWorldTransform(primary);
			const glm::vec3 ends[2] = { glm::vec3(world[3]), glm::vec3(world * glm::vec4(link->End, 1.0f)) };
			for (int i = 0; i < 2; i++)
			{
				ImVec2 pixel;
				if (Project(view, ends[i], pixel) && PixelDistance(pixel, mouse) < bestDistance)
				{
					bestDistance = PixelDistance(pixel, mouse);
					best = { i == 0 ? HandleKind::LinkStart : HandleKind::LinkEnd, primary, 0 };
				}
			}
		}
		return best;
	}

	// The held handle to the level under the cursor
	void DragTo(const ViewportView& view)
	{
		if (!s_Scene.Exists(s_Dragged.Entity))
		{
			s_Dragged = {};
			return;
		}
		if (s_Dragged.Kind == HandleKind::RoutePoint)
		{
			RouteComponent* route = s_Scene.TryGet<RouteComponent>(s_Dragged.Entity);
			if (!route || s_Dragged.Index >= (int)route->Points.size())
			{
				s_Dragged = {};
				return;
			}
			const glm::vec3 now = RouteWorldPoint(s_Dragged.Entity, *route, s_Dragged.Index);
			SetRouteWorldPoint(s_Dragged.Entity, *route, s_Dragged.Index, SurfaceUnderMouse(view, now.y));
		}
		else if (s_Dragged.Kind == HandleKind::LinkStart || s_Dragged.Kind == HandleKind::LinkEnd)
		{
			NavLinkComponent* link = s_Scene.TryGet<NavLinkComponent>(s_Dragged.Entity);
			if (!link)
			{
				s_Dragged = {};
				return;
			}
			const glm::mat4 world = s_Scene.GetWorldTransform(s_Dragged.Entity);
			const glm::vec3 start = glm::vec3(world[3]);
			const glm::vec3 end = glm::vec3(world * glm::vec4(link->End, 1.0f));
			if (s_Dragged.Kind == HandleKind::LinkEnd)
			{
				const glm::vec3 to = SurfaceUnderMouse(view, end.y);
				link->End = glm::vec3(glm::inverse(world) * glm::vec4(to, 1.0f));
			}
			else
			{
				// The start is the entity: it moves, the end stays where it is in the world
				EnvMapVulkanSceneData::SetEntityPosition(s_Scene, s_Dragged.Entity, SurfaceUnderMouse(view, start.y));
				link->End = glm::vec3(glm::inverse(s_Scene.GetWorldTransform(s_Dragged.Entity)) * glm::vec4(end, 1.0f));
			}
		}
	}
}

void AddRoute()
{
	const EnvMapVulkanEntityID entity = s_Scene.CreateEntity("Route");
	s_Scene.Add<RouteComponent>(entity);
	s_Scene.Get<TransformComponent>(entity).Translation = GetLightSpawnTarget();
	s_EditorSelection.SelectOnly(entity);
	s_AddingTo = entity; // a new route: its points are clicked on the level at once
}

static void Tooltip(const char* text)
{
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s", text);
	}
}

void RouteControls(EnvMapVulkanEntityID entity)
{
	RouteComponent* route = s_Scene.TryGet<RouteComponent>(entity);
	if (!route)
	{
		return;
	}
	ImGui::PushID("Route");
	ImGui::SeparatorText("Route");
	const bool adding = s_AddingTo == entity;
	if (adding)
	{
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.55f, 0.1f, 1.0f));
	}
	if (ImGui::Button(adding ? "Adding Points: click on the level" : "Add Points"))
	{
		s_AddingTo = adding ? NoEntity : entity;
	}
	if (adding)
	{
		ImGui::PopStyleColor();
	}
	Tooltip("On: each click on the level in the viewport adds a point at the route's end (Esc, or this button, ends it).\n"
		"In the viewport: drag a point to move it over the level; drag the square halfway along a stretch to insert one;\n"
		"right click a point to remove it");
	ImGui::Checkbox("Loop", &route->Loop);
	Tooltip("On: from the last point back to the first. Off: back and forth along it");

	int remove = -1;
	if (ImGui::BeginTable("Points", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
	{
		ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 22.0f);
		ImGui::TableSetupColumn("Position", ImGuiTableColumnFlags_WidthStretch, 3.0f);
		ImGui::TableSetupColumn("Wait", ImGuiTableColumnFlags_WidthStretch, 1.0f);
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 22.0f);
		ImGui::TableHeadersRow();
		for (int i = 0; i < (int)route->Points.size(); i++)
		{
			RoutePoint& point = route->Points[i];
			ImGui::PushID(i);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::Text("%d", i + 1);
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::DragFloat3("##Position", &point.Position.x, 0.05f, 0.0f, 0.0f, "%.2f");
			Tooltip("Meters from the route's entity (turned and scaled with it)");
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::DragFloat("##Wait", &point.Wait, 0.1f, 0.0f, 600.0f, "%.1f s", ImGuiSliderFlags_AlwaysClamp);
			Tooltip("Seconds to stand at it (a guard at a post looks around)");
			ImGui::TableNextColumn();
			if (ImGui::SmallButton("x"))
			{
				remove = i;
			}
			Tooltip("Remove the point");
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	if (remove >= 0)
	{
		route->Points.erase(route->Points.begin() + remove);
	}
	if (route->Points.empty())
	{
		ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "No points yet: Add Points, then click on the level");
	}
	else
	{
		if (ImGui::Button("Reverse"))
		{
			std::reverse(route->Points.begin(), route->Points.end());
		}
		Tooltip("The same points the other way round");
		ImGui::SameLine();
		if (ImGui::Button("Clear"))
		{
			route->Points.clear();
		}
	}
	ImGui::PopID();
}

bool UpdatePointHandles(const glm::mat4& viewProjection, const glm::vec2& imageMin, const glm::vec2& imageSize, bool hovered)
{
	if (imageSize.x <= 0.0f || imageSize.y <= 0.0f)
	{
		return false;
	}
	const ViewportView view{ viewProjection, imageMin, imageSize };
	const EnvMapVulkanEntityID primary = s_EditorSelection.GetPrimary();
	if (s_AddingTo != NoEntity && (s_AddingTo != primary || !s_Scene.Exists(s_AddingTo) || !s_Scene.Has<RouteComponent>(s_AddingTo)))
	{
		s_AddingTo = NoEntity; // selected something else: done adding
	}
	if (s_AddingTo != NoEntity && ImGui::IsKeyPressed(ImGuiKey_Escape))
	{
		s_AddingTo = NoEntity;
	}

	// The mouse: a held handle follows it; a press on a handle takes it (an insert mark makes its point first)
	bool tookMouse = false;
	const Handle under = hovered && s_Dragged.Kind == HandleKind::None ? HandleUnderMouse(view) : Handle{};
	if (s_Dragged.Kind != HandleKind::None)
	{
		tookMouse = true;
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			DragTo(view);
		}
		else
		{
			s_Dragged = {};
		}
	}
	else if (hovered && under.Kind != HandleKind::None && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		tookMouse = true;
		s_Dragged = under;
		if (under.Kind == HandleKind::RouteInsert)
		{
			RouteComponent& route = s_Scene.Get<RouteComponent>(under.Entity);
			const int before = InsertMarkPoint(route, under.Index);
			const glm::vec3 at = InsertMarkPosition(under.Entity, route, under.Index);
			RoutePoint point;
			route.Points.insert(route.Points.begin() + before, point);
			SetRouteWorldPoint(under.Entity, route, before, at);
			s_Dragged = { HandleKind::RoutePoint, under.Entity, before };
		}
	}
	else if (hovered && under.Kind == HandleKind::RoutePoint && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
	{
		RouteComponent& route = s_Scene.Get<RouteComponent>(under.Entity);
		route.Points.erase(route.Points.begin() + under.Index);
		tookMouse = true;
	}
	else if (hovered && s_AddingTo != NoEntity && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		// Add Points: a point where the click meets the level (nothing there: nothing added)
		RouteComponent& route = s_Scene.Get<RouteComponent>(s_AddingTo);
		bool onSurface = false;
		const float height = route.Points.empty() ? glm::vec3(s_Scene.GetWorldTransform(s_AddingTo)[3]).y : RouteWorldPoint(s_AddingTo, route, (int)route.Points.size() - 1).y;
		const glm::vec3 at = SurfaceUnderMouse(view, height, &onSurface);
		if (onSurface)
		{
			route.Points.push_back(RoutePoint{});
			SetRouteWorldPoint(s_AddingTo, route, (int)route.Points.size() - 1, at);
		}
		tookMouse = true;
	}

	// Drawn: every route (faint) and the selected one with its handles; the selected Nav Link's ends
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	drawList->PushClipRect(ImVec2(imageMin.x, imageMin.y), ImVec2(imageMin.x + imageSize.x, imageMin.y + imageSize.y), true);
	s_Scene.Each<RouteComponent>([&](EnvMapVulkanEntityID entity, const RouteComponent& route)
	{
		if (entity != primary)
		{
			DrawRoute(drawList, view, entity, route, false, under);
		}
	});
	if (s_Scene.Exists(primary))
	{
		if (const RouteComponent* route = s_Scene.TryGet<RouteComponent>(primary))
		{
			DrawRoute(drawList, view, primary, *route, true, under);
		}
		if (const NavLinkComponent* link = s_Scene.TryGet<NavLinkComponent>(primary))
		{
			DrawLinkHandles(drawList, view, primary, *link, under);
		}
	}
	if (s_AddingTo != NoEntity && hovered)
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		drawList->AddText(ImVec2(mouse.x + 14.0f, mouse.y + 10.0f), IM_COL32(255, 220, 120, 255), "Click: add a point (Esc: done)");
	}
	drawList->PopClipRect();
	return tookMouse || (hovered && under.Kind != HandleKind::None && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)));
}
