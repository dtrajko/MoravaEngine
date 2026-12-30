// The Renderer Stats panel


#include "Renderer/FoliageRenderer.h"
#include "Renderer/MaterialLibrary.h"
#include "Renderer/MeshInstancing.h"
#include "Renderer/OcclusionCulling.h"
#include "Renderer/Profiler.h"
#include "Renderer/Renderer.h"
#include "Scene/SceneData.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneSerializer.h"

#include "Core/Application.h"
#include "Core/CpuStats.h"
#include "Core/FileDialogs.h"
#include "Core/Input.h"
#include "Core/ResourceManager.h"
#include "Core/Util.h"
#include "Core/Math/Ray.h"
#include "ImGui/ImGuiWrapper.h"
#include "Scene/AppScene.h"

#include "imgui.h"
#include "imgui_internal.h" // BeginDragDropTargetCustom (the Models and Meshes panel as one drop area)
#include "ImGuizmo.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/component_wise.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>


#include "EditorState.h"
#include "RHI/GpuFeatures.h"
#include "RHI/GpuMemory.h"
#include "RHI/GpuSpeed.h"


using namespace SceneData;

// Colors of the top-level passes (the timeline and the table's markers)
static ImU32 GetPassColor(int index)
{
	static const ImU32 colors[] = {
		IM_COL32(86, 156, 214, 255), IM_COL32(220, 160, 70, 255), IM_COL32(120, 190, 110, 255), IM_COL32(200, 100, 160, 255),
		IM_COL32(90, 200, 200, 255), IM_COL32(230, 110, 90, 255), IM_COL32(160, 140, 230, 255), IM_COL32(200, 200, 90, 255),
		IM_COL32(150, 150, 160, 255), IM_COL32(100, 210, 160, 255), IM_COL32(240, 140, 180, 255), IM_COL32(130, 170, 90, 255),
	};
	return colors[index % (sizeof(colors) / sizeof(colors[0]))];
}

std::string FormatCount(uint64_t value)
{
	char text[32];
	if (value >= 10000000ull)
	{
		snprintf(text, sizeof(text), "%.1fM", value / 1.0e6);
	}
	else if (value >= 10000ull)
	{
		snprintf(text, sizeof(text), "%.1fK", value / 1.0e3);
	}
	else
	{
		snprintf(text, sizeof(text), "%llu", (unsigned long long)value);
	}
	return text;
}

// What the panel shows: the averages of the last half second, renewed twice a second, so that the numbers stand still long
// enough to be read. A pass that doesn't run in every frame (the sun's farthest cascade is drawn every other frame) keeps
// its row for KeptSeconds, with its cost averaged over all the frames: rows that come and go move everything below them
struct ShownPass
{
	std::string Key;            // the names from the top level down (a repeated one numbered)
	Profiler::ScopeResult Pass; // as it last ran, with the averages in SmoothedGpuMs, Draws and Triangles
	double GpuMs = 0.0;         // summed over the half second so far
	uint64_t Draws = 0;
	uint64_t Triangles = 0;
	uint32_t Frames = 0;        // that it ran in
	uint32_t ShownFrames = 0;   // the same, of the half second shown
	double LastRan = 0.0;
};

struct ShownStats
{
	static constexpr double RenewSeconds = 0.5;
	static constexpr double KeptSeconds = 2.0;

	std::vector<ShownPass> Collected; // in recording order (a parent before its children)
	uint64_t LastFrame = 0;
	uint32_t Frames = 0;
	uint32_t TimedFrames = 0;
	double FrameGpuMs = 0.0;
	double NextRenewal = 0.0;

	std::vector<ShownPass> Passes;
	std::vector<CpuStats::Stage> Stages;
	std::set<std::string> ListedClasses; // the script classes with a row
	uint32_t PassFrames = 0;             // the half second's frames
	bool Timed = false;                  // the GPU's times are known
	double Fps = 0.0;
	double CpuMs = 0.0;
	double GpuMs = 0.0;
	uint32_t Draws = 0;
	uint64_t Triangles = 0;
	uint32_t RenderPasses = 0;

	void Collect(const Profiler::FrameResults& results, double now);
	void Renew(double now);
};

void ShownStats::Collect(const Profiler::FrameResults& results, double now)
{
	if (results.FrameNumber == LastFrame)
	{
		return;
	}
	LastFrame = results.FrameNumber;
	Frames++;
	if (results.Valid)
	{
		TimedFrames++;
		FrameGpuMs += results.GpuMs;
	}
	std::vector<std::string> parents; // the keys of the open scopes, by depth
	std::set<std::string> seen;
	size_t next = 0; // where a pass that has no row yet goes: after the one before it
	for (const Profiler::ScopeResult& scope : results.Scopes)
	{
		parents.resize((size_t)scope.Depth);
		const std::string path = (parents.empty() ? std::string() : parents.back() + "/") + scope.Name;
		std::string key = path;
		for (int repeat = 2; !seen.insert(key).second; repeat++)
		{
			key = path + "#" + std::to_string(repeat);
		}
		parents.push_back(key);

		auto found = std::find_if(Collected.begin(), Collected.end(), [&](const ShownPass& pass) { return pass.Key == key; });
		if (found == Collected.end())
		{
			// Not between a pass and its children that didn't run in this frame
			while (next < Collected.size() && Collected[next].Pass.Depth > scope.Depth)
			{
				next++;
			}
			found = Collected.insert(Collected.begin() + next, ShownPass());
			found->Key = key;
		}
		next = (size_t)(found - Collected.begin()) + 1;
		found->Pass = scope;
		found->GpuMs += results.Valid ? scope.GpuMs : 0.0;
		found->Draws += scope.Draws;
		found->Triangles += scope.Triangles;
		found->Frames++;
		found->LastRan = now;
	}
}

void ShownStats::Renew(double now)
{
	if (now < NextRenewal || Frames == 0)
	{
		return;
	}
	NextRenewal = now + RenewSeconds;
	Collected.erase(std::remove_if(Collected.begin(), Collected.end(), [&](const ShownPass& pass) { return now - pass.LastRan > KeptSeconds; }), Collected.end());
	Draws = 0;
	Triangles = 0;
	RenderPasses = 0;
	for (ShownPass& pass : Collected)
	{
		pass.Pass.SmoothedGpuMs = TimedFrames > 0 ? pass.GpuMs / TimedFrames : 0.0;
		pass.Pass.Draws = (uint32_t)((pass.Draws + Frames / 2) / Frames);
		pass.Pass.Triangles = (pass.Triangles + Frames / 2) / Frames;
		pass.ShownFrames = pass.Frames;
		if (pass.Pass.Depth == 0)
		{
			Draws += pass.Pass.Draws;
			Triangles += pass.Pass.Triangles;
			RenderPasses += pass.Pass.RenderPasses;
		}
		pass.GpuMs = 0.0;
		pass.Draws = 0;
		pass.Triangles = 0;
		pass.Frames = 0;
	}
	Passes = Collected;
	PassFrames = Frames;
	Timed = TimedFrames > 0;
	GpuMs = Timed ? FrameGpuMs / TimedFrames : 0.0;
	Fps = Profiler::GetFps();
	CpuMs = Profiler::GetSmoothedCpuFrameMs();
	Frames = 0;
	TimedFrames = 0;
	FrameGpuMs = 0.0;

	Stages = CpuStats::GetStages();
	for (const CpuStats::Stage& stage : Stages)
	{
		// A class near the limit doesn't come and go: it leaves well below it
		const std::string key = stage.Parent + "/" + stage.Name;
		if (stage.SmoothedMs >= CpuStats::LeastListedMs)
		{
			ListedClasses.insert(key);
		}
		else if (stage.SmoothedMs < CpuStats::LeastListedMs * 0.25)
		{
			ListedClasses.erase(key);
		}
	}
}

static ShownStats s_Shown;

// The CPU and GPU frame times of the last frames as two lines, with the 60 and 30 FPS marks
static void DrawFrameTimeGraph(float height)
{
	const auto& cpu = Profiler::GetCpuHistory();
	const auto& gpu = Profiler::GetGpuHistory();
	const uint32_t offset = Profiler::GetHistoryOffset();
	const uint32_t count = Profiler::HistorySize;

	float maxMs = 1000.0f / 60.0f;
	for (uint32_t i = 0; i < count; i++)
	{
		maxMs = std::max(maxMs, std::max(cpu[i], gpu[i]));
	}
	maxMs = std::min(maxMs * 1.1f, 100.0f); // a stall (loading a model) doesn't flatten the rest

	const ImVec2 size(ImGui::GetContentRegionAvail().x, height);
	const ImVec2 min = ImGui::GetCursorScreenPos();
	const ImVec2 max(min.x + size.x, min.y + size.y);
	ImGui::InvisibleButton("##FrameTimeGraph", size);
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(min, max, IM_COL32(25, 25, 30, 255), 3.0f);
	drawList->PushClipRect(min, max, true);

	auto yOf = [&](float ms) { return max.y - (std::min(ms, maxMs) / maxMs) * (size.y - 2.0f) - 1.0f; };
	for (float fps : { 60.0f, 30.0f })
	{
		const float ms = 1000.0f / fps;
		if (ms < maxMs)
		{
			const float y = yOf(ms);
			drawList->AddLine(ImVec2(min.x, y), ImVec2(max.x, y), IM_COL32(255, 255, 255, 50));
			char label[32];
			snprintf(label, sizeof(label), "%.0f FPS", fps);
			drawList->AddText(ImVec2(min.x + 4.0f, y - ImGui::GetTextLineHeight()), IM_COL32(255, 255, 255, 90), label);
		}
	}
	auto drawLine = [&](const std::array<float, Profiler::HistorySize>& values, ImU32 color) {
		std::vector<ImVec2> points;
		points.reserve(count);
		for (uint32_t i = 0; i < count; i++)
		{
			const float x = min.x + size.x * (float)i / (float)(count - 1);
			points.push_back(ImVec2(x, yOf(values[(offset + i) % count])));
		}
		drawList->AddPolyline(points.data(), (int)points.size(), color, ImDrawFlags_None, 1.5f);
	};
	const ImU32 cpuColor = IM_COL32(230, 180, 80, 255);
	const ImU32 gpuColor = IM_COL32(90, 170, 240, 255);
	drawLine(cpu, cpuColor);
	drawLine(gpu, gpuColor);
	drawList->PopClipRect();

	if (ImGui::IsItemHovered())
	{
		// The frame under the cursor
		const float t = (ImGui::GetIO().MousePos.x - min.x) / size.x;
		const uint32_t i = (uint32_t)glm::clamp(t * (count - 1) + 0.5f, 0.0f, (float)(count - 1));
		const float cpuMs = cpu[(offset + i) % count];
		const float gpuMs = gpu[(offset + i) % count];
		ImGui::SetTooltip("%u frames ago\nFrame (CPU): %.2f ms (%.0f FPS)\nGPU: %.2f ms", count - 1 - i, cpuMs, cpuMs > 0.0f ? 1000.0f / cpuMs : 0.0f, gpuMs);
	}
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(cpuColor), "Frame (CPU)");
	ImGui::SameLine();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(gpuColor), "GPU");
	ImGui::SameLine();
	ImGui::TextDisabled("last %u frames, up to %.1f ms", count, maxMs);
}

// The GPU frame as a bar: each top-level pass as wide as its share of the GPU time
static void DrawGpuTimeline(const std::vector<ShownPass>& passes)
{
	double total = 0.0;
	for (const ShownPass& shown : passes)
	{
		const Profiler::ScopeResult& scope = shown.Pass;
		if (scope.Depth == 0)
		{
			total += scope.SmoothedGpuMs;
		}
	}
	const ImVec2 size(ImGui::GetContentRegionAvail().x, 18.0f);
	const ImVec2 min = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("##GpuTimeline", size);
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(min, ImVec2(min.x + size.x, min.y + size.y), IM_COL32(25, 25, 30, 255), 3.0f);
	if (total <= 0.0)
	{
		return;
	}
	const float mouseX = ImGui::GetIO().MousePos.x;
	const bool hovered = ImGui::IsItemHovered();
	float x = min.x;
	int top = 0;
	for (const ShownPass& shown : passes)
	{
		const Profiler::ScopeResult& scope = shown.Pass;
		if (scope.Depth != 0)
		{
			continue;
		}
		const float width = (float)(scope.SmoothedGpuMs / total) * size.x;
		const ImVec2 a(x, min.y), b(x + width, min.y + size.y);
		drawList->AddRectFilled(a, b, GetPassColor(top));
		if (width > 40.0f)
		{
			drawList->PushClipRect(a, b, true);
			drawList->AddText(ImVec2(a.x + 3.0f, a.y + 2.0f), IM_COL32(20, 20, 20, 255), scope.Name.c_str());
			drawList->PopClipRect();
		}
		if (hovered && mouseX >= a.x && mouseX < b.x)
		{
			ImGui::SetTooltip("%s: %.3f ms (%.0f%% of the GPU frame)", scope.Name.c_str(), scope.SmoothedGpuMs, 100.0 * scope.SmoothedGpuMs / total);
		}
		x += width;
		top++;
	}
}

// The tooltip of a pass: what it does, and the GPU's statistics for a top-level one
static void PassTooltip(const Profiler::ScopeResult& scope, uint32_t ranFrames, uint32_t frames)
{
	ImGui::BeginTooltip();
	ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
	ImGui::Text("%s", scope.Name.c_str());
	if (scope.Description)
	{
		ImGui::Separator();
		ImGui::TextUnformatted(scope.Description);
	}
	if (ranFrames < frames)
	{
		ImGui::Separator();
		ImGui::Text("Ran in %u of the last %u frames: its numbers are averages over all of them", ranFrames, frames);
	}
	if (scope.HasStatistics)
	{
		using P = Profiler;
		ImGui::Separator();
		ImGui::TextDisabled("Pipeline statistics (counted by the GPU)");
		ImGui::Text("Vertices read: %s", FormatCount(scope.Statistics[P::InputVertices]).c_str());
		ImGui::Text("Vertex shader runs: %s", FormatCount(scope.Statistics[P::VertexShaderInvocations]).c_str());
		ImGui::Text("Primitives assembled: %s", FormatCount(scope.Statistics[P::InputPrimitives]).c_str());
		ImGui::Text("Primitives rasterized: %s (the rest were culled or off screen)", FormatCount(scope.Statistics[P::ClippingPrimitives]).c_str());
		ImGui::Text("Fragment shader runs: %s", FormatCount(scope.Statistics[P::FragmentShaderInvocations]).c_str());
		const uint64_t pixels = (uint64_t)scope.TargetWidth * scope.TargetHeight;
		if (pixels > 0 && scope.RenderPasses == 1)
		{
			ImGui::Text("Shading per pixel: %.2fx (%u x %u target)", (double)scope.Statistics[P::FragmentShaderInvocations] / pixels,
				scope.TargetWidth, scope.TargetHeight);
			ImGui::TextDisabled("Above 1: overdraw, pixels shaded more than once");
		}
	}
	ImGui::PopTextWrapPos();
	ImGui::EndTooltip();
}

// The CPU's stages (CpuStats), smoothed: the main loop's, each opening to the stages inside it (the renderer's Draw, the
// game in the update), with what a stage spent outside the stages inside it ("other") and what the frame spent outside
// every stage
static void DrawCpuStages(double frameMs)
{
	const std::vector<CpuStats::Stage>& stages = s_Shown.Stages;
	if (stages.empty())
	{
		ImGui::TextDisabled("Not measured yet");
		return;
	}
	const ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_Resizable;
	if (!ImGui::BeginTable("##CpuStages", 3, tableFlags))
	{
		return;
	}
	ImGui::TableSetupColumn("Stage", ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableSetupColumn("CPU ms", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("000.000").x);
	ImGui::TableSetupColumn("%", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("000").x);
	ImGui::TableHeadersRow();
	const double total = frameMs > 0.0 ? frameMs : 1.0;
	auto values = [&](double ms)
	{
		ImGui::TableNextColumn();
		ImGui::Text("%.3f", ms);
		ImGui::TableNextColumn();
		ImGui::Text("%.0f", 100.0 * ms / total);
	};
	// A stage's row, then (open) the stages inside it, at any depth, and what it spent outside them
	auto row = [&](auto&& self, const CpuStats::Stage& stage, int id) -> void
	{
		double childSum = 0.0;
		bool hasChildren = false;
		for (const CpuStats::Stage& child : stages)
		{
			if (child.Parent == stage.Name)
			{
				hasChildren = true;
				childSum += child.SmoothedMs;
			}
		}
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::PushID(id);
		// The scripts' stages start closed: their classes are many
		const bool scripts = stage.Name == CpuStats::StageScriptsUpdate || stage.Name == CpuStats::StageScriptsFixedUpdate;
		const ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanFullWidth |
			(hasChildren ? (scripts ? ImGuiTreeNodeFlags_None : ImGuiTreeNodeFlags_DefaultOpen) : (ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen));
		const bool open = ImGui::TreeNodeEx(stage.Name.c_str(), flags);
		values(stage.SmoothedMs);
		if (hasChildren && open)
		{
			for (size_t c = 0; c < stages.size(); c++)
			{
				if (stages[c].Parent == stage.Name && (!CpuStats::IsScriptClass(stages[c]) || s_Shown.ListedClasses.count(stages[c].Parent + "/" + stages[c].Name) > 0))
				{
					self(self, stages[c], (int)c);
				}
			}
			// Always there, also when it is next to nothing: a row that comes and goes moves the ones below it
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextDisabled("    (other)");
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("The stage's time outside the stages measured inside it");
			}
			values(std::max(stage.SmoothedMs - childSum, 0.0));
			ImGui::TreePop();
		}
		ImGui::PopID();
	};
	double topSum = 0.0;
	for (size_t i = 0; i < stages.size(); i++)
	{
		if (stages[i].Parent.empty())
		{
			topSum += stages[i].SmoothedMs;
			row(row, stages[i], (int)i);
		}
	}
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextDisabled("(between the stages)");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The frame's time outside the main loop's stages");
	}
	values(std::max(frameMs - topSum, 0.0));
	ImGui::EndTable();
}

// What is in the GPU's memory, the largest first (RHI/GpuMemory.h; the log's list: --gpu-memory)
static void MemoryTable()
{
	constexpr double MB = 1024.0 * 1024.0;
	const RHI::GpuMemoryTotals totals = RHI::GetGpuMemoryTotals();
	char label[128];
	snprintf(label, sizeof(label), "Memory: %.0f MB (textures %.0f, buffers %.0f)###GpuMemory", totals.GetAll() / MB, totals.Textures / MB, totals.Buffers / MB);
	const bool open = ImGui::TreeNode(label);
	ImGui::SetItemTooltip("The textures and buffers of the scene, the renderer and the editor. Not in it: the window's pictures and what the\n"
		"driver keeps for itself.");
	if (!open)
	{
		return;
	}
	if (ImGui::BeginTable("GpuMemoryUse", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
	{
		constexpr size_t Rows = 30;
		const std::vector<RHI::GpuMemoryUse> uses = RHI::GetGpuMemoryUse();
		for (size_t i = 0; i < uses.size() && i < Rows; i++)
		{
			const RHI::GpuMemoryUse& use = uses[i];
			const size_t slash = use.Name.find_last_of('/'); // (a file's: its path is long)
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::Text("%7.1f MB", use.Bytes / MB);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(use.Name.empty() ? "(no name)" : use.Name.c_str() + (slash == std::string::npos ? 0 : slash + 1));
			ImGui::SetItemTooltip("%s", use.Name.c_str());
			ImGui::TableNextColumn();
			ImGui::TextDisabled("%s%s", use.Count > 1 ? (std::to_string(use.Count) + " x ").c_str() : "", use.Kind.c_str());
		}
		ImGui::EndTable();
	}
	ImGui::TreePop();
}

// What the renderer uses of a GPU, whether this one has it, and what happens without it (RHI/GpuFeatures.h)
static void FeatureTable()
{
	if (!ImGui::TreeNode("What it can do"))
	{
		return;
	}
	const ImVec4 yes(0.55f, 0.9f, 0.55f, 1.0f), no(1.0f, 0.8f, 0.45f, 1.0f);
	if (ImGui::BeginTable("GpuFeatures", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
	{
		const RHI::Device& device = *RHI::GetDevice();
		const auto row = [&](const char* name, bool isThere, const std::string& state)
		{
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(name);
			const bool isHovered = ImGui::IsItemHovered();
			ImGui::TableNextColumn();
			ImGui::TextColored(isThere ? yes : no, "%s", state.c_str());
			return isHovered || ImGui::IsItemHovered();
		};
		for (const RHI::FeatureInfo& info : RHI::GetFeatureTable())
		{
			if (info.Need == RHI::FeatureNeed::NotUsed)
			{
				continue;
			}
			const bool isThere = device.QueryFeatureSupport(info.Features[0]);
			const char* state = !RHI::IsSwitchedOff(info.Features[0]) ? (isThere ? "yes" : "no") :
				RHI::IsBasicLevel() && RHI::IsLeftOutAtBasicLevel(info.Features[0]) ? "not at the Basic level" : "switched off (--without)";
			if (row(info.Name, isThere, state))
			{
				ImGui::SetTooltip("Used for: %s\nWithout it: %s", info.Use, info.Without);
			}
		}
		for (const RHI::LimitInfo& info : RHI::GetLimitTable())
		{
			const uint32_t value = device.GetLimits().*info.Value;
			const uint32_t least = info.GetLeast(RHI::GetRendererLevel());
			if (row(info.Name, value >= least, std::to_string(value) + " (needed: " + std::to_string(least) + ")"))
			{
				ImGui::SetTooltip("Used for: %s", info.Use);
			}
		}
		ImGui::EndTable();
	}
	ImGui::TreePop();
}

void OnImGuiRenderRendererStats()
{
	if (!s_ShowRendererStats)
	{
		return;
	}
	ImGui::SetNextWindowSize(ImVec2(460.0f, 640.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Renderer Stats", &s_ShowRendererStats))
	{
		ImGui::End();
		return;
	}
	s_Shown.Collect(Profiler::GetResults(), ImGui::GetTime());
	s_Shown.Renew(ImGui::GetTime());
	const double cpuMs = s_Shown.CpuMs;
	const double gpuMs = s_Shown.GpuMs;

	// The frame rate, and what limits it
	ImGui::SetWindowFontScale(1.6f);
	const float fpsWidth = ImGui::CalcTextSize("0000 FPS").x; // the times beside it don't move with the number's digits
	ImGui::Text("%.0f FPS", s_Shown.Fps);
	ImGui::SetWindowFontScale(1.0f);
	ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + fpsWidth + ImGui::GetStyle().ItemSpacing.x);
	ImGui::BeginGroup();
	ImGui::Text("Frame: %.2f ms", cpuMs);
	if (s_Shown.Timed)
	{
		ImGui::Text("GPU:   %.2f ms", gpuMs);
	}
	else
	{
		ImGui::TextDisabled("GPU: no timestamps on this device");
	}
	ImGui::EndGroup();
	if (s_Shown.Timed && cpuMs > 0.0)
	{
		const bool gpuBound = gpuMs > cpuMs * 0.75;
		ImGui::TextColored(gpuBound ? ImVec4(0.55f, 0.75f, 1.0f, 1.0f) : ImVec4(1.0f, 0.8f, 0.45f, 1.0f), gpuBound ? "GPU-bound" : "CPU-bound");
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip(gpuBound
				? "The GPU's work takes most of the frame: fewer or cheaper pixels and passes (resolution, shadows, reflections) "
				  "raise the frame rate."
				: "The GPU finishes early and waits: the frame time is the CPU's (the editor UI, scene updates, recording "
				  "commands, waiting for the GPU at the end of each frame). Cheaper GPU work won't raise the frame rate much.");
		}
		ImGui::SameLine();
		ImGui::TextDisabled("(GPU busy %.0f%% of the frame)", 100.0 * std::min(gpuMs / cpuMs, 1.0));
	}
	ImGui::Checkbox("FPS in the viewport", &s_ShowViewportFps);

	ImGui::Spacing();
	DrawFrameTimeGraph(80.0f);

	// The passes
	ImGui::Spacing();
	ImGui::SeparatorText("GPU passes (averages of half a second)");
	if (!s_Shown.Timed)
	{
		ImGui::TextDisabled("The GPU's timestamps aren't available: only the counts are shown");
	}
	DrawGpuTimeline(s_Shown.Passes);
	ImGui::TextDisabled("%u draw calls, %s triangles, %u render passes", s_Shown.Draws, FormatCount(s_Shown.Triangles).c_str(), s_Shown.RenderPasses);

	// Top-level passes that ran before but not lately (turned off: no water, no point light shadows...)
	static std::vector<std::pair<std::string, const char*>> s_KnownPasses;
	for (const ShownPass& shown : s_Shown.Passes)
	{
		const Profiler::ScopeResult& scope = shown.Pass;
		if (scope.Depth == 0 && std::find_if(s_KnownPasses.begin(), s_KnownPasses.end(), [&](const auto& p) { return p.first == scope.Name; }) == s_KnownPasses.end())
		{
			s_KnownPasses.push_back({ scope.Name, scope.Description });
		}
	}

	const ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_Resizable;
	if (ImGui::BeginTable("##Passes", 6, tableFlags))
	{
		ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_WidthStretch);
		// Fixed widths: fitted to their contents, the columns moved with every digit
		auto column = [](const char* name, const char* widest)
		{
			ImGui::TableSetupColumn(name, ImGuiTableColumnFlags_WidthFixed, std::max(ImGui::CalcTextSize(name).x, ImGui::CalcTextSize(widest).x));
		};
		column("GPU ms", "00.000");
		column("%", "000");
		column("Draws", "00000");
		column("Triangles", "0000.0K");
		column("Target", "0000x0000");
		ImGui::TableHeadersRow();

		const double total = gpuMs > 0.0 ? gpuMs : 1.0;
		int top = -1;
		// The scopes are in recording order, a parent before its children: a tree node per scope; a closed node skips its
		// children (the scopes after it with a greater depth), an open one is popped when its subtree ends
		const std::vector<ShownPass>& scopes = s_Shown.Passes;
		std::vector<int> openDepths; // the open tree nodes that have children
		for (size_t i = 0; i < scopes.size();)
		{
			const Profiler::ScopeResult& scope = scopes[i].Pass;
			top += scope.Depth == 0 ? 1 : 0;
			const bool hasChildren = i + 1 < scopes.size() && scopes[i + 1].Pass.Depth > scope.Depth;

			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::PushID(scopes[i].Key.c_str());
			if (scope.Depth == 0)
			{
				// The pass's color in the timeline
				const ImVec2 p = ImGui::GetCursorScreenPos();
				const float h = ImGui::GetTextLineHeight();
				ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 2.0f), ImVec2(p.x + 4.0f, p.y + h - 2.0f), GetPassColor(top));
				ImGui::SetCursorScreenPos(ImVec2(p.x + 8.0f, p.y));
			}
			ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanFullWidth;
			flags |= hasChildren ? (scope.Depth == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0) : (ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen);
			const bool open = ImGui::TreeNodeEx(scope.Name.c_str(), flags);
			if (hasChildren && open)
			{
				openDepths.push_back(scope.Depth);
			}
			if (ImGui::IsItemHovered())
			{
				PassTooltip(scope, scopes[i].ShownFrames, s_Shown.PassFrames);
			}
			ImGui::TableNextColumn();
			ImGui::Text("%.3f", scope.SmoothedGpuMs);
			ImGui::TableNextColumn();
			ImGui::Text("%.0f", 100.0 * scope.SmoothedGpuMs / total);
			ImGui::TableNextColumn();
			ImGui::Text("%u", scope.Draws);
			ImGui::TableNextColumn();
			ImGui::Text("%s", FormatCount(scope.Triangles).c_str());
			ImGui::TableNextColumn();
			if (scope.TargetWidth > 0)
			{
				ImGui::Text(scope.RenderPasses > 1 ? "%ux%u (x%u)" : "%ux%u", scope.TargetWidth, scope.TargetHeight, scope.RenderPasses);
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("%u render pass(es); the last one drew into a %u x %u image", scope.RenderPasses, scope.TargetWidth, scope.TargetHeight);
				}
			}
			else
			{
				ImGui::TextDisabled("-");
			}
			ImGui::PopID();

			size_t next = i + 1;
			if (hasChildren && !open)
			{
				while (next < scopes.size() && scopes[next].Pass.Depth > scope.Depth)
				{
					next++;
				}
			}
			const int nextDepth = next < scopes.size() ? scopes[next].Pass.Depth : -1;
			while (!openDepths.empty() && openDepths.back() >= nextDepth)
			{
				ImGui::TreePop();
				openDepths.pop_back();
			}
			i = next;
		}

		// Passes that didn't run lately
		for (const auto& [name, description] : s_KnownPasses)
		{
			bool ran = false;
			for (const ShownPass& shown : scopes)
			{
				ran |= shown.Pass.Depth == 0 && shown.Pass.Name == name;
			}
			if (ran)
			{
				continue;
			}
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextDisabled("    %s (off)", name.c_str());
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("Not running%s%s", description ? ":\n" : "", description ? description : "");
			}
		}
		ImGui::EndTable();
	}
	ImGui::TextDisabled("Hover a pass for what it does and the GPU's counts");

	// The CPU's side of the frame: where the time between two frames goes
	ImGui::Spacing();
	ImGui::SeparatorText("CPU stages (smoothed)");
	DrawCpuStages(cpuMs);
	ImGui::TextDisabled("The main loop's stages; Update and Draw open to the game's and the renderer's own");

	// The scene
	ImGui::Spacing();
	ImGui::SeparatorText("Scene");
	uint32_t modelCount = 0, meshCount = 0;
	uint64_t triangleCount = 0;
	for (EntityID model : GetModels(s_Scene))
	{
		if (Ref<Model> modelRef = GetModel(s_Scene, model))
		{
			modelCount++;
			for (const auto& mesh : modelRef->GetMeshes())
			{
				meshCount++;
				triangleCount += mesh->IndexCount / 3;
			}
		}
	}
	ImGui::Text("%u models, %u meshes, %s triangles", modelCount, meshCount, FormatCount(triangleCount).c_str());

	// Frustum culling of the main view (this frame's recording, a frame ahead of the passes above)
	const Renderer::CullingStats& culling = Renderer::GetCullingStats();
	ImGui::Text("Main view: %u of %u meshes drawn, %u outside, %u hidden", culling.Meshes - culling.Culled - culling.Hidden, culling.Meshes,
		culling.Culled, culling.Hidden);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Frustum culling: before the G-Buffer Prepass and the Scene pass, each mesh's bounding box (turned with\n"
			"the mesh) is tested against the camera's view; a mesh entirely outside it isn't drawn in them.\n"
			"Skinned meshes (%u of them) are tested with a looser box: their bones move them out of their own.\n"
			"Occlusion culling: of those inside it, the ones hidden behind others aren't drawn either.\n"
			"The shadow maps cull against their own views; the water's reflection and ray tracing see every mesh.", culling.Skinned);
	}
	ImGui::Checkbox("Frustum Culling", &s_ViewOptions.FrustumCulling);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Off: every mesh is drawn, to compare the frame times and to check that culling changes nothing on screen");
	}
	ImGui::SameLine();
	ImGui::Checkbox("Occlusion Culling", &s_ViewOptions.OcclusionCulling);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Meshes hidden behind others (walls, buildings, hills) aren't drawn: their boxes are behind the depth of an\n"
			"earlier frame, a frame or two old. Where the camera or something else moved, more is drawn, to miss nothing.\n"
			"Works with Frustum Culling on, from %d meshes in view. Off: to compare the frame times and the picture",
			(int)OcclusionCulling::LeastMeshes);
	}
	ImGui::Checkbox("Freeze", &s_ViewOptions.FreezeCulling);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Keeps culling against the view of the moment it was turned on: move the camera out of it to see\n"
			"what is culled (with Show Culled: the frozen view as a yellow frustum)");
	}
	ImGui::SameLine();
	ImGui::Checkbox("Show Culled", &s_ViewOptions.ShowCulled);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The bounding boxes of the meshes outside the view in red, of those hidden behind others in blue,\n"
			"and the frozen view's frustum in yellow");
	}
	const MeshInstancing::Stats& instancing = MeshInstancing::GetStats();
	ImGui::Text("Instanced: %u meshes in %u draws", instancing.Copies, instancing.Draws);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The main view's repeated static meshes (the same mesh of a model with the same material, 2 or more in\n"
			"view): one instanced draw for all their copies in the G-Buffer Prepass and the Scene pass, instead of one each.\n"
			"Only copies that didn't move since the last frame (a moving door or lift is drawn alone, with its motion).\n"
			"Not instanced: skinned meshes, terrains, glass, view models; the shadow maps draw every mesh alone.");
	}
	ImGui::Checkbox("Mesh Instancing", &s_ViewOptions.MeshInstancing);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Off: one draw per mesh, to compare the frame times and the draw count, and to check that the picture\n"
			"doesn't change");
	}
	ImGui::SameLine();
	ImGui::Checkbox("Show Instanced", &s_ViewOptions.ShowInstanced);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The meshes drawn instanced tinted cyan");
	}
	{
		const Renderer::LodStats& lods = Renderer::GetLodStats();
		ImGui::Text("Model LOD: %u / %u / %u / %u models at LOD0-3, %.1fk of %.1fk triangles", lods.Models[0], lods.Models[1], lods.Models[2],
			lods.Models[3], lods.Triangles / 1000.0f, lods.FullTriangles / 1000.0f);
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("The models with levels of detail (meshes named _LOD1, _LOD2, _LOD3 in their file) by the level they are\n"
				"drawn at: by their distance from the camera in their own size (a guard at LOD1 from about 15 m, LOD2 from 36 m),\n"
				"nearer through a scope's zoom. Every pass draws that level (the shadows, the minimap). The triangles: those\n"
				"models' at their levels, and at full detail (before frustum culling)");
		}
		static const char* lodModes[] = { "By distance", "LOD0 only", "LOD1", "LOD2", "LOD3" };
		int lodMode = s_ViewOptions.ModelLod + 1;
		ImGui::SetNextItemWidth(160.0f);
		if (ImGui::Combo("Model LOD", &lodMode, lodModes, IM_ARRAYSIZE(lodModes)))
		{
			s_ViewOptions.ModelLod = lodMode - 1;
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Which level of detail the models with levels are drawn at: by distance, or all at one level (a model with\n"
				"fewer levels at its last), to compare the frame times and to look at a level up close");
		}
		ImGui::SameLine();
		ImGui::Checkbox("Show Model LOD", &s_ViewOptions.ShowModelLod);
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("The models drawn at a lower level of detail in a plain color: LOD1 yellow, LOD2 orange, LOD3 red");
		}
	}
	ImGui::Checkbox("Terrain LOD", &s_ViewOptions.TerrainLod);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Terrains' levels of detail: each chunk is drawn with as few of its heights as keep its shape within the\n"
			"terrain's LOD Tolerance at its distance (every 2nd height up to every 64th; physics always has every height).\n"
			"Off: every chunk with every height, to compare the frame times and the look");
	}
	ImGui::SameLine();
	ImGui::Checkbox("Show Terrain LOD", &s_ViewOptions.ShowTerrainLod);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Each terrain chunk tinted by its level: every height green, then yellow, orange, red, purple, blue,\n"
			"and gray for every 64th height (a chunk as two triangles)");
	}
	ImGui::Checkbox("Foliage", &s_ViewOptions.Foliage);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The terrains' foliage (trees, bushes): off, none is drawn, to compare the frame times");
	}
	ImGui::SameLine();
	ImGui::Checkbox("Show Foliage Cells", &s_ViewOptions.ShowFoliageCells);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("The foliage's cells as boxes: green the ones the camera's view draws, gray the ones culled (outside\n"
			"the view, or beyond the foliage's Draw Distance). With Freeze, the frozen view's");
	}
	{
		static const char* lodModes[] = { "By distance", "Models only", "Impostors only" };
		int lodMode = (int)s_ViewOptions.FoliageLod;
		ImGui::SetNextItemWidth(160.0f);
		if (ImGui::Combo("Foliage LOD", &lodMode, lodModes, IM_ARRAYSIZE(lodModes)))
		{
			s_ViewOptions.FoliageLod = (ViewOptions::FoliageLodMode)lodMode;
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("How the foliage's copies are drawn: by distance (a species' model near the camera, its impostor beyond its\n"
				"Impostor Distance), its models only (to compare), or its impostors only, at any distance (to look at them up close).\n"
				"A species without an impostor is its model in every mode");
		}
		ImGui::SameLine();
		ImGui::Checkbox("Show Impostors", &s_ViewOptions.ShowImpostors);
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("The impostors' cards tinted magenta: which copies are drawn as cards (beyond their species' Impostor\n"
				"Distance), and where the models cross-fade into them");
		}
	}
	{
		const FoliageRenderer::Stats& foliage = FoliageRenderer::GetStats();
		if (foliage.Copies > 0)
		{
			ImGui::Text("Foliage: %u of %u copies drawn, %u of %u cells, %u species", foliage.CopiesDrawn + foliage.ImpostorsDrawn, foliage.Copies,
				foliage.CellsDrawn, foliage.Cells, foliage.Species);
			ImGui::Text("  %u as models, %u as impostors (%u cross-fading)", foliage.CopiesDrawn, foliage.ImpostorsDrawn, foliage.Fading);
		}
	}
	uint32_t shadowedPointLights = 0, shadowedSpotLights = 0;
	Renderer::GetShadowedLightCounts(shadowedPointLights, shadowedSpotLights);
	ImGui::Text("%zu point lights (%u with shadows), %zu spot lights (%u with shadows)", s_Lights.PointLights.size(), shadowedPointLights,
		s_Lights.SpotLights.size(), shadowedSpotLights);
	ImGui::Text("Viewport: %u x %u", Renderer::GetViewportWidth(), Renderer::GetViewportHeight());
	if (const glm::uvec2 size = Renderer::GetRenderSize(); size.x != Renderer::GetViewportWidth() || size.y != Renderer::GetViewportHeight())
	{
		ImGui::SameLine();
		ImGui::Text("(the scene drawn at %u x %u: render scale %.0f %%)", size.x, size.y, Renderer::GetRenderScale() * 100.0f);
	}

	// The GPU
	ImGui::Spacing();
	ImGui::SeparatorText("GPU");
	const Renderer::GPUInfo gpu = Renderer::GetGPUInfo();
	ImGui::Text("%s", gpu.Name.c_str());
	ImGui::Text("%s", gpu.API.c_str());
	if (!gpu.Driver.empty())
	{
		ImGui::SameLine();
		ImGui::Text(", driver %s", gpu.Driver.c_str());
	}
	if (const int used = RHI::GetGpuChoice().Index; used >= 0 && used < (int)RHI::GetGpus().size())
	{
		if (const std::optional<RHI::GpuSpeed> speed = RHI::FindGpuSpeed(RHI::GetGpus()[used]); speed && speed->Speed > 0.0f)
		{
			ImGui::Text("Speed %.0f, ray tracing %.0f", speed->Speed, speed->RayTracingSpeed);
			ImGui::SetItemTooltip("As measured by a short test (an NVIDIA GeForce RTX 3070 Ti has 100). The Automatic quality level goes by it, and the\n"
				"choice among several GPUs. Measured again for a new driver.");
		}
	}
	FeatureTable();
	MemoryTable();

	ImGui::End();
}
