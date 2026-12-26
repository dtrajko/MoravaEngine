#include "EyeAdaptation.h"

#include "PassHelpers.h"

#include "Core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>


static constexpr float MiddleGray = 0.18f;
// The part of the pixels that is left out at each end of the histogram
static constexpr double LeftOut = 0.1;
static constexpr uint32_t PixelStep = 4; // one pixel in PixelStep x PixelStep is counted

void EyeAdaptation::Create()
{
	RHI::Device* device = RHI::GetDevice();
	RHI::BufferDesc desc;
	desc.ByteSize = sizeof(Histogram);
	desc.IsStorageBuffer = true;
	desc.InitialState = RHI::ResourceStates::Storage;
	desc.KeepInitialState = true;
	desc.DebugName = "Eye adaptation histogram";
	m_Bins = device->CreateBuffer(desc);

	RHI::BufferDesc readback;
	readback.ByteSize = sizeof(Histogram);
	readback.CpuAccess = RHI::CpuAccess::Read;
	readback.InitialState = RHI::ResourceStates::CopyDest;
	readback.KeepInitialState = true;
	readback.DebugName = "Eye adaptation readback";
	for (Readback& slot : m_Readbacks)
	{
		slot.Buffer = device->CreateBuffer(readback);
	}

	RHI::BindingLayoutDesc layout;
	layout.Visibility = RHI::ShaderType::Compute;
	layout.Bindings = {
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageBuffer, 1),
	};
	m_Layout = device->CreateBindingLayout(layout);
	m_Pipeline = PassHelpers::CreateComputePipeline("EyeHistogram", { m_Layout });
}

void EyeAdaptation::Destroy()
{
	*this = EyeAdaptation();
}

void EyeAdaptation::Reset()
{
	for (Readback& slot : m_Readbacks)
	{
		slot.Pending = false;
	}
	m_Measured = false;
	m_Jump = true;
	m_Stops = m_TargetStops = 0.0f;
}

void EyeAdaptation::Update(const Settings& settings, float mapExposure, float deltaTime, uint32_t frameSlot, bool active)
{
	Readback& readback = m_Readbacks[frameSlot];
	if (readback.Pending)
	{
		// (The slot's last frame is done: the renderer waited for it before it began this one)
		readback.Pending = false;
		if (const void* mapped = RHI::GetDevice()->MapBuffer(readback.Buffer.Get(), RHI::CpuAccess::Read))
		{
			memcpy(m_Histogram.data(), mapped, sizeof(Histogram));
			RHI::GetDevice()->UnmapBuffer(readback.Buffer.Get());
			m_Measured = FindAverage(m_Histogram, m_Average) || m_Measured;
		}
	}
	if (!settings.Enabled)
	{
		m_Measured = false;
	}
	if (!settings.Enabled || !active)
	{
		m_Stops = 0.0f;
		m_TargetStops = m_Measured ? FindTargetStops(m_Average, mapExposure, settings) : 0.0f;
		m_Jump = true; // (when it begins, it begins adapted)
		return;
	}
	if (!m_Measured)
	{
		return;
	}
	m_TargetStops = FindTargetStops(m_Average, mapExposure, settings);
	m_Stops = m_Jump ? m_TargetStops : Follow(m_Stops, m_TargetStops, deltaTime, settings);
	m_Jump = false;
}

void EyeAdaptation::Record(RHI::CommandList* commandList, RHI::Texture* scene, uint32_t frameSlot)
{
	Readback& readback = m_Readbacks[frameSlot];
	if (!m_Pipeline || !m_Bins || !readback.Buffer || !scene)
	{
		return;
	}
	if (!m_Set || m_SetScene.Get() != scene)
	{
		RHI::BindingSetDesc set;
		set.Bindings = { RHI::BindingSetItem::Texture(0, scene), RHI::BindingSetItem::StorageBuffer(1, m_Bins.Get()) };
		m_Set = RHI::GetDevice()->CreateBindingSet(set, m_Layout.Get());
		m_SetScene = scene;
	}
	commandList->ClearState(); // (nothing kept from the pass before)
	commandList->BeginTrackingTextureState(scene, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->ClearBufferUInt(m_Bins.Get(), 0);
	RHI::ComputeState state;
	state.Pipeline = m_Pipeline.Get();
	state.Bindings = { m_Set.Get() };
	commandList->SetComputeState(state);
	const uint32_t group = PixelStep * 8; // pixels a thread group covers, along an axis
	commandList->Dispatch((scene->GetDesc().Width + group - 1) / group, (scene->GetDesc().Height + group - 1) / group);
	commandList->CopyBuffer(readback.Buffer.Get(), 0, m_Bins.Get(), 0, sizeof(Histogram));
	readback.Pending = true;
}

bool EyeAdaptation::FindAverage(const Histogram& histogram, float& average)
{
	double total = 0.0;
	for (uint32_t count : histogram)
	{
		total += count;
	}
	if (total <= 0.0)
	{
		return false;
	}
	// The pixels in the order of their brightness: those between the two ends count, a bin at an end with a part of its own
	const double from = total * LeftOut, to = total * (1.0 - LeftOut);
	double before = 0.0, sum = 0.0, counted = 0.0;
	for (uint32_t bin = 0; bin < BinCount; bin++)
	{
		const double after = before + histogram[bin];
		const double inside = std::max(0.0, std::min(after, to) - std::max(before, from));
		sum += inside * (MinStop + (bin + 0.5) / BinsPerStop);
		counted += inside;
		before = after;
	}
	average = (float)(sum / counted);
	return true;
}

float EyeAdaptation::FindTargetStops(float average, float mapExposure, const Settings& settings)
{
	// What would make the average middle gray, and of it as much as the eye does
	const float missing = std::log2(MiddleGray) - average - std::log2(std::max(mapExposure, 1.0e-6f));
	// (only what is outside the comfortable range: a sunny view is rightly brighter than gray, an evening darker)
	const float wanted = std::copysign(std::max(std::abs(missing) - std::max(settings.Comfort, 0.0f), 0.0f), missing);
	return std::clamp(wanted * settings.Strength, -std::max(settings.MaxDarker, 0.0f), std::max(settings.MaxBrighter, 0.0f));
}

float EyeAdaptation::Follow(float stops, float target, float deltaTime, const Settings& settings)
{
	// The same way in the same time at any frame rate: 90% of it in the seconds given
	const float seconds = target < stops ? settings.ToBrightSeconds : settings.ToDarkSeconds;
	return seconds > 0.0f ? target + (stops - target) * std::exp(-2.302585f * deltaTime / seconds) : target;
}

void EyeAdaptation::SelfTest()
{
	const auto isClose = [](float a, float b) { return std::abs(a - b) < 0.01f; };
	const auto binOf = [](float log2Brightness) { return (uint32_t)((log2Brightness - MinStop) * BinsPerStop); };
	std::string problem;
	const auto check = [&](bool ok, const char* what)
	{
		if (!ok && problem.empty())
		{
			problem = what;
		}
	};
	float average = 0.0f;
	check(!FindAverage(Histogram{}, average), "an empty histogram has no average");
	Histogram wall = {};
	wall[binOf(-3.0f)] = 1000;
	check(FindAverage(wall, average) && isClose(average, -2.875f), "one brightness is its own average");
	Histogram lamp = wall;
	lamp[binOf(8.0f)] = 80; // a lamp on 7% of the picture
	check(FindAverage(lamp, average) && isClose(average, -2.875f), "a lamp alone changes nothing");
	Histogram window = wall;
	window[binOf(5.0f)] = 1000; // half the picture
	check(FindAverage(window, average) && isClose(average, (-2.875f + 5.125f) * 0.5f), "half the picture counts half");

	Settings settings;
	settings.Strength = 1.0f;
	settings.Comfort = 0.0f;
	settings.MaxBrighter = 2.0f;
	settings.MaxDarker = 3.0f;
	const float gray = std::log2(MiddleGray);
	check(isClose(FindTargetStops(gray, 1.0f, settings), 0.0f), "middle gray stays as it is");
	check(isClose(FindTargetStops(gray + 1.0f, 1.0f, settings), -1.0f), "twice the light: half the exposure");
	check(isClose(FindTargetStops(gray + 1.0f, 0.5f, settings), 0.0f), "what the map's exposure already does isn't done again");
	check(isClose(FindTargetStops(gray - 9.0f, 1.0f, settings), 2.0f) && isClose(FindTargetStops(gray + 9.0f, 1.0f, settings), -3.0f), "the limits hold");
	settings.Strength = 0.5f;
	check(isClose(FindTargetStops(gray + 2.0f, 1.0f, settings), -1.0f), "half the strength, half the change");
	settings.Strength = 1.0f;
	settings.Comfort = 0.75f;
	check(isClose(FindTargetStops(gray + 0.7f, 1.0f, settings), 0.0f), "a comfortable picture stays as it is");
	check(isClose(FindTargetStops(gray - 1.75f, 1.0f, settings), 1.0f), "only what is outside the comfortable range changes");

	settings.ToDarkSeconds = 2.0f;
	settings.ToBrightSeconds = 0.5f;
	float slow = 0.0f, fast = 0.0f;
	for (int i = 0; i < 60; i++) slow = Follow(slow, 1.0f, 2.0f / 60.0f, settings);
	for (int i = 0; i < 400; i++) fast = Follow(fast, 1.0f, 2.0f / 400.0f, settings);
	check(isClose(slow, 0.9f) && isClose(fast, 0.9f), "90% of the way in the time given, at 30 and at 200 frames a second");
	check(isClose(Follow(1.0f, 0.0f, 0.5f, settings), 0.1f), "into the light it has its own time");
	check(isClose(Follow(0.3f, 1.0f, 0.0f, settings), 0.3f), "a paused game changes nothing");

	if (problem.empty())
	{
		Log::GetLogger()->info("Eye adaptation self-test passed");
	}
	else
	{
		Log::GetLogger()->error("Eye adaptation self-test failed: {0}", problem);
	}
}
