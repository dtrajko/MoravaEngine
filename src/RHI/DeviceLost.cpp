#include "RHI/DeviceLost.h"

#include "Core/Log.h"

#include <atomic>


namespace RHI
{
	static std::atomic<bool> s_IsLost{ false };

	void ReportDeviceLost(const std::string& how)
	{
		if (!s_IsLost.exchange(true))
		{
			Log::GetLogger()->critical("RHI: the device is lost ({0}): the driver stopped the GPU, nothing more can be drawn in this run", how);
		}
	}

	bool IsDeviceLost()
	{
		return s_IsLost;
	}
}
