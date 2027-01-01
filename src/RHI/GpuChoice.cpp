#include "RHI/GpuChoice.h"

#include "Core/Log.h"
#include "RHI/GpuFeatures.h"

#include <algorithm>
#include <cctype>
#include <cstdio>


namespace RHI
{
	static std::string s_AskedGpu;

	void SetAskedGpu(const std::string& asked) { s_AskedGpu = asked; }

	const std::string& GetAskedGpu() { return s_AskedGpu; }

	std::string GetGpuVendor(uint32_t vendorId)
	{
		switch (vendorId)
		{
		case 0x10DE: return "NVIDIA";
		case 0x1002: case 0x1022: return "AMD";
		case 0x8086: return "Intel";
		case 0x106B: return "Apple";
		case 0x13B5: return "ARM";
		case 0x5143: return "Qualcomm";
		default: return {};
		}
	}

	std::string GetDriverVersion(const std::string& windowsNumber, const std::string& vendor)
	{
		// NVIDIA's own version is the number's last five digits (32.0.16.1088: 610.88)
		unsigned int part[4] = {};
		if (vendor == "NVIDIA" && std::sscanf(windowsNumber.c_str(), "%u.%u.%u.%u", &part[0], &part[1], &part[2], &part[3]) == 4)
		{
			const unsigned int number = (part[2] % 10) * 10000 + part[3];
			char text[32];
			std::snprintf(text, sizeof(text), "%u.%02u", number / 100, number % 100);
			return std::string(text) + " (" + windowsNumber + ")";
		}
		return windowsNumber;
	}

	static const char* GetKindName(GpuKind kind)
	{
		switch (kind)
		{
		case GpuKind::Discrete: return "a graphics card";
		case GpuKind::Integrated: return "in the processor";
		case GpuKind::Virtual: return "a virtual machine's";
		case GpuKind::Software: return "no GPU, the processor draws";
		default: return "of an unknown kind";
		}
	}

	// Below 0: a is the better one, above 0: b. reason: what decided it. The kind counts first, because it says most about the
	// speed; the driver doesn't tell the speed itself
	static int Compare(const GpuDescription& a, const GpuDescription& b, std::string& reason)
	{
		if (a.Layered != b.Layered)
		{
			reason = "its own driver";
			return a.Layered ? 1 : -1;
		}
		if (a.OnlyBasic.empty() != b.OnlyBasic.empty() && a.Kind != GpuKind::Software && b.Kind != GpuKind::Software)
		{
			reason = "everything the renderer uses";
			return a.OnlyBasic.empty() ? -1 : 1;
		}
		if (a.Kind != b.Kind)
		{
			reason = GetKindName(std::min(a.Kind, b.Kind)); // (the enum's order is the ranking)
			return a.Kind < b.Kind ? -1 : 1;
		}
		if (a.RayTracing != b.RayTracing)
		{
			reason = "ray tracing";
			return a.RayTracing ? -1 : 1;
		}
		if (a.Memory != b.Memory)
		{
			reason = "more memory";
			return a.Memory > b.Memory ? -1 : 1;
		}
		reason = "the first of equal ones";
		return 0;
	}

	bool IsWorthMeasuring(const GpuDescription& gpu)
	{
		return gpu.Missing.empty() && !gpu.Layered && gpu.Kind != GpuKind::Software;
	}

	float GetGpuScore(const GpuDescription& gpu)
	{
		return gpu.Speed * 0.85f + gpu.RayTracingSpeed * 0.15f;
	}

	// What the games here need at their lowest quality level, with room for Windows and other programs. Below it a GPU copies
	// from the computer's memory all the time, however fast it is
	static constexpr uint64_t NeededMemory = 7ull * 1024 * 1024 * 1024 / 4; // 1.75 GB: a card sold with 2 GB says a little less

	// As Compare, with the measured speeds: the GPUs that have one before the others
	static int CompareMeasured(const GpuDescription& a, const GpuDescription& b, std::string& reason)
	{
		if (!IsWorthMeasuring(a) || !IsWorthMeasuring(b))
		{
			return Compare(a, b, reason);
		}
		if (a.SpeedTestFailed != b.SpeedTestFailed)
		{
			reason = "the speed test fails on the other one";
			return a.SpeedTestFailed ? 1 : -1;
		}
		if (a.OnlyBasic.empty() != b.OnlyBasic.empty())
		{
			return Compare(a, b, reason);
		}
		const auto hasMemory = [](const GpuDescription& gpu) { return gpu.Memory == 0 || gpu.Memory >= NeededMemory; };
		if (hasMemory(a) != hasMemory(b))
		{
			reason = "enough memory";
			return hasMemory(a) ? -1 : 1;
		}
		const float scoreA = GetGpuScore(a), scoreB = GetGpuScore(b);
		if (scoreA != scoreB)
		{
			char text[64];
			std::snprintf(text, sizeof(text), "the fastest as measured, %.1f against %.1f", std::max(scoreA, scoreB), std::min(scoreA, scoreB));
			reason = text;
			return scoreA > scoreB ? -1 : 1;
		}
		return Compare(a, b, reason);
	}

	// The best of these (indices of gpus, not empty); an equal one later in the list doesn't replace it
	static int FindBest(const std::vector<GpuDescription>& gpus, const std::vector<int>& candidates, std::string& reason)
	{
		// One without a speed (no GPU timers): its speed can't be compared, so the kinds are, of all of them
		const bool areMeasured = std::all_of(candidates.begin(), candidates.end(), [&](int i)
		{
			return !IsWorthMeasuring(gpus[i]) || gpus[i].Speed > 0.0f || gpus[i].SpeedTestFailed;
		});
		const auto Compare = areMeasured ? CompareMeasured : RHI::Compare;
		std::string ignored;
		int best = candidates[0];
		for (int candidate : candidates)
		{
			best = Compare(gpus[candidate], gpus[best], ignored) < 0 ? candidate : best;
		}
		// Why: what sets it apart from the second best
		int second = -1;
		for (int candidate : candidates)
		{
			if (candidate != best && (second < 0 || Compare(gpus[candidate], gpus[second], ignored) < 0))
			{
				second = candidate;
			}
		}
		if (second < 0)
		{
			reason = gpus.size() == 1 ? "the only one" : "the only one that can run the engine";
		}
		else
		{
			Compare(gpus[best], gpus[second], reason);
		}
		return best;
	}

	static std::string ToLower(std::string text)
	{
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
		return text;
	}

	// The GPUs that asked means: the one with this number, else those with this in their names ("3070" is no number of a list)
	static std::vector<int> FindAsked(const std::vector<GpuDescription>& gpus, const std::string& asked)
	{
		const bool digits = asked.size() < 6 && std::all_of(asked.begin(), asked.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
		if (digits)
		{
			const int number = std::stoi(asked);
			if (number >= 1 && number <= (int)gpus.size())
			{
				return { number - 1 };
			}
		}
		std::vector<int> found;
		for (int i = 0; i < (int)gpus.size(); i++)
		{
			if (ToLower(gpus[i].Name).find(ToLower(asked)) != std::string::npos)
			{
				found.push_back(i);
			}
		}
		return found;
	}

	GpuChoice ChooseGpu(const std::vector<GpuDescription>& gpus, const std::string& asked)
	{
		GpuChoice choice;
		const auto keepUsable = [&](std::vector<int>& candidates)
		{
			candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&](int i) { return !gpus[i].Missing.empty(); }), candidates.end());
		};
		if (!asked.empty())
		{
			std::vector<int> found = FindAsked(gpus, asked);
			const std::string name = found.empty() ? std::string() : gpus[found[0]].Name;
			keepUsable(found);
			if (!found.empty())
			{
				choice.Index = FindBest(gpus, found, choice.Reason);
				choice.Reason = "asked for";
				return choice;
			}
			choice.AskedProblem = name.empty() ? "no GPU here has the number or the name '" + asked + "'" : name + " can't run the engine";
		}
		std::vector<int> usable;
		for (int i = 0; i < (int)gpus.size(); i++)
		{
			usable.push_back(i);
		}
		keepUsable(usable);
		if (!usable.empty())
		{
			choice.Index = FindBest(gpus, usable, choice.Reason);
		}
		return choice;
	}

	std::string DescribeGpu(const GpuDescription& gpu)
	{
		std::string text = gpu.Name + ": " + GetKindName(gpu.Kind);
		if (gpu.Memory > 0)
		{
			char memory[32];
			std::snprintf(memory, sizeof(memory), ", %.1f GB", (double)gpu.Memory / (1024.0 * 1024.0 * 1024.0));
			text += memory;
		}
		text += ", " + gpu.API + (gpu.RayTracing ? ", ray tracing" : "") + (gpu.Layered ? ", on another API's driver" : "");
		if (gpu.Speed > 0.0f)
		{
			char speed[64];
			std::snprintf(speed, sizeof(speed), gpu.RayTracingSpeed > 0.0f ? ", speed %.1f and %.1f" : ", speed %.1f", gpu.Speed, gpu.RayTracingSpeed);
			text += speed;
		}
		text += gpu.SpeedTestFailed ? ", the speed test fails on it" : "";
		for (const std::string& missing : gpu.Missing)
		{
			text += "; can't run the engine: " + missing;
		}
		for (size_t i = 0; gpu.Missing.empty() && i < gpu.OnlyBasic.size(); i++)
		{
			text += (i == 0 ? "; only the Basic level: " : ", ") + gpu.OnlyBasic[i];
		}
		return text;
	}

	void LogGpus(const std::vector<GpuDescription>& gpus, const GpuChoice& choice)
	{
		if (!choice.AskedProblem.empty())
		{
			Log::GetLogger()->warn("GPU: {0}; the best one is used instead", choice.AskedProblem);
		}
		for (int i = 0; i < (int)gpus.size(); i++)
		{
			Log::GetLogger()->info("GPU {0}: {1}{2}", i + 1, DescribeGpu(gpus[i]), i == choice.Index ? " <- used (" + choice.Reason + ")" : std::string());
		}
		if (choice.Index < 0)
		{
			Log::GetLogger()->error("GPU: {0}", gpus.empty() ? "none found" : "none of them can run the engine");
		}
	}

	static std::vector<GpuDescription> s_Gpus;
	static GpuChoice s_GpuChoice;

	void SetGpus(const std::vector<GpuDescription>& gpus, const GpuChoice& choice)
	{
		LogGpus(gpus, choice);
		s_Gpus = gpus;
		s_GpuChoice = choice;
		if (choice.Index >= 0 && !gpus[choice.Index].OnlyBasic.empty())
		{
			std::string reason;
			for (const std::string& missing : gpus[choice.Index].OnlyBasic)
			{
				reason += (reason.empty() ? "the GPU: " : ", ") + missing;
			}
			UseBasicLevel(reason);
		}
#if defined(__ANDROID__)
		// A phone's GPU is slower the more a shader could do, even what it never does: Level1 of the Sample took 55 ms a frame
		// at the normal level and 44 at the Basic one (Mali-G57 MC2, speed 1.3). Only the fastest phones' have the time for
		// more. Not measured yet (the first start): as a slow one
		constexpr float LeastSpeedForNormalLevel = 8.0f;
		if (choice.Index >= 0 && !IsBasicLevel() && !KeepsNormalLevel() && gpus[choice.Index].Speed < LeastSpeedForNormalLevel)
		{
			UseBasicLevel(BasicForPhone);
		}
#endif
	}

	const std::vector<GpuDescription>& GetGpus() { return s_Gpus; }

	const GpuChoice& GetGpuChoice() { return s_GpuChoice; }

	// ---- The test

	bool SelfTestGpuChoice()
	{
		constexpr uint64_t GB = 1024ull * 1024 * 1024;
		const GpuDescription iris = { "Intel(R) Iris(R) Xe Graphics", GpuKind::Integrated, "Vulkan 1.3", 8 * GB, false, false, {} };
		const GpuDescription radeon = { "AMD Radeon(TM) 780M", GpuKind::Integrated, "Vulkan 1.3", 4 * GB, true, false, {} };
		const GpuDescription gtx = { "NVIDIA GeForce GTX 1060", GpuKind::Discrete, "Vulkan 1.3", 6 * GB, false, false, {} };
		const GpuDescription rtx = { "NVIDIA GeForce RTX 4060 Laptop GPU", GpuKind::Discrete, "Vulkan 1.3", 8 * GB, true, false, {} };
		const GpuDescription bigRtx = { "NVIDIA GeForce RTX 4090", GpuKind::Discrete, "Vulkan 1.3", 24 * GB, true, false, {} };
		const GpuDescription layered = { "Microsoft Direct3D12 (NVIDIA GeForce RTX 4060 Laptop GPU)", GpuKind::Discrete, "Vulkan 1.2", 8 * GB, false, true, {} };
		const GpuDescription old = { "NVIDIA GeForce GT 710", GpuKind::Discrete, "Vulkan 1.1", 2 * GB, false, false, { "Vulkan 1.1" } };
		const GpuDescription software = { "llvmpipe", GpuKind::Software, "Vulkan 1.3", 16 * GB, true, false, {} };

		const auto withSpeed = [](GpuDescription gpu, float speed, float rayTracingSpeed)
		{
			gpu.Speed = speed;
			gpu.RayTracingSpeed = rayTracingSpeed;
			return gpu;
		};
		const auto withoutTest = [](GpuDescription gpu)
		{
			gpu.SpeedTestFailed = true;
			return gpu;
		};
		GpuDescription smallGtx = gtx;
		smallGtx.Memory = 1 * GB;
		const auto onlyBasic = [](GpuDescription gpu)
		{
			gpu.OnlyBasic = { "it allows 16 textures in a shader, and 26 are needed" };
			return gpu;
		};

		struct Test
		{
			const char* Computer;
			std::vector<GpuDescription> Gpus;
			const char* Asked;
			int Expected;
			bool AskedProblem;
		};
		const Test tests[] = {
			{ "no GPU", {}, "", -1, false },
			{ "one GPU", { iris }, "", 0, false },
			{ "a laptop, the processor's GPU first", { iris, rtx }, "", 1, false },
			{ "a laptop, the card first", { rtx, iris }, "", 0, false },
			{ "a card without ray tracing beside a processor's GPU with it", { radeon, gtx }, "", 1, false },
			{ "an old card beside a good GPU in the processor", { old, iris }, "", 1, false },
			{ "only an old card", { old }, "", -1, false },
			{ "two cards, one without ray tracing", { gtx, rtx }, "", 1, false },
			{ "two cards, one with more memory", { rtx, bigRtx }, "", 1, false },
			{ "two equal cards", { rtx, rtx }, "", 0, false },
			{ "the same card twice, once through Direct3D 12", { layered, rtx }, "", 1, false },
			{ "a real GPU beside the processor drawing", { software, iris }, "", 1, false },
			{ "no GPU, the processor draws", { software }, "", 0, false },
			{ "asked for by number", { rtx, iris }, "2", 1, false },
			{ "asked for by name", { rtx, iris }, "iris", 1, false },
			{ "a name of digits", { iris, gtx, rtx }, "1060", 1, false },
			{ "a name two have: the better one", { iris, gtx, rtx }, "NVIDIA", 2, false },
			{ "asked for one that isn't there", { iris, rtx }, "Arc", 1, true },
			{ "asked for a number that isn't there", { iris, rtx }, "3", 1, true },
			{ "asked for one that can't", { iris, old }, "710", 0, true },
			{ "measured: a laptop's card is faster", { withSpeed(iris, 6, 0), withSpeed(rtx, 45, 40) }, "", 1, false },
			{ "measured: an old card is slower than the processor's GPU", { withSpeed(gtx, 5, 0), withSpeed(radeon, 14, 8) }, "", 1, false },
			{ "measured: without ray tracing, but much faster", { withSpeed(gtx, 60, 0), withSpeed(rtx, 30, 30) }, "", 0, false },
			{ "measured: a little slower, but with ray tracing", { withSpeed(gtx, 32, 0), withSpeed(rtx, 30, 30) }, "", 1, false },
			{ "measured: faster, but too little memory", { withSpeed(smallGtx, 20, 0), withSpeed(iris, 8, 0) }, "", 1, false },
			{ "measured: the test crashes on the card", { withoutTest(rtx), withSpeed(iris, 6, 0) }, "", 1, false },
			{ "one of them not measured: by their kinds", { withSpeed(radeon, 14, 8), gtx }, "", 1, false },
			{ "measured beside the processor drawing", { software, withSpeed(iris, 6, 0), withSpeed(rtx, 45, 40) }, "", 2, false },
			{ "a card with the Basic level only beside a GPU with everything", { onlyBasic(gtx), iris }, "", 1, false },
			{ "measured: the same, though the card is faster", { withSpeed(onlyBasic(gtx), 20, 0), withSpeed(iris, 6, 0) }, "", 1, false },
			{ "a GPU with the Basic level only beside the processor drawing", { software, onlyBasic(iris) }, "", 1, false },
			{ "only a GPU with the Basic level", { onlyBasic(iris) }, "", 0, false },
			{ "measured: the slower one asked for", { withSpeed(iris, 6, 0), withSpeed(rtx, 45, 40) }, "1", 0, false },
		};
		bool passed = true;
		for (const Test& test : tests)
		{
			const GpuChoice choice = ChooseGpu(test.Gpus, test.Asked);
			if (choice.Index != test.Expected || choice.AskedProblem.empty() == test.AskedProblem)
			{
				Log::GetLogger()->error("GPU choice self-test failed: {0}: GPU {1} instead of {2} ({3}{4})", test.Computer, choice.Index + 1, test.Expected + 1,
					choice.Reason, choice.AskedProblem);
				passed = false;
			}
		}
		if (passed)
		{
			Log::GetLogger()->info("GPU choice self-test passed ({0} made-up computers)", std::size(tests));
		}
		return passed;
	}
}
