#include "CpuStats.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>


namespace CpuStats
{
	namespace
	{
		std::vector<Stage> s_Stages;
		std::vector<double> s_ThisFrame; // per stage, this frame's time so far
		uint64_t s_CollectedFrames = 0;
		constexpr double Smoothing = 0.05; // as the GPU's times (EnvMapVulkanProfiler)

		// --frame-stats: the frames that took much longer than those around them, each with the stages that did
		std::vector<std::string> s_SlowFrames;
		uint64_t s_SlowFrameCount = 0;
		constexpr size_t MaxSlowFrames = 40;         // listed
		constexpr double SlowFrameRatio = 1.7;       // times the smoothed frame
		constexpr double SlowFrameLeastMs = 4.0;     // and this much over it
		constexpr double SlowStageLeastMs = 1.0;     // a stage is named when it took this much longer than usual

		// Before the frame's times are smoothed in
		void NoteSlowFrame()
		{
			double frame = 0.0, usual = 0.0;
			for (const Stage& stage : s_Stages)
			{
				if (stage.Parent.empty())
				{
					frame += stage.FrameMs;
					usual += stage.SmoothedMs;
				}
			}
			if (frame < usual * SlowFrameRatio || frame < usual + SlowFrameLeastMs)
			{
				return;
			}
			s_SlowFrameCount++;
			if (s_SlowFrames.size() >= MaxSlowFrames)
			{
				return;
			}
			std::vector<const Stage*> longer;
			for (const Stage& stage : s_Stages)
			{
				if (stage.FrameMs - stage.SmoothedMs >= SlowStageLeastMs)
				{
					longer.push_back(&stage);
				}
			}
			std::sort(longer.begin(), longer.end(), [](const Stage* a, const Stage* b) { return a->FrameMs - a->SmoothedMs > b->FrameMs - b->SmoothedMs; });
			std::string text = fmt::format("frame {0}: {1:.1f} ms (usually {2:.1f})", s_CollectedFrames, frame, usual);
			for (const Stage* stage : longer)
			{
				text += fmt::format(", {0} {1:.1f} ({2:.1f})", stage->Name, stage->FrameMs, stage->SmoothedMs);
			}
			s_SlowFrames.push_back(text);
		}
	}

	void Add(const char* name, double ms, const char* parent)
	{
		const char* parentName = parent ? parent : "";
		for (size_t i = 0; i < s_Stages.size(); i++)
		{
			if (s_Stages[i].Name == name && s_Stages[i].Parent == parentName)
			{
				s_ThisFrame[i] += ms;
				return;
			}
		}
		Stage stage;
		stage.Name = name;
		stage.Parent = parentName;
		s_Stages.push_back(stage);
		s_ThisFrame.push_back(ms);
	}

	void EndFrame(bool collecting)
	{
		for (size_t i = 0; i < s_Stages.size(); i++)
		{
			s_Stages[i].FrameMs = s_ThisFrame[i];
		}
		if (collecting)
		{
			NoteSlowFrame();
		}
		for (size_t i = 0; i < s_Stages.size(); i++)
		{
			Stage& stage = s_Stages[i];
			stage.SmoothedMs += (stage.FrameMs - stage.SmoothedMs) * Smoothing;
			if (collecting)
			{
				stage.TotalMs += stage.FrameMs;
			}
			s_ThisFrame[i] = 0.0;
		}
		s_CollectedFrames += collecting ? 1 : 0;
	}

	const std::vector<Stage>& GetStages()
	{
		return s_Stages;
	}

	bool IsScriptClass(const Stage& stage)
	{
		return stage.Parent == StageScriptsUpdate || stage.Parent == StageScriptsFixedUpdate;
	}

	uint64_t GetCollectedFrames()
	{
		return s_CollectedFrames;
	}

	void LogTotals()
	{
		if (s_CollectedFrames == 0)
		{
			return;
		}
		const double frames = (double)s_CollectedFrames;
		// The main loop's stages, each followed by its own (at any depth, indented)
		auto log = [&](auto&& self, const Stage& stage, const std::string& indent) -> void
		{
			Log::GetLogger()->info("CPU: {0}{1}: {2:.2f} ms a frame", indent, stage.Name, stage.TotalMs / frames);
			for (const Stage& child : s_Stages)
			{
				if (child.Parent == stage.Name && (!IsScriptClass(child) || child.TotalMs / frames >= LeastListedMs))
				{
					self(self, child, indent + "  ");
				}
			}
		};
		for (const Stage& top : s_Stages)
		{
			if (top.Parent.empty())
			{
				log(log, top, "");
			}
		}
		Log::GetLogger()->info("CPU: {0} slow frames ({1} times the usual frame)", s_SlowFrameCount, SlowFrameRatio);
		for (const std::string& frame : s_SlowFrames)
		{
			Log::GetLogger()->info("CPU: slow {0}", frame);
		}
	}
}
