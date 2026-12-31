#pragma once

#include <cstdint>
#include <string>


/**
 * How the GPU is doing: its clock, its temperature, the power it takes, and what slows it down. For the log's line each
 * minute, for the line when the device is lost, and for the debug overlay (F3): a laptop's card can fall to a tenth of its speed
 * from heat or a weak power supply, which the frame times alone don't tell from work that is too much.
 *
 * NVIDIA cards on Windows and Linux, through the library their driver brings (NVML); nothing for the others. Read once a second on
 * a thread of its own, started by the first question.
 */
namespace RHI
{
	struct GpuHealth
	{
		bool Valid = false;
		uint32_t ClockMHz = 0;
		uint32_t MaxClockMHz = 0;   // the highest the card has
		uint32_t Celsius = 0;
		float Watts = 0.0f;         // 0: the card doesn't say
		std::string SlowedBy;       // "heat", "the power supply", "its power limit" (empty: nothing)
	};

	// The last reading
	GpuHealth GetGpuHealth();
	// In words: "1404 of 1911 MHz, 71 C, 58 W, slowed by heat" (empty: not known)
	std::string DescribeGpuHealth();
	// The readings since the last call: "GPU clock 1404 MHz on average (139 to 1880, at most 1911), up to 87 C, slowed by heat
	// for 31 s" (empty: none)
	std::string TakeGpuHealthSummary();
	// Before the program ends: its thread is done
	void StopGpuHealth();
}
