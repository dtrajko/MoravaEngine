#include "RHI/GpuHealth.h"

#include "Core/Log.h"

#include "RHI/RHIDevice.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif


namespace RHI
{
	namespace
	{
		// The part of NVML used here (nvml.h; its functions keep their signatures from version to version)
		class NvidiaLibrary
		{
		public:
			bool Open(const std::string& gpuName)
			{
#if defined(_WIN32)
				m_Library = (void*)LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
#elif defined(__linux__)
				m_Library = dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
				int (*init)() = nullptr;
				int (*getCount)(unsigned int*) = nullptr;
				int (*getHandle)(unsigned int, void**) = nullptr;
				int (*getName)(void*, char*, unsigned int) = nullptr;
				if (!m_Library || !Find(init, "nvmlInit_v2") || !Find(m_Shutdown, "nvmlShutdown") || !Find(getCount, "nvmlDeviceGetCount_v2") ||
					!Find(getHandle, "nvmlDeviceGetHandleByIndex_v2") || !Find(getName, "nvmlDeviceGetName") || !Find(m_GetClock, "nvmlDeviceGetClockInfo") ||
					!Find(m_GetMaxClock, "nvmlDeviceGetMaxClockInfo") || !Find(m_GetTemperature, "nvmlDeviceGetTemperature") ||
					!Find(m_GetPower, "nvmlDeviceGetPowerUsage") || !Find(m_GetReasons, "nvmlDeviceGetCurrentClocksThrottleReasons") || init() != 0)
				{
					return false;
				}
				m_IsOpen = true;
				unsigned int count = 0;
				getCount(&count);
				for (unsigned int i = 0; i < count && !m_Device; i++)
				{
					void* device = nullptr;
					char name[96] = {};
					if (getHandle(i, &device) == 0 && getName(device, name, sizeof(name)) == 0 && name[0] != '\0' &&
						(gpuName.find(name) != std::string::npos || std::string(name).find(gpuName) != std::string::npos))
					{
						m_Device = device; // (older drivers say the name without "NVIDIA")
					}
				}
				return m_Device != nullptr;
			}

			void Close()
			{
				if (m_IsOpen)
				{
					m_Shutdown();
				}
				m_IsOpen = false; // (the library stays loaded until the process ends)
			}

			GpuHealth Read() const
			{
				GpuHealth health;
				unsigned int milliwatts = 0;
				unsigned long long reasons = 0;
				health.Valid = m_GetClock(m_Device, 0, &health.ClockMHz) == 0; // 0: the graphics clock; and the GPU's own sensor
				m_GetMaxClock(m_Device, 0, &health.MaxClockMHz);
				m_GetTemperature(m_Device, 0, &health.Celsius);
				if (m_GetPower(m_Device, &milliwatts) == 0) // (many laptops' cards don't say)
				{
					health.Watts = (float)milliwatts / 1000.0f;
				}
				if (m_GetReasons(m_Device, &reasons) == 0)
				{
					health.SlowedBy = (reasons & 0x60) ? "heat" : (reasons & 0x80) ? "the power supply" : (reasons & 0x08) ? "heat or the power supply" :
						(reasons & 0x04) ? "its power limit" : "";
				}
				return health;
			}

		private:
			template <typename Function>
			bool Find(Function& function, const char* name)
			{
#if defined(_WIN32)
				function = reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress((HMODULE)m_Library, name)));
#elif defined(__linux__)
				function = reinterpret_cast<Function>(dlsym(m_Library, name));
#endif
				return function != nullptr;
			}

			void* m_Library = nullptr;
			void* m_Device = nullptr;
			bool m_IsOpen = false;
			int (*m_Shutdown)() = nullptr;
			int (*m_GetClock)(void*, int, unsigned int*) = nullptr;
			int (*m_GetMaxClock)(void*, int, unsigned int*) = nullptr;
			int (*m_GetTemperature)(void*, int, unsigned int*) = nullptr;
			int (*m_GetPower)(void*, unsigned int*) = nullptr;
			int (*m_GetReasons)(void*, unsigned long long*) = nullptr;
		};

		constexpr const char* Reasons[] = { "heat", "the power supply", "heat or the power supply", "its power limit" };

		// The readings of a while
		struct Summary
		{
			uint32_t Readings = 0, Lowest = 0, Highest = 0, Hottest = 0;
			uint64_t ClockSum = 0;
			uint32_t Slowed[std::size(Reasons)] = {}; // readings with each reason
		};

		std::mutex s_Mutex; // of everything below
		std::condition_variable s_Wake;
		std::thread s_Thread;
		bool s_IsStarted = false, s_Stops = false;
		GpuHealth s_Last;
		Summary s_Summary;

		void Watch(const std::string& gpuName)
		{
			NvidiaLibrary library;
			const bool isOpen = library.Open(gpuName);
			std::unique_lock<std::mutex> lock(s_Mutex);
			while (isOpen && !s_Stops)
			{
				lock.unlock();
				const GpuHealth health = library.Read(); // (can take milliseconds: nobody waits for it)
				lock.lock();
				s_Last = health;
				if (health.Valid)
				{
					s_Summary.Lowest = s_Summary.Readings == 0 ? health.ClockMHz : std::min(s_Summary.Lowest, health.ClockMHz);
					s_Summary.Highest = std::max(s_Summary.Highest, health.ClockMHz);
					s_Summary.Hottest = std::max(s_Summary.Hottest, health.Celsius);
					s_Summary.ClockSum += health.ClockMHz;
					s_Summary.Readings++;
					for (size_t i = 0; i < std::size(Reasons); i++)
					{
						s_Summary.Slowed[i] += health.SlowedBy == Reasons[i] ? 1 : 0;
					}
				}
				s_Wake.wait_for(lock, std::chrono::seconds(1), [] { return s_Stops; });
			}
			lock.unlock();
			library.Close();
		}
	}

	GpuHealth GetGpuHealth()
	{
		std::lock_guard<std::mutex> lock(s_Mutex);
		if (!s_IsStarted && !s_Stops && GetDevice())
		{
			s_IsStarted = true;
			const DeviceInfo& info = GetDevice()->GetDeviceInfo();
			if (info.Name.find("NVIDIA") != std::string::npos || info.Vendor == "NVIDIA")
			{
				s_Thread = std::thread(Watch, info.Name);
			}
		}
		return s_Last;
	}

	std::string DescribeGpuHealth()
	{
		const GpuHealth health = GetGpuHealth();
		if (!health.Valid)
		{
			return "";
		}
		char watts[24] = {};
		if (health.Watts > 0.0f)
		{
			std::snprintf(watts, sizeof(watts), ", %.0f W", health.Watts);
		}
		return std::to_string(health.ClockMHz) + " of " + std::to_string(health.MaxClockMHz) + " MHz, " + std::to_string(health.Celsius) + " C" + watts +
			(health.SlowedBy.empty() ? "" : ", slowed by " + health.SlowedBy);
	}

	std::string TakeGpuHealthSummary()
	{
		const GpuHealth last = GetGpuHealth();
		Summary summary;
		{
			std::lock_guard<std::mutex> lock(s_Mutex);
			std::swap(summary, s_Summary);
		}
		if (summary.Readings == 0)
		{
			return "";
		}
		std::string text = "GPU clock " + std::to_string(summary.ClockSum / summary.Readings) + " MHz on average (" + std::to_string(summary.Lowest) + " to " +
			std::to_string(summary.Highest) + ", at most " + std::to_string(last.MaxClockMHz) + "), up to " + std::to_string(summary.Hottest) + " C";
		for (size_t i = 0; i < std::size(Reasons); i++)
		{
			if (summary.Slowed[i] > 0)
			{
				text += std::string(", slowed by ") + Reasons[i] + " for " + std::to_string(summary.Slowed[i]) + " s"; // (a reading a second)
			}
		}
		return text;
	}

	void StopGpuHealth()
	{
		{
			std::lock_guard<std::mutex> lock(s_Mutex);
			s_Stops = true;
		}
		s_Wake.notify_all();
		if (s_Thread.joinable())
		{
			s_Thread.join();
		}
	}
}
