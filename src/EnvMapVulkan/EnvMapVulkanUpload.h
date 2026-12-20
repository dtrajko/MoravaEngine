#pragma once

#include "RHI/RHIDevice.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>


/**
 * Writes into the renderer's RHI buffers, through one command list (RHI::CommandList::WriteBuffer): a buffer the CPU
 * writes (CpuAccess::Write) gets its bytes when no frame in flight reads it any more (at Present, with two frames in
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

	// New textures that keep their initial state between command lists (TextureDesc::KeepInitialState), put into it (their
	// contents undefined) or cleared to clearValue first (all channels, all subresources); done before this returns. From
	// then on every command list knows their state (a texture never in a list before would have its contents dropped by
	// its first transition)
	void InitializeTextures(std::initializer_list<RHI::Texture*> textures);
	void ClearTextures(std::initializer_list<RHI::Texture*> textures, float clearValue);

	// Commands outside the frame (e.g. the probes' fill from the environment), recorded into the uploads' command list and
	// executed (submitted before the next frame's) before this returns
	void Execute(const std::function<void(RHI::CommandList*)>& record);

	// Before the device goes (the command list is released)
	void Shutdown();
}
