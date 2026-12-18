#pragma once

#include "RHI/RHIDevice.h"

#include <cstddef>
#include <cstdint>


/**
 * Writes into the renderer's RHI buffers, through one command list (RHI::CommandList::WriteBuffer): a buffer the CPU
 * writes (CpuAccessMode::Write) gets its bytes when no frame in flight reads it any more (at Present, with two frames in
 * flight); a GPU-only one through a staging buffer and a copy, done before this returns.
 *
 * Phase R1 (docs/rendering/RHI_Plan.html): the passes still record their own Vulkan command buffers, so the writes are
 * executed at once here; R2 records them into the frame's command list.
 */
namespace EnvMapVulkanUpload
{
	// A helper for the common case: a buffer made to hold at least byteSize (grown by doubling, at least minimumSize). True:
	// the buffer is new (descriptor sets that name it must be written again). The old one is freed after the frames in
	// flight that use it (RHI::Device::RunGarbageCollection), so no wait for the GPU
	bool Reserve(RHI::BufferHandle& buffer, const RHI::BufferDesc& desc, uint64_t byteSize, uint64_t minimumSize = 0);

	void WriteBuffer(RHI::Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes = 0);

	// Before the device goes (the command list is released)
	void Shutdown();
}
