#pragma once

#include "RHI/RHIDevice.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>


/**
 * The one table of what the renderer uses of a GPU (docs/rendering/RHI_Plan.html, G2.2): the features, each required or
 * optional with what replaces it, the limits, and the texture formats. The backends drop a GPU without a required one before a
 * window exists (FindMissing, into GpuDescription::Missing), RHIShader checks that no shader needs more than the table says,
 * and every optional feature can be switched off (--without), to see and test what a GPU without it shows.
 */
namespace RHI
{
	enum class FeatureNeed : uint8_t
	{
		Required, // no GPU without it runs the engine
		Optional, // the renderer has something in its place
		NotUsed,  // the RHI knows it, the renderer doesn't use it
	};

	struct FeatureInfo
	{
		std::vector<Feature> Features; // more than one: used together, or not at all
		const char* Option;            // its name for --without
		const char* Name;              // in words
		FeatureNeed Need;
		const char* Use;               // what the renderer does with it
		const char* Without;           // what it does without it
	};

	struct LimitInfo
	{
		const char* Name;
		uint32_t Limits::* Value;
		uint32_t Least;                // the renderer needs this much
		const char* Use;
	};

	struct FormatNeed
	{
		RHI::Format Format;
		FormatSupport Support;         // all of it
		const char* Use;
	};

	const std::vector<FeatureInfo>& GetFeatureTable();
	const std::vector<LimitInfo>& GetLimitTable();
	const std::vector<FormatNeed>& GetFormatTable();

	// What a GPU can do, however the backend found it out: before there is a device, or from it
	struct GpuAbilities
	{
		std::function<bool(Feature)> HasFeature;
		RHI::Limits Limits;
		std::function<FormatSupport(Format)> GetFormatSupport;
	};

	// The required things it doesn't have, in words for a player ("it lacks cube map arrays"; empty: it can run the engine)
	std::vector<std::string> FindMissing(const GpuAbilities& gpu);

	// Does the table tell the truth? What a shader needs, in the limits of the table (the others are left alone), against it: an
	// error in the log and false when a shader needs more. RHIShader asks for each stage of each shader it loads
	Limits GetNoLimits(); // the table's limits all 0, to count up from
	bool CheckShaderNeeds(const std::string& name, const Limits& needs);

	// ---- Pretending to be a weaker GPU

	// Before the device is made: these features (their options with commas between them, or "all" optional ones) are as on a GPU
	// that hasn't got them, also for the graphics API: Vulkan's aren't enabled, so its validation layer finds a use of one. A
	// name that isn't in the table is logged, with those that are, and left out
	void SwitchOffFeatures(const std::string& options);
	bool IsSwitchedOff(Feature feature);
	// "ray-tracing, wireframe", "ray-tracing, timers, statistics and 2 more", "every optional feature" (empty: none)
	std::string DescribeSwitchedOff();

	// Which optional features this device has and which not, into the log; an error if it lacks a required one
	void LogFeatures(const Device& device);

	// FindMissing with made-up GPUs, and the table itself (false: something is wrong, logged)
	bool SelfTestFeatures();
}
