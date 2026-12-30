#pragma once

#include <vulkan/vulkan.h>

#include "RHI/GpuChoice.h"
#include "RHI/RHIDevice.h"

#include <string>
#include <vector>


/**
 * Can this machine run the engine's Vulkan renderer? Asked before a window exists, so a machine that can't is told so in a
 * sentence instead of a crash (docs/engine/Game_Engine_Runtime_Guide.html, 11.4).
 */
namespace VulkanSupport
{
	// The GPU the engine uses (RHI::ChooseGpu, with RHI::GetAskedGpu), and the list in the log. nullptr: none
	VkPhysicalDevice ChooseDevice(const std::vector<VkPhysicalDevice>& devices);

	// This machine's GPUs with a Vulkan driver, in the driver's order (empty: none, or no Vulkan; reason says which)
	std::vector<RHI::GpuDescription> ListGpus(std::string& reason);

	// The same. When none of them has what the renderer requires, reason says what each lacks, in words for a player
	std::vector<RHI::GpuDescription> FindGpus(std::string& reason);

	// What a GPU can do, asked before there is a device (RHI::GpuAbilities) and by the RHI's Vulkan device
	RHI::Limits GetLimits(VkPhysicalDevice device);
	RHI::FormatSupport GetFormatSupport(VkPhysicalDevice device, RHI::Format format);
	bool HasFloat32Filter(VkPhysicalDevice device); // RHI::Feature::Float32Filter

	// As on a computer without Vulkan (--no-vulkan), to test what happens then
	void PretendMissing();
}
