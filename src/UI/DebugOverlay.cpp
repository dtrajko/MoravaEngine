#include "DebugOverlay.h"

#include "UIFont.h"
#include "UILayout.h"

#include "Core/Application.h"

#include "Scene/Scene.h"

#include "Game/GameLoop.h"
#include "Game/GameSystems.h"

#include "Renderer/Resources/Model.h" // the scene's components hold models

#include "Scripting/ScriptHost.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>


DebugOverlayGame DebugOverlayGame::Gather(const GameLoop& loop, GameSystems& systems, const Scene& scene, const std::string& sceneName)
{
	DebugOverlayGame game;
	game.SceneName = sceneName;
	game.Entities = (uint32_t)scene.GetEntityCount();
	game.StepsPerSecond = loop.GetStepsPerSecond();
	game.TimeScale = loop.GetTimeScale();
	game.GameTime = loop.GetGameTime();
	game.Physics = systems.GetPhysics().GetStats();
	game.ScriptInstances = (uint32_t)systems.GetScripts().GetInstanceCount();
	game.ScriptExceptions = systems.GetScripts().GetExceptionCount();
	game.Managed = ScriptHost::GetMemory(game.ManagedBytes, game.Collections);
	game.Audio = systems.GetAudio().GetStats();
	return game;
}

namespace
{
	// The overlay's look, in pixels before the content scale
	constexpr float FontPixels = 14.0f;
	constexpr float Margin = 8.0f;      // from the view's corner
	constexpr float Padding = 8.0f;     // inside the panel
	constexpr float ColumnGap = 16.0f;  // between a row's name and its value
	constexpr float GraphHeight = 40.0f;
	constexpr float GraphMinWidth = 240.0f;
	constexpr float GraphTopMs = 50.0f; // a bar this long fills the graph
	// The panel is this wide at least, and never narrower than it was while shown: a value that grows (a flash among the
	// point lights) doesn't move every row sideways
	constexpr float PanelMinWidth = 400.0f;
	// The numbers are taken this often (seconds; the frame graph each frame): read, not a blur of every frame's
	constexpr double RefreshSeconds = 0.25;

	const glm::vec4 TextColor(0.92f, 0.92f, 0.92f, 1.0f);
	const glm::vec4 DimColor(0.62f, 0.62f, 0.62f, 1.0f);
	const glm::vec4 HeaderColor(1.0f, 0.78f, 0.35f, 1.0f);
	const glm::vec4 WarningColor(1.0f, 0.4f, 0.35f, 1.0f);
	const glm::vec4 PanelColor(0.0f, 0.0f, 0.0f, 0.62f);

	struct Row
	{
		enum class Kind { Text, Graph, Space } Type = Kind::Text;
		std::string Name;
		std::string Value;
		glm::vec4 NameColor = DimColor;
		glm::vec4 ValueColor = TextColor;
		bool StartsSection = false; // the space before a heading: a column can end here
	};

	std::string Format(const char* format, ...)
	{
		char buffer[256];
		va_list args;
		va_start(args, format);
		std::vsnprintf(buffer, sizeof(buffer), format, args);
		va_end(args);
		return buffer;
	}

	// A number in a field of width characters, padded on the left with figure spaces (U+2007: as wide as a digit in the
	// overlay's tabular digits), so the units after it stay put
	std::string Number(double value, int width, int decimals)
	{
		const std::string text = Format("%*.*f", width, decimals, value);
		std::string padded;
		size_t i = 0;
		for (; i < text.size() && text[i] == ' '; i++)
		{
			padded += "\xE2\x80\x87";
		}
		return padded + text.substr(i);
	}

	std::string Milliseconds(double ms)
	{
		return Number(ms, 5, 2) + " ms";
	}

	// A share of a frame: " 4.25 ms   12 %"
	std::string Share(double ms, double total)
	{
		return total > 0.0 ? Milliseconds(ms) + "  " + Number(100.0 * ms / total, 3, 0) + " %" : Milliseconds(ms);
	}

	std::string FormatCount(uint64_t count)
	{
		if (count >= 1000000)
		{
			return Format("%.2f M", (double)count / 1000000.0);
		}
		if (count >= 10000)
		{
			return Format("%.1f k", (double)count / 1000.0);
		}
		return Format("%llu", (unsigned long long)count);
	}

	void AddRow(std::vector<Row>& rows, const std::string& name, const std::string& value, const glm::vec4& valueColor = TextColor)
	{
		Row row;
		row.Name = name;
		row.Value = value;
		row.ValueColor = valueColor;
		rows.push_back(row);
	}

	void AddHeader(std::vector<Row>& rows, const std::string& name, const std::string& value = "")
	{
		rows.push_back({ Row::Kind::Space });
		rows.back().StartsSection = true;
		Row row;
		row.Name = name;
		row.Value = value;
		row.NameColor = HeaderColor;
		row.ValueColor = HeaderColor;
		rows.push_back(row);
	}

	// The end of a list of times: what the rows above it leave out, and the whole
	void AddTotal(std::vector<Row>& rows, const std::string& other, const std::string& total, double shownMs, double totalMs)
	{
		if (totalMs - shownMs >= 0.01)
		{
			AddRow(rows, other, Share(totalMs - shownMs, totalMs));
		}
		AddRow(rows, total, Share(totalMs, totalMs));
		rows.back().NameColor = TextColor;
	}

	// Green for 60 frames per second or more, yellow down to 30, red below
	glm::vec4 FrameTimeColor(float ms)
	{
		if (ms <= 17.5f)
		{
			return glm::vec4(0.35f, 0.85f, 0.4f, 0.9f);
		}
		if (ms <= 34.0f)
		{
			return glm::vec4(0.95f, 0.8f, 0.25f, 0.9f);
		}
		return glm::vec4(0.95f, 0.3f, 0.25f, 0.9f);
	}

	std::vector<Row> MakeRows(const DebugOverlayFrame& frame, const DebugOverlayGame* game, const std::string& sceneName, const std::string& projectName)
	{
		std::vector<Row> rows;
		// What the window's title says too: the system, the build and the graphics API; then the GPU and its driver
		AddRow(rows, "OS", Application::GetOSName());
		AddRow(rows, "Arch", Application::GetArchitectureName());
		// The build's configuration (CMake's): a Debug or RelWithDebInfo build's frame rate is not the game's, so any but
		// Release is shown in the heading's amber
		const std::string build = Application::GetBuildConfig();
		AddRow(rows, "Build", build, build == "Release" ? TextColor : HeaderColor);
		if (!frame.API.empty())
		{
			AddRow(rows, "API", frame.API);
		}
		if (!frame.RunsOn.empty())
		{
			AddRow(rows, "Runs on", frame.RunsOn);
		}
		if (!frame.Device.empty())
		{
			AddRow(rows, "Device", frame.Device);
		}
		if (!frame.Driver.empty())
		{
			AddRow(rows, "Driver version", frame.Driver);
		}
		// The scene's project (none: a scene on its own, without a project or from outside the open one's folder)
		if (!projectName.empty())
		{
			AddRow(rows, "Project", projectName, HeaderColor);
		}
		const std::string& scene = game && !game->SceneName.empty() ? game->SceneName : sceneName;
		AddRow(rows, "Scene", scene.empty() ? "(unsaved)" : scene, scene.empty() ? DimColor : HeaderColor);
		AddRow(rows, "FPS", Number(frame.Fps, 4, 0) + "   " + Milliseconds(frame.CpuMs));
		if (!frame.Resolution.empty())
		{
			AddRow(rows, "Resolution", frame.Resolution);
		}
		if (!frame.Quality.empty())
		{
			AddRow(rows, "Quality", frame.Quality);
		}
		if (!frame.RenderScale.empty())
		{
			AddRow(rows, "Render scale", frame.RenderScale);
		}
		if (!frame.Level.empty())
		{
			AddRow(rows, "Renderer", frame.Level, HeaderColor);
		}
		if (!frame.SwitchedOff.empty())
		{
			AddRow(rows, "Switched off", frame.SwitchedOff, HeaderColor);
		}
		if (!frame.VSync.empty())
		{
			AddRow(rows, "VSync", frame.VSync);
		}
		if (frame.FramesInFlight > 0)
		{
			AddRow(rows, "Frames in flight", Format("%u", frame.FramesInFlight));
		}
		if (!frame.FrameRateLimit.empty())
		{
			AddRow(rows, "Frame rate limit", frame.FrameRateLimit);
		}
		if (!frame.Antialiasing.empty())
		{
			AddRow(rows, "Antialiasing", frame.Antialiasing);
		}
		AddRow(rows, "GPU", frame.GpuValid ? Milliseconds(frame.GpuMs) : "not measured");
		if (!frame.GpuHealth.empty())
		{
			AddRow(rows, "GPU clock", frame.GpuHealth, frame.GpuIsSlowed ? WarningColor : TextColor);
		}
		rows.push_back({ Row::Kind::Graph });
		AddRow(rows, "Draw calls", FormatCount(frame.Draws) + ", " + FormatCount(frame.Triangles) + " triangles");
		AddRow(rows, "Meshes", Format("%u, %u outside, %u hidden", frame.Meshes, frame.Culled, frame.Hidden));
		if (!frame.Particles.empty())
		{
			AddRow(rows, "Particles", frame.Particles);
		}
		if (!frame.Trails.empty())
		{
			AddRow(rows, "Trails", frame.Trails);
		}
		if (!frame.Decals.empty())
		{
			AddRow(rows, "Decals", frame.Decals);
		}
		if (!frame.Foliage.empty())
		{
			AddRow(rows, "Foliage", frame.Foliage);
		}

		// The lights: the direct light, and how many point and spot lights (on, casting shadows; past the shaders' most in
		// red: those are left out)
		if (frame.LightCounts.Valid)
		{
			const DebugOverlayFrame::Lights& l = frame.LightCounts;
			AddHeader(rows, "Lights");
			AddRow(rows, "Direct light", !l.Sun ? "none" : !l.SunOn ? "off" :
				Format("on, %.2f, %s", l.SunIntensity, l.SunShadows ? "shadows" : "no shadows"), l.Sun ? TextColor : DimColor);
			auto count = [](uint32_t all, uint32_t on, uint32_t shadowed, uint32_t seen, uint32_t drawn)
			{
				std::string text = Format("%u", all);
				if (on != all)
				{
					text += Format(", %u on", on);
				}
				if (shadowed > 0)
				{
					text += Format(", %u with shadows (%u seen, %u drawn)", shadowed, seen, drawn);
				}
				return text;
			};
			std::string point = count(l.Point, l.PointOn, l.PointShadowed, l.PointShadowsSeen, l.PointShadowsDrawn);
			if (l.Flashes > 0)
			{
				point += Format(" + %u %s", l.Flashes, l.Flashes == 1 ? "flash" : "flashes");
			}
			const bool pointOver = l.PointOn + l.Flashes > l.MaxPoint;
			if (pointOver)
			{
				point += Format(" (only %u drawn)", l.MaxPoint);
			}
			AddRow(rows, "Point lights", point, pointOver ? WarningColor : TextColor);
			std::string spot = count(l.Spot, l.SpotOn, l.SpotShadowed, l.SpotShadowsSeen, l.SpotShadowsDrawn);
			const bool spotOver = l.SpotOn > l.MaxSpot;
			if (spotOver)
			{
				spot += Format(" (only %u drawn)", l.MaxSpot);
			}
			AddRow(rows, "Spot lights", spot, spotOver ? WarningColor : TextColor);
		}

		// The passes that cost most
		if (frame.GpuValid && !frame.Passes.empty())
		{
			std::vector<DebugOverlayFrame::Pass> passes = frame.Passes;
			std::stable_sort(passes.begin(), passes.end(), [](const auto& a, const auto& b) { return a.GpuMs > b.GpuMs; });
			AddHeader(rows, "GPU passes");
			double shown = 0.0;
			for (size_t i = 0; i < passes.size() && i < 5; i++)
			{
				AddRow(rows, passes[i].Name, Share(passes[i].GpuMs, frame.GpuMs));
				shown += passes[i].GpuMs;
			}
			AddTotal(rows, "Other passes", "Total GPU time", shown, frame.GpuMs);
		}

		// The CPU's stages: the main loop's, and of the stages inside them those that take a tenth of the frame or more
		if (!frame.CpuStages.empty() && frame.CpuMs > 0.0)
		{
			AddHeader(rows, "CPU stages");
			double shown = 0.0;
			for (const DebugOverlayFrame::CpuStage& stage : frame.CpuStages)
			{
				if (stage.Ms < 0.01 || (stage.Inner && stage.Ms < 0.1 * frame.CpuMs))
				{
					continue;
				}
				AddRow(rows, stage.Inner ? "  " + stage.Name : stage.Name, Share(stage.Ms, frame.CpuMs));
				shown += stage.Inner ? 0.0 : stage.Ms; // (an inner one is in its stage's time)
			}
			AddTotal(rows, "Other", "Total CPU time", shown, frame.CpuMs); // the whole frame, with the waits
		}

		// What each camera costs, with render texture cameras (7.5): in ms and in percent of the GPU frame
		if (frame.GpuValid && !frame.Cameras.empty() && frame.GpuMs > 0.0)
		{
			AddHeader(rows, "Cameras");
			for (const DebugOverlayFrame::Camera& camera : frame.Cameras)
			{
				AddRow(rows, camera.Name, Share(camera.GpuMs, frame.GpuMs));
			}
		}

		if (game)
		{
			AddHeader(rows, "Game");
			AddRow(rows, "Entities", Format("%u", game->Entities));
			// Both change once a second, so they can be read
			AddRow(rows, "Game time", Format("%.0f s, %.0f steps/s", std::floor(game->GameTime), game->StepsPerSecond));
			AddRow(rows, "Time scale", Format("%.2f", game->TimeScale), game->TimeScale != 1.0f ? HeaderColor : TextColor);

			const ScenePhysics::Stats& physics = game->Physics;
			const uint32_t bodies = physics.Static + physics.Kinematic + physics.Dynamic + physics.Triggers;
			AddRow(rows, "Bodies", Format("%u, %u awake, %u dynamic", bodies, physics.Awake, physics.Dynamic));
			AddRow(rows, "Physics step", Format("%s, %u contact%s", Milliseconds(physics.AverageStepMs).c_str(), physics.TouchingPairs, physics.TouchingPairs == 1 ? "" : "s"));
			AddRow(rows, "Scripts", Format("%u, %llu exception%s", game->ScriptInstances, (unsigned long long)game->ScriptExceptions, game->ScriptExceptions == 1 ? "" : "s"),
				game->ScriptExceptions > 0 ? WarningColor : TextColor);
			if (game->Managed)
			{
				AddRow(rows, "Managed heap", Format("%.1f MB, %d collection%s", (double)game->ManagedBytes / (1024.0 * 1024.0), game->Collections, game->Collections == 1 ? "" : "s"));
			}
			AddRow(rows, "Sounds", Format("%u playing, %u one-shot%s", game->Audio.Playing, game->Audio.OneShots, game->Audio.OneShots == 1 ? "" : "s"));
		}

#if !defined(__ANDROID__) // (no keys there)
		rows.push_back({ Row::Kind::Space });
		Row hint;
		hint.Name = "F3 hides this";
		rows.push_back(hint);
#endif
		return rows;
	}
}

// One panel with its rows, from first to before end
static void DrawColumn(UIDrawList& list, const glm::vec2& origin, float width, float height, const std::vector<Row>& rows, size_t first, size_t end,
	float fontPixels, float lineHeight, float padding, float graphHeight, float scale, const DebugOverlayFrame& frame)
{
	const Ref<Texture2D> none;
	list.AddQuad(origin, origin + glm::vec2(width, height) + glm::vec2(padding * 2.0f), glm::vec2(0.0f), glm::vec2(1.0f), PanelColor, none);

	UITextComponent text;
	text.Size = fontPixels;
	text.VerticalAlign = UITextVerticalAlign::Top;
	float y = origin.y + padding;
	const float left = origin.x + padding;
	for (size_t i = first; i < end; i++)
	{
		const Row& row = rows[i];
		if (row.Type == Row::Kind::Space)
		{
			y += std::round(lineHeight * 0.4f);
			continue;
		}
		if (row.Type == Row::Kind::Graph)
		{
			// The last frames' times, one bar each (the newest on the right), with lines at 60 and 30 frames per second
			const glm::vec2 graphMin(left, y + padding * 0.5f);
			const glm::vec2 graphMax(left + width, graphMin.y + graphHeight);
			list.AddQuad(graphMin, graphMax, glm::vec2(0.0f), glm::vec2(1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.06f), none);
			if (frame.History && frame.HistorySize > 0)
			{
				const float barWidth = width / (float)frame.HistorySize;
				for (uint32_t bar = 0; bar < frame.HistorySize; bar++)
				{
					const float ms = frame.History[(frame.HistoryOffset + bar) % frame.HistorySize];
					if (ms <= 0.0f)
					{
						continue; // not measured yet
					}
					const float barHeight = std::max(std::min(ms / GraphTopMs, 1.0f) * graphHeight, 1.0f);
					const float x0 = graphMin.x + barWidth * (float)bar;
					list.AddQuad(glm::vec2(x0, graphMax.y - barHeight), glm::vec2(x0 + std::max(barWidth, 1.0f), graphMax.y), glm::vec2(0.0f),
						glm::vec2(1.0f), FrameTimeColor(ms), none);
				}
			}
			for (const float ms : { 1000.0f / 60.0f, 1000.0f / 30.0f })
			{
				const float lineY = std::round(graphMax.y - ms / GraphTopMs * graphHeight);
				list.AddQuad(glm::vec2(graphMin.x, lineY), glm::vec2(graphMax.x, lineY + std::max(std::round(scale), 1.0f)), glm::vec2(0.0f),
					glm::vec2(1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.3f), none);
			}
			y += graphHeight + padding;
			continue;
		}
		const glm::vec2 min(left, y), max(left + width, y + lineHeight);
		text.Text = row.Name;
		text.Color = row.NameColor;
		text.Align = UITextAlign::Left;
		UILayout::AddText(list, text, min, max);
		if (!row.Value.empty())
		{
			text.Text = row.Value;
			text.Color = row.ValueColor;
			text.Align = UITextAlign::Right;
			UILayout::AddText(list, text, min, max, 1.0f, true);
		}
		y += lineHeight;
	}
}

static DebugOverlayMode s_Mode = DebugOverlayMode::Hidden;
static DebugOverlayMode s_BeforeFull = DebugOverlayMode::Hidden; // what F3 goes back to
static DebugOverlayMode s_BeforeGame = DebugOverlayMode::Hidden;
static bool s_IsGameMode = false;

DebugOverlayMode DebugOverlay::GetMode()
{
	return s_Mode;
}

void DebugOverlay::SetMode(DebugOverlayMode mode)
{
	s_BeforeFull = mode == DebugOverlayMode::Full ? s_BeforeFull : mode;
	s_Mode = mode;
	s_IsGameMode = false;
}

void DebugOverlay::Toggle()
{
	SetMode(s_Mode == DebugOverlayMode::Full ? s_BeforeFull : DebugOverlayMode::Full);
}

void DebugOverlay::SetGameMode(DebugOverlayMode mode)
{
	s_BeforeGame = s_IsGameMode ? s_BeforeGame : s_Mode;
	SetMode(mode);
	s_IsGameMode = true;
}

void DebugOverlay::EndGame()
{
	const DebugOverlayMode mode = s_IsGameMode ? s_BeforeGame : s_Mode;
	s_BeforeFull = DebugOverlayMode::Hidden;
	SetMode(mode == DebugOverlayMode::FrameRate ? DebugOverlayMode::Hidden : mode); // (only a game shows the line)
}

// How much of the view it covers, from the right (0: hidden)
static float s_CoveredWidth = 0.0f;

float DebugOverlay::GetWidth()
{
	return s_CoveredWidth;
}

void DebugOverlay::SetHidden()
{
	s_CoveredWidth = 0.0f;
}

// The line of DebugOverlayMode::FrameRate, in the top-right corner
static void DrawFrameRate(UIDrawList& list, const glm::vec2& viewSize, float scale, const UIFont& font, const DebugOverlayFrame& frame, float right)
{
	using Clock = std::chrono::steady_clock;
	static std::string shown;
	static Clock::time_point taken;
	const Clock::time_point now = Clock::now();
	if (shown.empty() || std::chrono::duration<double>(now - taken).count() >= RefreshSeconds)
	{
		shown = Number(frame.Fps, 3, 0) + " FPS  " + Milliseconds(frame.CpuMs);
		taken = now;
	}
	const float fontPixels = std::round(FontPixels * scale);
	const float margin = std::round(Margin * scale), padding = std::round(Padding * 0.5f * scale);
	const glm::vec2 size(std::ceil(UILayout::MeasureText(font, shown, true) * fontPixels), std::round(font.GetLineHeight() * fontPixels));
	const glm::vec2 max((right > 0.0f ? std::min(right, viewSize.x) : viewSize.x) - margin, margin + size.y + padding * 2.0f);
	const glm::vec2 min(max.x - size.x - padding * 2.0f, margin);
	list.AddQuad(min, max, glm::vec2(0.0f), glm::vec2(1.0f), PanelColor, Ref<Texture2D>());
	UITextComponent text;
	text.Text = shown;
	text.Size = fontPixels;
	text.VerticalAlign = UITextVerticalAlign::Top;
	text.Align = UITextAlign::Right;
	text.Color = TextColor;
	UILayout::AddText(list, text, min + glm::vec2(padding), max - glm::vec2(padding), 1.0f, true);
}

void DebugOverlay::Build(UIDrawList& list, const glm::vec2& viewSize, float scale, const DebugOverlayFrame& frame, const DebugOverlayGame* game,
	const std::string& sceneName, const std::string& projectName, float right)
{
	const std::shared_ptr<UIFont> font = UIFont::Get("");
	if (!font || viewSize.x <= 0.0f || viewSize.y <= 0.0f)
	{
		return;
	}
	scale = std::max(scale, 0.5f);
	if (s_Mode == DebugOverlayMode::FrameRate)
	{
		SetHidden(); // (a HUD needs no room for it)
		DrawFrameRate(list, viewSize, scale, *font, frame, right);
		return;
	}
	const float fontPixels = std::round(FontPixels * scale);
	const float lineHeight = std::round(font->GetLineHeight() * fontPixels);
	const float padding = std::round(Padding * scale);
	const float graphHeight = std::round(GraphHeight * scale);

	// The rows, taken again every RefreshSeconds (and at once when a game starts or stops, or the overlay was hidden a
	// while); the panel as wide as it has been since it was shown, at least PanelMinWidth
	using Clock = std::chrono::steady_clock;
	static std::vector<Row> rows;
	static Clock::time_point taken, built;
	static bool hadGame = false;
	static float widest = 0.0f, widestScale = 0.0f;
	static std::map<std::string, float> tallest; // each section's greatest height since it was shown (by its heading)
	const Clock::time_point now = Clock::now();
	const bool shownAgain = std::chrono::duration<double>(now - built).count() > 1.0;
	built = now;
	if (rows.empty() || shownAgain || hadGame != (game != nullptr) || std::chrono::duration<double>(now - taken).count() >= RefreshSeconds)
	{
		rows = MakeRows(frame, game, sceneName, projectName);
		taken = now;
		hadGame = game != nullptr;
	}
	if (shownAgain || widestScale != scale)
	{
		widest = 0.0f;
		widestScale = scale;
		tallest.clear();
	}

	// The panel's width: each row's name and value side by side, at least the graph's width
	for (const Row& row : rows)
	{
		if (row.Type == Row::Kind::Text)
		{
			const float nameWidth = UILayout::MeasureText(*font, row.Name) * fontPixels;
			const float valueWidth = UILayout::MeasureText(*font, row.Value, true) * fontPixels;
			widest = std::max(widest, nameWidth + (row.Value.empty() ? 0.0f : ColumnGap * scale + valueWidth));
		}
	}
	// (PanelMinWidth only as far as the view has room: a small viewport gets the rows' own width)
	const float room = viewSize.x - 2.0f * (std::round(Margin * scale) + padding);
	const float width = std::ceil(std::max({ widest, GraphMinWidth * scale, std::min(PanelMinWidth * scale, room) }));
	const float margin = std::round(Margin * scale);

	// The columns: a section that doesn't fit under the others starts the next one, as long as the view has room for it.
	// By the sections' greatest heights: a row that comes and goes (a CPU stage) doesn't move a section back and forth
	struct Column
	{
		size_t First, End;
		float Height, Reserved;
	};
	auto rowHeight = [&](const Row& row)
	{
		return row.Type == Row::Kind::Text ? lineHeight : row.Type == Row::Kind::Graph ? graphHeight + padding : std::round(lineHeight * 0.4f);
	};
	const float panelWidth = width + padding * 2.0f;
	const float heightRoom = viewSize.y - 2.0f * (margin + padding);
	const size_t mostColumns = (size_t)std::max((viewSize.x - margin) / (panelWidth + margin), 1.0f);
	std::vector<Column> columns;
	for (size_t first = 0; first < rows.size();)
	{
		size_t end = first;
		float height = 0.0f;
		do
		{
			height += rowHeight(rows[end++]);
		} while (end < rows.size() && !rows[end].StartsSection);
		float& reserved = tallest[rows[first].StartsSection && first + 1 < end ? rows[first + 1].Name : ""];
		reserved = std::max(reserved, height);
		if (columns.empty() || (columns.back().Reserved + reserved > heightRoom && columns.size() < mostColumns))
		{
			// (without the space before the heading: it is the column's first row)
			const bool space = rows[first].StartsSection;
			columns.push_back({ space ? first + 1 : first, end, space ? -rowHeight(rows[first]) : 0.0f, 0.0f });
		}
		columns.back().End = end;
		columns.back().Height += height;
		columns.back().Reserved += reserved;
		first = end;
	}

	s_CoveredWidth = std::min((margin + panelWidth) * (float)columns.size(), viewSize.x);
	for (size_t column = 0; column < columns.size(); column++)
	{
		// Top-right, the next ones to the left of it: a HUD's score or health is usually top-left
		const glm::vec2 origin(std::max(viewSize.x - (margin + panelWidth) * (float)(column + 1), 0.0f), margin);
		DrawColumn(list, origin, width, columns[column].Height, rows, columns[column].First, columns[column].End, fontPixels, lineHeight, padding, graphHeight,
			scale, frame);
	}
}
