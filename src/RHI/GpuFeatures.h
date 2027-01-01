#pragma once

#include "RHI/RHIDevice.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>


/**
 * The one table of what the renderer uses of a GPU (docs/rendering/RHI_Plan.html, G2.2): the features, each optional with what
 * replaces it or needed for the normal level, the limits, and the texture formats. The backends drop a GPU without what the
 * Basic level needs before a window exists (FindMissing, into GpuDescription::Missing), RHIShader checks that no shader needs more than the table says,
 * and every optional feature can be switched off (--without), to see and test what a GPU without it shows.
 */
namespace RHI
{
	/**
	 * The renderer has two levels (G2.4). Which one a run has is known before its device is made and stays until its end: the
	 * shaders are compiled for it (RENDERER_BASIC). Not a quality tier: those change while the game runs, at both levels.
	 */
	enum class RendererLevel : uint8_t
	{
		Normal,
		Basic, // 16 textures in a shader, no cube map arrays: no ambient occlusion, reflections of the environment only, no caustics,
		       // no shadows of point lights, none of tinted glass, no ray tracing. Light probes, the sun's and the spot lights' shadows stay
	};

	RendererLevel GetRendererLevel();
	// Before the device is made: --basic, or a GPU that has no more (GpuChoice.cpp, SetGpus). reason: in words, for the log
	void UseBasicLevel(const std::string& reason);
	const std::string& GetBasicReason(); // (empty at the normal level)
	inline constexpr const char* BasicForPhone = "a phone's GPU, too slow for more";
	// --no-basic: the normal level on a phone too, if its GPU can (to compare)
	void KeepNormalLevel();
	bool KeepsNormalLevel();
	inline bool IsBasicLevel() { return GetRendererLevel() == RendererLevel::Basic; }

	enum class FeatureNeed : uint8_t
	{
		NormalLevel, // a GPU without it draws at the Basic level
		Optional,    // the renderer has something in its place
		NotUsed,     // the RHI knows it, the renderer doesn't use it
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
		uint32_t LeastBasic;           // at its Basic level
		const char* Use;

		uint32_t GetLeast(RendererLevel level) const { return level == RendererLevel::Basic ? LeastBasic : Least; }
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

	// What that level needs and the GPU doesn't have, in words for a player ("it lacks cube map arrays"; empty: it can draw at it)
	std::vector<std::string> FindMissing(const GpuAbilities& gpu, RendererLevel level);

	// Does the table tell the truth? What a shader needs, in the limits of the table (the others are left alone), against this run's level: an
	// error in the log and false when a shader needs more. RHIShader asks for each stage of each shader it loads
	Limits GetNoLimits(); // the table's limits all 0, to count up from
	bool CheckShaderNeeds(const std::string& name, const Limits& needs);

	// ---- Pretending to be a weaker GPU

	// Before the device is made: these features (their options with commas between them, or "all" optional ones) are as on a GPU
	// that hasn't got them, also for the graphics API: Vulkan's aren't enabled, so its validation layer finds a use of one. A
	// name that isn't in the table is logged, with those that are, and left out
	void SwitchOffFeatures(const std::string& options);
	// By --without, or because the Basic level doesn't use it (cube map arrays, ray tracing)
	bool IsSwitchedOff(Feature feature);
	bool IsLeftOutAtBasicLevel(Feature feature);
	// "ray-tracing, wireframe", "ray-tracing, timers, statistics and 2 more", "every optional feature" (empty: none)
	std::string DescribeSwitchedOff();

	// The level, and which optional features this device has and which not, into the log; an error if it lacks what the level needs
	void LogFeatures(const Device& device);

	// FindMissing with made-up GPUs, and the table itself (false: something is wrong, logged)
	bool SelfTestFeatures();
}
