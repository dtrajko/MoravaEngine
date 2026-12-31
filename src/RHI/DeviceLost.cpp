#include "RHI/DeviceLost.h"

#include "Core/Log.h"

#include "RHI/GpuHealth.h"

#include <atomic>


namespace RHI
{
	static std::atomic<bool> s_IsLost{ false };

	void ReportDeviceLost(const std::string& how)
	{
		if (!s_IsLost.exchange(true))
		{
			Log::GetLogger()->critical("RHI: the device is lost ({0}): the driver stopped the GPU, nothing more can be drawn in this run", how);
			if (const std::string health = DescribeGpuHealth(); !health.empty())
			{
				Log::GetLogger()->info("RHI: the GPU at the last reading: {0}", health);
			}
		}
	}

	bool IsDeviceLost()
	{
		return s_IsLost;
	}
}
