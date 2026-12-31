#include "AutoRenderScale.h"

#include "Upscaler.h"

#include "Core/Log.h"

#include <algorithm>
#include <cmath>
#include <functional>


namespace
{
	// The scales of the Settings menus and the Environment panel
	constexpr float Steps[] = { 1.0f, 0.85f, 0.75f, 0.67f, 0.59f, 0.5f };

	constexpr float OverBudget = 0.95f;    // more of the budget than this: frames come late
	constexpr float AfterLowering = 0.8f;  // a lower scale is chosen to need at most this much of it
	constexpr float RoomToRaise = 0.85f;   // the next step up must need less than this
	constexpr uint32_t FramesToSkip = 6;   // the profiler's results come a few frames late
	constexpr size_t MinFrames = 5;
	constexpr float RaiseFailed = 10.0f;   // down again within this many seconds of a step up
	constexpr float RaiseHeld = 20.0f;

	float StepBelow(float scale, float wanted)
	{
		for (const float step : Steps)
		{
			if (step < scale - 0.001f && step <= wanted)
			{
				return step;
			}
		}
		return Upscaler::MinScale;
	}

	float StepAbove(float scale, float maxScale)
	{
		float above = maxScale;
		for (const float step : Steps)
		{
			if (step > scale + 0.001f && step < above)
			{
				above = step;
			}
		}
		return above;
	}
}

void AutoRenderScale::Set(float scale)
{
	m_Scale = scale;
	m_Times.clear();
	m_WindowTime = 0.0f;
	m_RoomTime = 0.0f;
	m_Skip = FramesToSkip;
}

void AutoRenderScale::Reset(float maxScale)
{
	*this = AutoRenderScale();
	m_Scale = m_MaxScale = maxScale;
}

bool AutoRenderScale::Update(float gpuMs, float seconds, float budgetMs, float maxScale)
{
	if (maxScale != m_MaxScale)
	{
		// Another quality level: its own scale first, then as measured
		const bool changed = m_Scale != maxScale;
		Reset(maxScale);
		m_Skip = FramesToSkip;
		return changed;
	}
	m_SinceRaise = std::min(m_SinceRaise + seconds, 1.0e6f);
	m_WindowTime += seconds;
	if (gpuMs > 0.0f)
	{
		if (m_Skip > 0)
		{
			m_Skip--;
			m_WindowTime = 0.0f;
			return false;
		}
		m_Times.push_back(gpuMs);
	}
	if (m_WindowTime < WindowSeconds || m_Times.size() < MinFrames)
	{
		return false;
	}
	std::nth_element(m_Times.begin(), m_Times.begin() + m_Times.size() / 2, m_Times.end());
	const float median = m_Measured = m_Times[m_Times.size() / 2];
	const float windowTime = std::min(m_WindowTime, 2.0f * WindowSeconds); // (a scene that loaded isn't time with room)
	m_Times.clear();
	m_WindowTime = 0.0f;

	if (median > budgetMs * OverBudget)
	{
		m_RoomTime = 0.0f;
		if (m_Scale <= Upscaler::MinScale + 0.001f)
		{
			return false; // as small as it gets
		}
		if (m_SinceRaise < RaiseFailed)
		{
			m_Wait = std::min(m_Wait * 2.0f, MaxWait);
		}
		// As if all of the frame's time went with its pixels. Where it doesn't, the next window lowers it again
		Set(StepBelow(m_Scale, m_Scale * std::sqrt(budgetMs * AfterLowering / median)));
		return true;
	}

	if (m_SinceRaise > RaiseHeld && m_SinceRaise < 1.0e5f)
	{
		m_Wait = FirstWait; // the last step up held
	}
	if (m_Scale >= m_MaxScale - 0.001f)
	{
		return false;
	}
	const float above = StepAbove(m_Scale, m_MaxScale);
	const float ratio = above / m_Scale;
	if (median * ratio * ratio >= budgetMs * RoomToRaise)
	{
		m_RoomTime = 0.0f;
		return false;
	}
	m_RoomTime += windowTime;
	if (m_RoomTime < m_Wait)
	{
		return false;
	}
	Set(above);
	m_SinceRaise = 0.0f;
	return true;
}

bool AutoRenderScale::SelfTest()
{
	struct Result
	{
		float Scale = 0.0f;
		int Changes = 0;
		float SlowSeconds = 0.0f; // the time spent over the budget
	};
	// A GPU whose frame costs fixedMs and scaledMs at 100 %, times slowness (by the time), for some seconds
	const auto play = [](float fixedMs, float scaledMs, float budgetMs, float maxScale, float seconds, const std::function<float(float)>& slowness)
	{
		AutoRenderScale scale;
		scale.Reset(maxScale);
		Result result;
		for (float time = 0.0f; time < seconds;)
		{
			const float gpuMs = (fixedMs + scaledMs * scale.Get() * scale.Get()) * slowness(time);
			const float frame = std::max(gpuMs, budgetMs) / 1000.0f;
			result.Changes += scale.Update(gpuMs, frame, budgetMs, maxScale) ? 1 : 0;
			result.SlowSeconds += gpuMs > budgetMs ? frame : 0.0f;
			time += frame;
		}
		result.Scale = scale.Get();
		return result;
	};
	const float budget = 1000.0f / 60.0f;
	const auto steady = [](float) { return 1.0f; };
	const auto fail = [](const char* what, const Result& result)
	{
		Log::GetLogger()->error("Automatic render scale self-test failed: {0}: {1:.0f} % after {2} changes, {3:.1f} s too slow", what, result.Scale * 100.0f,
			result.Changes, result.SlowSeconds);
		return false;
	};

	if (const Result r = play(1.0f, 5.0f, budget, 1.0f, 60.0f, steady); r.Changes != 0)
	{
		return fail("a fast GPU", r);
	}
	if (const Result r = play(1.0f, 5.0f, budget, 0.75f, 60.0f, steady); r.Changes != 0 || r.Scale != 0.75f)
	{
		return fail("a fast GPU at Low", r);
	}
	if (const Result r = play(3.0f, 21.0f, budget, 1.0f, 60.0f, steady); r.Scale >= 0.85f || r.Scale < 0.59f || r.SlowSeconds > 2.0f)
	{
		return fail("a GPU a third too slow", r);
	}
	if (const Result r = play(3.0f, 21.0f, 1000.0f / 30.0f, 1.0f, 60.0f, steady); r.Changes != 0)
	{
		return fail("the same GPU with a limit of 30", r);
	}
	if (const Result r = play(1.0f, 4.0f, budget, 1.0f, 60.0f, [](float) { return 12.0f; }); r.Scale != Upscaler::MinScale || r.Changes > 3)
	{
		return fail("a GPU no scale helps", r);
	}
	if (const Result r = play(1.0f, 5.0f, budget, 1.0f, 120.0f, [](float time) { return time > 20.0f && time < 50.0f ? 4.0f : 1.0f; }); r.Scale != 1.0f || r.Changes < 3)
	{
		return fail("a GPU slow for a while", r);
	}
	// Hot and cool in turn, 8 s each: it must not follow every turn for ever
	if (const Result r = play(1.0f, 5.0f, budget, 1.0f, 600.0f, [](float time) { return std::fmod(time, 16.0f) < 8.0f ? 1.0f : 5.0f; }); r.Changes > 80)
	{
		return fail("a GPU going back and forth", r);
	}
	Log::GetLogger()->info("Automatic render scale self-test passed (7 made-up GPUs)");
	return true;
}
