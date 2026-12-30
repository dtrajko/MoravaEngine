#pragma once

#include "RHI/RHITypes.h"

#include <cstdint>
#include <string>
#include <vector>


/**
 * Which of the computer's GPUs draws (docs/rendering/RHI_Plan.html, G1). Many laptops have two: one in the processor and a
 * graphics card. A backend describes each GPU it finds; ChooseGpu drops those that can't run the engine and ranks the rest: by
 * their measured speeds (G2.3: RHI/GpuSpeed.h) when all of them have one, else by what they are. It only compares descriptions,
 * so it is tested with computers nobody here has (SelfTestGpuChoice).
 */
namespace RHI
{
	enum class GpuKind : uint8_t
	{
		Discrete,   // a graphics card, with memory of its own
		Integrated, // in the processor, sharing its memory and its power
		Virtual,    // a virtual machine's
		Other,
		Software,   // no GPU: the processor draws (llvmpipe, SwiftShader)
	};

	struct GpuDescription
	{
		std::string Name;
		GpuKind Kind = GpuKind::Other;
		std::string API;                  // the API's version on it: "Vulkan 1.3"
		uint64_t Memory = 0;              // bytes of its fastest memory (0: not known)
		bool RayTracing = false;
		bool Layered = false;             // a driver on top of another API's: the same GPU, slower
		std::vector<std::string> Missing; // what the engine needs and it doesn't have, in words for a player (empty: it can run the engine)
		std::vector<std::string> OnlyBasic; // what it lacks for the renderer's normal level: it draws at the Basic one (GpuFeatures.h)
		std::string Driver;               // its version, as the API tells it: only to know a new one (GpuSpeed.h)
		float Speed = 0.0f;               // as measured (GpuSpeed; 0: not measured)
		float RayTracingSpeed = 0.0f;
		bool SpeedTestFailed = false;     // the test crashed or never ended on it
	};

	// A GPU's own driver, and not the processor drawing: only such GPUs are compared by speed
	bool IsWorthMeasuring(const GpuDescription& gpu);
	// One number for a GPU's speed: 85 parts what it draws, 15 parts its ray tracing (a first guess, for games like the ones here)
	float GetGpuScore(const GpuDescription& gpu);

	struct GpuChoice
	{
		int Index = -1;           // in the list (-1: none of them can run the engine)
		std::string Reason;       // why this one, for the log
		std::string AskedProblem; // why the one asked for isn't used (empty: it is, or none was asked for)
	};

	// asked: the GPU's number in the list, from 1 on, or a part of its name (empty: the best one). One that isn't there or
	// can't run the engine isn't used: the best one is
	GpuChoice ChooseGpu(const std::vector<GpuDescription>& gpus, const std::string& asked);

	// This computer's GPUs for that API, before a device or a window exists (empty: none, or the API isn't there). reason: when
	// none of them can run the engine, why, in words for a player
	std::vector<GpuDescription> FindGpus(GraphicsAPI api, std::string& reason);

	// The GPU asked for in this run (--gpu, or the player's settings), before the device is made
	void SetAskedGpu(const std::string& asked);
	const std::string& GetAskedGpu();

	// Its maker by the number the graphics APIs give: NVIDIA, AMD, Intel, Apple, ARM, Qualcomm (empty: another)
	std::string GetGpuVendor(uint32_t vendorId);
	// A driver's version from Windows' number of it: "610.88 (32.0.16.1088)" for NVIDIA, whose own version is in it; else the number
	std::string GetDriverVersion(const std::string& windowsNumber, const std::string& vendor);

	// "NVIDIA GeForce RTX 3070 Ti: a graphics card, 7.8 GB, Vulkan 1.3, ray tracing, speed 100.0 and 100.0"
	std::string DescribeGpu(const GpuDescription& gpu);
	// The list with its numbers, and which one is used and why
	void LogGpus(const std::vector<GpuDescription>& gpus, const GpuChoice& choice);

	// The GPUs of this run's device, as its backend found them, and the one it uses: logged, and kept for a game's settings menu.
	// Before the device is made: one that can't draw at the renderer's normal level sets the Basic one
	void SetGpus(const std::vector<GpuDescription>& gpus, const GpuChoice& choice);
	const std::vector<GpuDescription>& GetGpus();
	const GpuChoice& GetGpuChoice();

	// ChooseGpu with made-up computers (false: a wrong choice, logged)
	bool SelfTestGpuChoice();
}
