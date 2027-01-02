#include "RHI/Vulkan/VulkanCommandList.h"
#include "RHI/Vulkan/VulkanDevice.h"
#include "RHI/Vulkan/VulkanPipeline.h"
#include "RHI/Vulkan/VulkanResources.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include "Platform/Vulkan/VulkanAllocator.h"
#include "Platform/Vulkan/VulkanContext.h"
#include "Platform/Vulkan/VulkanFrameSync.h"

#include "Core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstring>


namespace RHI::Vulkan
{
	// ---- States

	VulkanState ConvertTextureState(ResourceStates state, Format format, bool depthTarget)
	{
		if (state == ResourceStates::Unknown)
		{
			return {};
		}
		const VkPipelineStageFlags depthTests = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		const FormatInfo& info = GetFormatInfo(format);
		const bool depthFormat = info.HasDepth || info.HasStencil;
		auto has = [&](ResourceStates bits) { return Any(state & bits); };

		VulkanState result;
		result.Stages = 0;
		if (has(ResourceStates::ConstantBuffer)) { result.Access |= VK_ACCESS_UNIFORM_READ_BIT; result.Stages |= ShaderStages; }
		if (has(ResourceStates::VertexBuffer)) { result.Access |= VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT; result.Stages |= VK_PIPELINE_STAGE_VERTEX_INPUT_BIT; }
		if (has(ResourceStates::IndexBuffer)) { result.Access |= VK_ACCESS_INDEX_READ_BIT; result.Stages |= VK_PIPELINE_STAGE_VERTEX_INPUT_BIT; }
		if (has(ResourceStates::IndirectArgument)) { result.Access |= VK_ACCESS_INDIRECT_COMMAND_READ_BIT; result.Stages |= VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT; }
		if (has(ResourceStates::FragmentShaderResource)) { result.Access |= VK_ACCESS_SHADER_READ_BIT; result.Stages |= VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT; }
		if (has(ResourceStates::NonFragmentShaderResource))
		{
			result.Access |= VK_ACCESS_SHADER_READ_BIT;
			result.Stages |= ShaderStages & ~VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
		}
		// (Written by the compute and fragment stages. Not by the vertex stage: see the vertex stage's waits in RequireTextureState)
		if (has(ResourceStates::Storage))
		{
			result.Access |= VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
			result.Stages |= ShaderStages & ~VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
		}
		if (has(ResourceStates::RenderTarget))
		{
			result.Access |= VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
			result.Stages |= VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		}
		if (has(ResourceStates::DepthWrite))
		{
			result.Access |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
			result.Stages |= depthTests;
		}
		if (has(ResourceStates::DepthRead)) { result.Access |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT; result.Stages |= depthTests; }
		if (has(ResourceStates::CopyDest | ResourceStates::ResolveDest)) { result.Access |= VK_ACCESS_TRANSFER_WRITE_BIT; result.Stages |= VK_PIPELINE_STAGE_TRANSFER_BIT; }
		if (has(ResourceStates::CopySource | ResourceStates::ResolveSource)) { result.Access |= VK_ACCESS_TRANSFER_READ_BIT; result.Stages |= VK_PIPELINE_STAGE_TRANSFER_BIT; }
		if (has(ResourceStates::Present)) { result.Stages |= VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT; }
		// (Structures are traced against by the compute and fragment stages)
		if (has(ResourceStates::AccelStructRead))
		{
			result.Access |= VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
			result.Stages |= VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
		}
		if (has(ResourceStates::AccelStructWrite))
		{
			result.Access |= VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
			result.Stages |= VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
		}
		if (has(ResourceStates::AccelStructBuildInput))
		{
			result.Access |= VK_ACCESS_SHADER_READ_BIT;
			result.Stages |= VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
		}
		if (has(ResourceStates::Common))
		{
			result.Access |= VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
			result.Stages |= VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
		}
		if (result.Stages == 0)
		{
			result.Stages = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		}

		// The layout: of the state that needs one most
		if (has(ResourceStates::Storage | ResourceStates::Common)) result.Layout = VK_IMAGE_LAYOUT_GENERAL;
		else if (has(ResourceStates::RenderTarget)) result.Layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		else if (has(ResourceStates::DepthWrite)) result.Layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		else if (has(ResourceStates::DepthRead) || (depthFormat && depthTarget && has(ResourceStates::ShaderResource))) result.Layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
		else if (has(ResourceStates::ShaderResource)) result.Layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		else if (has(ResourceStates::CopyDest | ResourceStates::ResolveDest)) result.Layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		else if (has(ResourceStates::CopySource | ResourceStates::ResolveSource)) result.Layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		else if (has(ResourceStates::Present)) result.Layout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		else result.Layout = VK_IMAGE_LAYOUT_GENERAL;
		return result;
	}

	VulkanState ConvertBufferState(ResourceStates state)
	{
		if (state == ResourceStates::Unknown)
		{
			// Anything may have used it: everything before waits
			return { VK_IMAGE_LAYOUT_UNDEFINED, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT };
		}
		return ConvertTextureState(state, Format::UNKNOWN);
	}

	bool IsWriteState(ResourceStates state)
	{
		return Any(state & (ResourceStates::Storage | ResourceStates::RenderTarget | ResourceStates::DepthWrite | ResourceStates::CopyDest |
			ResourceStates::ResolveDest | ResourceStates::Common | ResourceStates::AccelStructWrite));
	}

	static TextureSubresourceRange Resolve(TextureSubresourceRange range, const TextureDesc& desc)
	{
		const uint32_t slices = desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize;
		if (range.NumMipLevels == TextureSubresourceRange::AllMipLevels)
		{
			range.NumMipLevels = desc.MipLevels - std::min(range.BaseMipLevel, desc.MipLevels);
		}
		if (range.NumArraySlices == TextureSubresourceRange::AllArraySlices)
		{
			range.NumArraySlices = slices - std::min(range.BaseArraySlice, slices);
		}
		return range;
	}

	static VkImageSubresourceRange ConvertRange(const TextureSubresourceRange& range, VkImageAspectFlags aspects)
	{
		return { aspects, range.BaseMipLevel, range.NumMipLevels, range.BaseArraySlice, range.NumArraySlices };
	}

	// ---- Command lists

	VulkanCommandList::~VulkanCommandList()
	{
		if (!GetBackendDevice())
		{
			return; // (after DestroyDevice: left to the process's end)
		}
		if (m_Open)
		{
			Close();
		}
		HeldResources held = TakeRecording();
		if (!held.Empty())
		{
			m_Device.Run(std::move(held)); // closed and never executed: it runs now
		}
	}

	void VulkanCommandList::Open()
	{
		if (m_Open)
		{
			Close();
		}
		HeldResources held = TakeRecording();
		if (!held.Empty())
		{
			// Opened again without being executed: its last recording runs now
			m_Device.Run(std::move(held));
		}
		m_Textures.clear();
		m_Buffers.clear();
		m_ImageBarriers.clear();
		m_BufferBarriers.clear();
		m_AccelStructs.clear();
		m_MemorySrcAccess = m_MemoryDstAccess = 0;
		m_ScratchUsed = 0;
		m_BarrierSrcStages = m_BarrierDstStages = 0;
		m_Copied = false;
		m_HostReads = false;
		m_InRenderPass = false;
		ClearState();
		m_Open = true;
	}

	NativeObject VulkanCommandList::GetNativeObject(ObjectType type)
	{
		return type == ObjectType::VK_CommandBuffer && m_Open ? NativeObject((void*)GetCommandBuffer()) : NativeObject();
	}

	void VulkanCommandList::Close()
	{
		if (!m_Open)
		{
			return;
		}
		if (m_InRenderPass)
		{
			Log::GetLogger()->error("RHI Vulkan: command list '{0}' closed inside a render pass", m_Params.DebugName);
			EndRenderPass();
		}
		// The textures and buffers back to their initial states, for whatever uses them after this list
		for (TrackedTexture& tracked : m_Textures)
		{
			const TextureDesc& desc = tracked.Texture->GetDesc();
			if (desc.KeepInitialState && desc.InitialState != ResourceStates::Unknown)
			{
				RequireTextureState(tracked.Texture.Get(), AllSubresources, desc.InitialState);
			}
		}
		for (TrackedBuffer& tracked : m_Buffers)
		{
			const BufferDesc& desc = tracked.Buffer->GetDesc();
			if (desc.KeepInitialState && desc.InitialState != ResourceStates::Unknown)
			{
				RequireBufferState(tracked.Buffer.Get(), desc.InitialState);
			}
		}
		for (const auto& [as, state] : m_AccelStructs)
		{
			RequireAccelStructState(as, ResourceStates::AccelStructRead);
		}
		CommitBarriers();
		for (TrackedTexture& tracked : m_Textures)
		{
			if (tracked.Texture->GetDesc().KeepInitialState)
			{
				static_cast<VulkanTexture*>(tracked.Texture.Get())->SetInInitialState();
			}
		}
		m_Textures.clear();
		m_Buffers.clear();
		m_AccelStructs.clear();

		if (m_Copied)
		{
			// The copies' writes before whatever reads the buffers after (the frame's work, submitted later)
			VkMemoryBarrier barrier = {};
			barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
			vkCmdPipelineBarrier(GetCommandBuffer(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
			m_Copied = false;
		}
		if (m_HostReads)
		{
			// The GPU's writes into CPU readable buffers, for the CPU once the submission is done (an event query waited for)
			VkMemoryBarrier barrier = {};
			barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
			barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
			vkCmdPipelineBarrier(GetCommandBuffer(), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
			m_HostReads = false;
		}
		ClearState();
		m_Open = false;
	}

	HeldResources VulkanCommandList::TakeRecording()
	{
		if (m_CommandBuffer)
		{
			vkEndCommandBuffer(m_CommandBuffer);
			m_Held.CommandBuffers.push_back(std::exchange(m_CommandBuffer, VK_NULL_HANDLE));
		}
		m_Kept.clear();
		return std::exchange(m_Held, HeldResources());
	}

	VkCommandBuffer VulkanCommandList::GetCommandBuffer()
	{
		if (!m_CommandBuffer)
		{
			m_CommandBuffer = m_Device.AllocateCommandBuffer();
			// Executed on its own, it may follow any work submitted before it (the frames still in flight, which may read
			// what it writes): that work is done with the memory first
			VkMemoryBarrier barrier = {};
			barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
			barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
			vkCmdPipelineBarrier(m_CommandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0, nullptr, 0,
				nullptr);
		}
		return m_CommandBuffer;
	}

	void VulkanCommandList::Keep(Resource* resource)
	{
		if (resource && m_Kept.insert(resource).second)
		{
			m_Held.References.push_back(ResourceHandle(resource));
		}
	}

	bool VulkanCommandList::CheckOutsideRenderPass(const char* what)
	{
		if (m_InRenderPass)
		{
			Log::GetLogger()->error("RHI Vulkan: {0} inside a render pass (command list '{1}')", what, m_Params.DebugName);
			return false;
		}
		return true;
	}

	// ---- Uploads into buffers

	void VulkanCommandList::PrepareBufferCopy(Buffer* buffer, ResourceStates state)
	{
		Keep(buffer);
		const BufferDesc& desc = buffer->GetDesc();
		m_HostReads = m_HostReads || (state == ResourceStates::CopyDest && desc.CpuAccess == CpuAccess::Read);
		if (Track(buffer, false) || desc.KeepInitialState || static_cast<VulkanBuffer*>(buffer)->GetPermanentState() != ResourceStates::Unknown)
		{
			RequireBufferState(buffer, state);
			CommitBarriers();
		}
		else if (state == ResourceStates::CopyDest)
		{
			m_Copied = true;
		}
	}

	void VulkanCommandList::WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes)
	{
		if (!buffer || !data || byteSize == 0)
		{
			return;
		}
		VulkanBuffer* vulkanBuffer = static_cast<VulkanBuffer*>(buffer);
		if (destOffsetBytes + byteSize > buffer->GetDesc().ByteSize)
		{
			Log::GetLogger()->error("RHI Vulkan: WriteBuffer past the end of '{0}' ({1} + {2} > {3} bytes)", buffer->GetDesc().DebugName, destOffsetBytes,
				byteSize, buffer->GetDesc().ByteSize);
			return;
		}
		if (buffer->GetDesc().CpuAccess == CpuAccess::Write)
		{
			// Into its memory when no frame in flight reads it any more: at the frame's submission (VulkanFrameSync; at once with one frame in
			// flight)
			uint8_t* destination = (uint8_t*)vulkanBuffer->GetMapped() + destOffsetBytes;
			::VulkanFrameSync::WriteMapped(vulkanBuffer->GetMemory(), destination, data, byteSize);
			return;
		}

		// A GPU-only buffer: through a staging buffer and a copy
		if (!CheckOutsideRenderPass("WriteBuffer"))
		{
			return;
		}
		void* mapped = nullptr;
		const VkBuffer staging = CreateStaging(byteSize, &mapped);
		if (!staging)
		{
			return;
		}
		std::memcpy(mapped, data, byteSize);
		PrepareBufferCopy(buffer, ResourceStates::CopyDest);
		VkBufferCopy region = {};
		region.dstOffset = destOffsetBytes;
		region.size = byteSize;
		vkCmdCopyBuffer(GetCommandBuffer(), staging, vulkanBuffer->GetHandle(), 1, &region);
	}

	VkBuffer VulkanCommandList::CreateStaging(size_t byteSize, void** mapped, VkBufferUsageFlags usage)
	{
		VkBufferCreateInfo bufferInfo = {};
		bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bufferInfo.size = byteSize;
		bufferInfo.usage = usage;
		bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		VmaAllocationCreateInfo allocationInfo = {};
		allocationInfo.usage = VMA_MEMORY_USAGE_CPU_ONLY;
		allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
		StagingBuffer staging;
		staging.ByteSize = byteSize;
		VmaAllocationInfo allocated = {};
		const VkResult result = vmaCreateBuffer(::VulkanAllocator::GetVMAAllocator(), &bufferInfo, &allocationInfo, &staging.Buffer,
			&staging.Allocation, &allocated);
		if (result != VK_SUCCESS || !allocated.pMappedData)
		{
			Log::GetLogger()->error("RHI Vulkan: a staging buffer of {0} bytes not made: VkResult {1}", byteSize, (int)result);
			if (result == VK_SUCCESS)
			{
				DestroyStaging(staging);
			}
			return VK_NULL_HANDLE;
		}
		m_Held.Staging.push_back(staging);
		*mapped = allocated.pMappedData;
		return staging.Buffer;
	}

	void VulkanCommandList::ClearBufferUInt(Buffer* buffer, uint32_t clearValue, BufferRange range)
	{
		if (!buffer || !CheckOutsideRenderPass("ClearBufferUInt"))
		{
			return;
		}
		PrepareBufferCopy(buffer, ResourceStates::CopyDest);
		vkCmdFillBuffer(GetCommandBuffer(), GetVkBuffer(buffer), range.ByteOffset, range.ByteSize > 0 ? range.ByteSize : VK_WHOLE_SIZE, clearValue);
	}

	void VulkanCommandList::CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes)
	{
		if (!dest || !src || dataSizeBytes == 0 || !CheckOutsideRenderPass("CopyBuffer"))
		{
			return;
		}
		PrepareBufferCopy(src, ResourceStates::CopySource);
		PrepareBufferCopy(dest, ResourceStates::CopyDest);
		VkBufferCopy region = {};
		region.srcOffset = srcOffsetBytes;
		region.dstOffset = destOffsetBytes;
		region.size = dataSizeBytes;
		vkCmdCopyBuffer(GetCommandBuffer(), GetVkBuffer(src), GetVkBuffer(dest), 1, &region);
	}

	// ---- States and barriers

	VulkanCommandList::TrackedTexture* VulkanCommandList::Track(Texture* texture)
	{
		for (TrackedTexture& tracked : m_Textures)
		{
			if (tracked.Texture.Get() == texture)
			{
				return &tracked;
			}
		}
		Keep(texture);
		VulkanTexture* vulkanTexture = static_cast<VulkanTexture*>(texture);
		const TextureDesc& desc = texture->GetDesc();
		const uint32_t slices = desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize;
		ResourceStates state = ResourceStates::Unknown;
		if (desc.KeepInitialState)
		{
			state = vulkanTexture->IsInInitialState() ? desc.InitialState : ResourceStates::Unknown;
		}
		else if (vulkanTexture->GetPermanentState() != ResourceStates::Unknown)
		{
			state = vulkanTexture->GetPermanentState();
		}
		else if (vulkanTexture->NoteUntracked())
		{
			Log::GetLogger()->error("RHI Vulkan: texture '{0}' used by command list '{1}' in a state the list doesn't know (BeginTrackingTextureState, "
				"KeepInitialState or SetPermanentTextureState): its contents may be lost", desc.DebugName, m_Params.DebugName);
		}
		TrackedTexture& tracked = m_Textures.emplace_back();
		tracked.Texture = texture;
		tracked.States.assign((size_t)desc.MipLevels * slices, state);
		return &tracked;
	}

	VulkanCommandList::TrackedBuffer* VulkanCommandList::Track(Buffer* buffer, bool create)
	{
		for (TrackedBuffer& tracked : m_Buffers)
		{
			if (tracked.Buffer.Get() == buffer)
			{
				return &tracked;
			}
		}
		if (!create)
		{
			return nullptr;
		}
		Keep(buffer);
		const BufferDesc& desc = buffer->GetDesc();
		TrackedBuffer& tracked = m_Buffers.emplace_back();
		tracked.Buffer = buffer;
		tracked.State = desc.KeepInitialState ? desc.InitialState : static_cast<VulkanBuffer*>(buffer)->GetPermanentState();
		return &tracked;
	}

	// A texture's state. One that passes draw into (a shadow map, the scene's color) is read by the fragment and compute stages,
	// never by the vertex stage: the vertices of the next pass don't wait for the pixels of this one. A phone's GPU works on
	// both at once (it sorts a pass's triangles into tiles while it colors the tiles of the pass before), if it is allowed to
	static VulkanState ConvertState(ResourceStates state, const TextureDesc& desc)
	{
		VulkanState result = ConvertTextureState(state, desc.Format, desc.IsRenderTarget);
		if (desc.IsRenderTarget && Any(state & ResourceStates::ShaderResource))
		{
			result.Stages &= ~VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
		}
		return result;
	}

	void VulkanCommandList::RequireTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates state, bool discard)
	{
		if (!texture)
		{
			return;
		}
		TrackedTexture* tracked = Track(texture);
		const TextureDesc& desc = texture->GetDesc();
		const uint32_t slices = desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize;
		subresources = Resolve(subresources, desc);
		const VulkanState after = ConvertState(state, desc);
		const VkImageAspectFlags aspects = GetAspects(desc.Format);
		const VkImage image = static_cast<VulkanTexture*>(texture)->GetImage();
		const uint32_t endMip = std::min(subresources.BaseMipLevel + subresources.NumMipLevels, desc.MipLevels);
		const uint32_t endSlice = std::min(subresources.BaseArraySlice + subresources.NumArraySlices, slices);

		auto addBarrier = [&](ResourceStates current, const VkImageSubresourceRange& range)
		{
			VulkanState before = ConvertState(current, desc);
			if (discard)
			{
				before.Layout = VK_IMAGE_LAYOUT_UNDEFINED; // (after the work before it: its stages and accesses stay)
			}
			VkImageMemoryBarrier barrier = {};
			barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barrier.srcAccessMask = before.Access;
			barrier.dstAccessMask = after.Access;
			barrier.oldLayout = before.Layout;
			barrier.newLayout = after.Layout;
			barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = image;
			barrier.subresourceRange = range;
			m_ImageBarriers.push_back(barrier);
			m_BarrierSrcStages |= before.Stages;
			m_BarrierDstStages |= after.Stages;
		};
		// A read the current state covers already (its bits, in the same layout) needs no barrier and keeps that state: a depth
		// target tested read-only and sampled (DepthRead | ShaderResource) stays so when a binding set asks for ShaderResource
		auto covered = [&](ResourceStates current)
		{
			return !discard && !IsWriteState(state) && (current & state) == state &&
				ConvertState(current, desc).Layout == after.Layout;
		};
		auto needed = [&](ResourceStates current) { return !covered(current) && (discard || current != state || IsWriteState(state)); };

		// All of the range in one state: one barrier
		const ResourceStates first = tracked->States[(size_t)subresources.BaseMipLevel * slices + subresources.BaseArraySlice];
		bool uniform = true;
		for (uint32_t mip = subresources.BaseMipLevel; mip < endMip && uniform; mip++)
		{
			for (uint32_t slice = subresources.BaseArraySlice; slice < endSlice; slice++)
			{
				if (tracked->States[(size_t)mip * slices + slice] != first)
				{
					uniform = false;
					break;
				}
			}
		}
		if (uniform)
		{
			if (needed(first))
			{
				addBarrier(first, { aspects, subresources.BaseMipLevel, endMip - subresources.BaseMipLevel, subresources.BaseArraySlice,
					endSlice - subresources.BaseArraySlice });
			}
		}
		else
		{
			for (uint32_t mip = subresources.BaseMipLevel; mip < endMip; mip++)
			{
				for (uint32_t slice = subresources.BaseArraySlice; slice < endSlice; slice++)
				{
					const ResourceStates current = tracked->States[(size_t)mip * slices + slice];
					if (needed(current))
					{
						addBarrier(current, { aspects, mip, 1, slice, 1 });
					}
				}
			}
		}
		for (uint32_t mip = subresources.BaseMipLevel; mip < endMip; mip++)
		{
			for (uint32_t slice = subresources.BaseArraySlice; slice < endSlice; slice++)
			{
				ResourceStates& current = tracked->States[(size_t)mip * slices + slice];
				current = covered(current) ? current : state;
			}
		}
	}

	void VulkanCommandList::RequireBufferState(Buffer* buffer, ResourceStates state)
	{
		if (!buffer)
		{
			return;
		}
		if (buffer->GetDesc().CpuAccess == CpuAccess::Write && !IsWriteState(state) && !Track(buffer, false))
		{
			// Only the CPU writes it, before the submission that reads it: the submission is its barrier (the uniform buffers)
			Keep(buffer);
			return;
		}
		TrackedBuffer* tracked = Track(buffer);
		if (!IsWriteState(state) && !IsWriteState(tracked->State) && state != ResourceStates::Unknown && (tracked->State & state) == state) // a read the state covers already
		{
			return;
		}
		const VulkanState before = ConvertBufferState(tracked->State);
		const VulkanState after = ConvertBufferState(state);
		VkBufferMemoryBarrier barrier = {};
		barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
		barrier.srcAccessMask = before.Access;
		barrier.dstAccessMask = after.Access;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.buffer = GetVkBuffer(buffer);
		barrier.offset = 0;
		barrier.size = VK_WHOLE_SIZE;
		m_BufferBarriers.push_back(barrier);
		m_BarrierSrcStages |= before.Stages;
		m_BarrierDstStages |= after.Stages;
		tracked->State = state;
	}

	void VulkanCommandList::BeginTrackingTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates stateBits)
	{
		if (!texture)
		{
			return;
		}
		// (Not Track's starting state: the one given)
		TrackedTexture* tracked = nullptr;
		for (TrackedTexture& t : m_Textures)
		{
			tracked = t.Texture.Get() == texture ? &t : tracked;
		}
		const TextureDesc& desc = texture->GetDesc();
		const uint32_t slices = desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize;
		if (!tracked)
		{
			Keep(texture);
			tracked = &m_Textures.emplace_back();
			tracked->Texture = texture;
			tracked->States.assign((size_t)desc.MipLevels * slices, ResourceStates::Unknown);
		}
		subresources = Resolve(subresources, desc);
		for (uint32_t mip = subresources.BaseMipLevel; mip < std::min(subresources.BaseMipLevel + subresources.NumMipLevels, desc.MipLevels); mip++)
		{
			for (uint32_t slice = subresources.BaseArraySlice; slice < std::min(subresources.BaseArraySlice + subresources.NumArraySlices, slices); slice++)
			{
				tracked->States[(size_t)mip * slices + slice] = stateBits;
			}
		}
	}

	void VulkanCommandList::BeginTrackingBufferState(Buffer* buffer, ResourceStates stateBits)
	{
		if (buffer)
		{
			Track(buffer)->State = stateBits;
		}
	}

	void VulkanCommandList::SetTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates stateBits)
	{
		if (CheckOutsideRenderPass("SetTextureState"))
		{
			RequireTextureState(texture, subresources, stateBits);
		}
	}

	void VulkanCommandList::SetBufferState(Buffer* buffer, ResourceStates stateBits)
	{
		if (CheckOutsideRenderPass("SetBufferState"))
		{
			RequireBufferState(buffer, stateBits);
		}
	}

	void VulkanCommandList::SetResourceStatesForBindingSet(BindingSet* bindingSet)
	{
		const BindingSetDesc* desc = bindingSet ? bindingSet->GetDesc() : nullptr;
		if (!desc || !CheckOutsideRenderPass("SetResourceStatesForBindingSet"))
		{
			return;
		}
		for (const BindingSetItem& item : desc->Bindings)
		{
			switch (item.Type)
			{
			case ResourceType::Texture: RequireTextureState(static_cast<Texture*>(item.ResourceHandle), item.Subresources, ResourceStates::ShaderResource); break;
			case ResourceType::StorageTexture: RequireTextureState(static_cast<Texture*>(item.ResourceHandle), item.Subresources, ResourceStates::Storage); break;
			case ResourceType::Buffer: RequireBufferState(static_cast<Buffer*>(item.ResourceHandle), ResourceStates::ShaderResource); break;
			case ResourceType::StorageBuffer: RequireBufferState(static_cast<Buffer*>(item.ResourceHandle), ResourceStates::Storage); break;
			case ResourceType::ConstantBuffer: RequireBufferState(static_cast<Buffer*>(item.ResourceHandle), ResourceStates::ConstantBuffer); break;
			case ResourceType::AccelStruct: RequireAccelStructState(static_cast<rt::AccelStruct*>(item.ResourceHandle), ResourceStates::AccelStructRead); break;
			default: break;
			}
		}
	}

	void VulkanCommandList::SetPermanentTextureState(Texture* texture, ResourceStates stateBits)
	{
		if (texture && CheckOutsideRenderPass("SetPermanentTextureState"))
		{
			RequireTextureState(texture, AllSubresources, stateBits);
			static_cast<VulkanTexture*>(texture)->SetPermanentState(stateBits);
		}
	}

	void VulkanCommandList::SetPermanentBufferState(Buffer* buffer, ResourceStates stateBits)
	{
		if (buffer && CheckOutsideRenderPass("SetPermanentBufferState"))
		{
			RequireBufferState(buffer, stateBits);
			static_cast<VulkanBuffer*>(buffer)->SetPermanentState(stateBits);
		}
	}

	void VulkanCommandList::CommitBarriers()
	{
		const bool memory = m_MemorySrcAccess != 0 || m_MemoryDstAccess != 0;
		if (m_ImageBarriers.empty() && m_BufferBarriers.empty() && !memory)
		{
			return;
		}
		if (!CheckOutsideRenderPass("CommitBarriers"))
		{
			return;
		}
		VkMemoryBarrier memoryBarrier = {};
		memoryBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
		memoryBarrier.srcAccessMask = m_MemorySrcAccess;
		memoryBarrier.dstAccessMask = m_MemoryDstAccess;
		vkCmdPipelineBarrier(GetCommandBuffer(), m_BarrierSrcStages, m_BarrierDstStages, 0, memory ? 1 : 0, &memoryBarrier,
			(uint32_t)m_BufferBarriers.size(), m_BufferBarriers.data(), (uint32_t)m_ImageBarriers.size(), m_ImageBarriers.data());
		m_MemorySrcAccess = m_MemoryDstAccess = 0;
		m_ImageBarriers.clear();
		m_BufferBarriers.clear();
		m_BarrierSrcStages = m_BarrierDstStages = 0;
	}

	ResourceStates VulkanCommandList::GetTextureSubresourceState(Texture* texture, uint32_t arraySlice, uint32_t mipLevel)
	{
		for (const TrackedTexture& tracked : m_Textures)
		{
			if (tracked.Texture.Get() == texture)
			{
				const TextureDesc& desc = texture->GetDesc();
				const uint32_t slices = desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize;
				const size_t index = (size_t)mipLevel * slices + arraySlice;
				return index < tracked.States.size() ? tracked.States[index] : ResourceStates::Unknown;
			}
		}
		return ResourceStates::Unknown;
	}

	ResourceStates VulkanCommandList::GetBufferState(Buffer* buffer)
	{
		const TrackedBuffer* tracked = Track(buffer, false);
		return tracked ? tracked->State : ResourceStates::Unknown;
	}

	// ---- Clears and copies of textures

	void VulkanCommandList::ClearTextureFloat(Texture* texture, TextureSubresourceRange subresources, const Color& clearColor)
	{
		if (!texture || !CheckOutsideRenderPass("ClearTextureFloat"))
		{
			return;
		}
		subresources = Resolve(subresources, texture->GetDesc());
		RequireTextureState(texture, subresources, ResourceStates::CopyDest, true);
		CommitBarriers();
		const VkClearColorValue value = { { clearColor.R, clearColor.G, clearColor.B, clearColor.A } };
		const VkImageSubresourceRange range = ConvertRange(subresources, VK_IMAGE_ASPECT_COLOR_BIT);
		vkCmdClearColorImage(GetCommandBuffer(), GetVkImage(texture), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
	}

	void VulkanCommandList::ClearTextureUInt(Texture* texture, TextureSubresourceRange subresources, uint32_t clearColor)
	{
		if (!texture || !CheckOutsideRenderPass("ClearTextureUInt"))
		{
			return;
		}
		subresources = Resolve(subresources, texture->GetDesc());
		RequireTextureState(texture, subresources, ResourceStates::CopyDest, true);
		CommitBarriers();
		VkClearColorValue value = {};
		value.uint32[0] = value.uint32[1] = value.uint32[2] = value.uint32[3] = clearColor;
		const VkImageSubresourceRange range = ConvertRange(subresources, VK_IMAGE_ASPECT_COLOR_BIT);
		vkCmdClearColorImage(GetCommandBuffer(), GetVkImage(texture), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
	}

	void VulkanCommandList::ClearDepthStencilTexture(Texture* texture, TextureSubresourceRange subresources, bool clearDepth, float depth, bool clearStencil,
		uint8_t stencil)
	{
		if (!texture || (!clearDepth && !clearStencil) || !CheckOutsideRenderPass("ClearDepthStencilTexture"))
		{
			return;
		}
		const FormatInfo& info = GetFormatInfo(texture->GetDesc().Format);
		const VkImageAspectFlags aspects = (clearDepth && info.HasDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) |
			(clearStencil && info.HasStencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
		if (!aspects)
		{
			return;
		}
		subresources = Resolve(subresources, texture->GetDesc());
		// (Both aspects cleared: the old contents don't matter)
		RequireTextureState(texture, subresources, ResourceStates::CopyDest, aspects == GetAspects(texture->GetDesc().Format));
		CommitBarriers();
		const VkClearDepthStencilValue value = { depth, stencil };
		const VkImageSubresourceRange range = ConvertRange(subresources, aspects);
		vkCmdClearDepthStencilImage(GetCommandBuffer(), GetVkImage(texture), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
	}

	void VulkanCommandList::CopyTexture(Texture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion)
	{
		if (!dest || !src || !CheckOutsideRenderPass("CopyTexture"))
		{
			return;
		}
		const TextureDesc& srcDesc = src->GetDesc();
		const uint32_t mipWidth = std::max(srcDesc.Width >> srcRegion.MipLevel, 1u);
		const uint32_t mipHeight = std::max(srcDesc.Height >> srcRegion.MipLevel, 1u);
		const uint32_t mipDepth = srcDesc.Dimension == TextureDimension::Texture3D ? std::max(srcDesc.Depth >> srcRegion.MipLevel, 1u) : 1u;
		VkImageCopy region = {};
		region.srcSubresource = { GetAspects(srcDesc.Format), srcRegion.MipLevel, srcRegion.ArraySlice, 1 };
		region.srcOffset = { (int32_t)srcRegion.X, (int32_t)srcRegion.Y, (int32_t)srcRegion.Z };
		region.dstSubresource = { GetAspects(dest->GetDesc().Format), destRegion.MipLevel, destRegion.ArraySlice, 1 };
		region.dstOffset = { (int32_t)destRegion.X, (int32_t)destRegion.Y, (int32_t)destRegion.Z };
		region.extent.width = srcRegion.Width == ~0u ? mipWidth - srcRegion.X : srcRegion.Width;
		region.extent.height = srcRegion.Height == ~0u ? mipHeight - srcRegion.Y : srcRegion.Height;
		region.extent.depth = srcRegion.Depth == ~0u ? mipDepth - srcRegion.Z : srcRegion.Depth;

		RequireTextureState(src, TextureSubresourceRange(srcRegion.MipLevel, 1, srcRegion.ArraySlice, 1), ResourceStates::CopySource);
		RequireTextureState(dest, TextureSubresourceRange(destRegion.MipLevel, 1, destRegion.ArraySlice, 1), ResourceStates::CopyDest);
		CommitBarriers();
		vkCmdCopyImage(GetCommandBuffer(), GetVkImage(src), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, GetVkImage(dest), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1, &region);
	}

	void VulkanCommandList::CopyTexture(StagingTexture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion)
	{
		CopyStaging(static_cast<VulkanStagingTexture*>(dest), destRegion, src, srcRegion, false);
	}

	void VulkanCommandList::CopyTexture(Texture* dest, const TextureRegion& destRegion, StagingTexture* src, const TextureRegion& srcRegion)
	{
		CopyStaging(static_cast<VulkanStagingTexture*>(src), srcRegion, dest, destRegion, true);
	}

	void VulkanCommandList::CopyStaging(VulkanStagingTexture* staging, const TextureRegion& stagingRegion, Texture* texture, const TextureRegion& textureRegion,
		bool toTexture)
	{
		if (!staging || !texture || !CheckOutsideRenderPass("CopyTexture (staging)"))
		{
			return;
		}
		uint64_t offset = 0;
		size_t rowPitch = 0, slicePitch = 0;
		if (!staging->Locate(stagingRegion, offset, rowPitch, slicePitch))
		{
			Log::GetLogger()->error("RHI Vulkan: CopyTexture outside staging texture '{0}'", staging->GetDesc().DebugName);
			return;
		}
		Keep(staging);
		const TextureDesc& desc = texture->GetDesc();
		const uint32_t mipWidth = std::max(desc.Width >> textureRegion.MipLevel, 1u);
		const uint32_t mipHeight = std::max(desc.Height >> textureRegion.MipLevel, 1u);
		const uint32_t mipDepth = desc.Dimension == TextureDimension::Texture3D ? std::max(desc.Depth >> textureRegion.MipLevel, 1u) : 1u;
		// The staging texture's rows are its mip's: as many texels long, as many rows high
		const TextureDesc& stagingDesc = staging->GetDesc();
		VkBufferImageCopy region = {};
		region.bufferOffset = offset;
		region.bufferRowLength = std::max(stagingDesc.Width >> stagingRegion.MipLevel, 1u);
		region.bufferImageHeight = std::max(stagingDesc.Height >> stagingRegion.MipLevel, 1u);
		region.imageSubresource = { GetAspects(desc.Format), textureRegion.MipLevel, textureRegion.ArraySlice, 1 };
		region.imageOffset = { (int32_t)textureRegion.X, (int32_t)textureRegion.Y, (int32_t)textureRegion.Z };
		region.imageExtent.width = textureRegion.Width == ~0u ? mipWidth - textureRegion.X : textureRegion.Width;
		region.imageExtent.height = textureRegion.Height == ~0u ? mipHeight - textureRegion.Y : textureRegion.Height;
		region.imageExtent.depth = textureRegion.Depth == ~0u ? mipDepth - textureRegion.Z : textureRegion.Depth;

		const TextureSubresourceRange range(textureRegion.MipLevel, 1, textureRegion.ArraySlice, 1);
		RequireTextureState(texture, range, toTexture ? ResourceStates::CopyDest : ResourceStates::CopySource);
		CommitBarriers();
		PrepareBufferCopy(staging->GetBuffer(), toTexture ? ResourceStates::CopySource : ResourceStates::CopyDest);
		const VkBuffer buffer = GetVkBuffer(staging->GetBuffer());
		if (toTexture)
		{
			vkCmdCopyBufferToImage(GetCommandBuffer(), buffer, GetVkImage(texture), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
		}
		else
		{
			vkCmdCopyImageToBuffer(GetCommandBuffer(), GetVkImage(texture), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
		}
	}

	void VulkanCommandList::ResolveTexture(Texture* dest, const TextureSubresourceRange& destSubresources, Texture* src,
		const TextureSubresourceRange& srcSubresources)
	{
		if (!dest || !src || !CheckOutsideRenderPass("ResolveTexture"))
		{
			return;
		}
		const TextureSubresourceRange srcRange = Resolve(srcSubresources, src->GetDesc());
		const TextureSubresourceRange destRange = Resolve(destSubresources, dest->GetDesc());
		RequireTextureState(src, srcRange, ResourceStates::ResolveSource);
		RequireTextureState(dest, destRange, ResourceStates::ResolveDest);
		CommitBarriers();
		for (uint32_t mip = 0; mip < std::min(srcRange.NumMipLevels, destRange.NumMipLevels); mip++)
		{
			const uint32_t srcMip = srcRange.BaseMipLevel + mip;
			VkImageResolve region = {};
			region.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, srcMip, srcRange.BaseArraySlice, srcRange.NumArraySlices };
			region.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, destRange.BaseMipLevel + mip, destRange.BaseArraySlice, srcRange.NumArraySlices };
			region.extent = { std::max(src->GetDesc().Width >> srcMip, 1u), std::max(src->GetDesc().Height >> srcMip, 1u), 1 };
			vkCmdResolveImage(GetCommandBuffer(), GetVkImage(src), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, GetVkImage(dest),
				VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
		}
	}

	// ---- Uploads into textures

	void VulkanCommandList::WriteTexture(Texture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch)
	{
		if (!dest || !data || !CheckOutsideRenderPass("WriteTexture"))
		{
			return;
		}
		const TextureDesc& desc = dest->GetDesc();
		const FormatInfo& info = GetFormatInfo(desc.Format);
		if (mipLevel >= desc.MipLevels || arraySlice >= (desc.Dimension == TextureDimension::Texture3D ? 1u : desc.ArraySize) || info.HasDepth ||
			info.HasStencil)
		{
			Log::GetLogger()->error("RHI Vulkan: WriteTexture into '{0}' (mip level {1}, array slice {2}) can't be done", desc.DebugName, mipLevel,
				arraySlice);
			return;
		}
		// The level's size in texels, and in the format's blocks (compressed formats: 4 x 4 texels a block)
		const uint32_t width = std::max(desc.Width >> mipLevel, 1u);
		const uint32_t height = std::max(desc.Height >> mipLevel, 1u);
		const uint32_t depth = desc.Dimension == TextureDimension::Texture3D ? std::max(desc.Depth >> mipLevel, 1u) : 1u;
		const uint32_t blockSize = std::max<uint32_t>(info.BlockSize, 1u);
		const uint32_t blockRows = (height + blockSize - 1) / blockSize;
		const size_t rowBytes = (size_t)((width + blockSize - 1) / blockSize) * info.BytesPerBlock;
		const size_t byteSize = rowBytes * blockRows * depth;

		// Into the staging buffer, the rows packed (the source's rows may be further apart)
		void* mapped = nullptr;
		const VkBuffer staging = CreateStaging(byteSize, &mapped);
		if (!staging)
		{
			return;
		}
		uint8_t* destination = (uint8_t*)mapped;
		const uint8_t* source = (const uint8_t*)data;
		if (rowPitch == rowBytes && (depth == 1 || depthPitch == rowBytes * blockRows))
		{
			std::memcpy(destination, source, byteSize);
		}
		else
		{
			for (uint32_t z = 0; z < depth; z++)
			{
				for (uint32_t row = 0; row < blockRows; row++)
				{
					std::memcpy(destination + (z * blockRows + row) * rowBytes, source + z * depthPitch + row * rowPitch, rowBytes);
				}
			}
		}

		RequireTextureState(dest, TextureSubresourceRange(mipLevel, 1, arraySlice, 1), ResourceStates::CopyDest);
		CommitBarriers();
		VkBufferImageCopy region = {};
		region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mipLevel, arraySlice, 1 };
		region.imageExtent = { width, height, depth };
		vkCmdCopyBufferToImage(GetCommandBuffer(), staging, static_cast<VulkanTexture*>(dest)->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
			&region);
	}

	void VulkanCommandList::GenerateMips(Texture* texture)
	{
		if (!texture || !CheckOutsideRenderPass("GenerateMips"))
		{
			return;
		}
		const TextureDesc& desc = texture->GetDesc();
		const FormatInfo& info = GetFormatInfo(desc.Format);
		if (info.BlockSize > 1 || info.HasDepth || info.HasStencil || desc.Dimension == TextureDimension::Texture3D)
		{
			Log::GetLogger()->error("RHI Vulkan: GenerateMips of '{0}' ({1}): only for uncompressed color textures", desc.DebugName, info.Name);
			return;
		}
		// Each level made from the one before it, filtered (a blit)
		const VkImage image = static_cast<VulkanTexture*>(texture)->GetImage();
		RequireTextureState(texture, TextureSubresourceRange(0, 1, 0, TextureSubresourceRange::AllArraySlices), ResourceStates::CopySource);
		for (uint32_t mip = 1; mip < desc.MipLevels; mip++)
		{
			RequireTextureState(texture, TextureSubresourceRange(mip, 1, 0, TextureSubresourceRange::AllArraySlices), ResourceStates::CopyDest);
			CommitBarriers();
			VkImageBlit blit = {};
			blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 0, desc.ArraySize };
			blit.srcOffsets[1] = { (int32_t)std::max(desc.Width >> (mip - 1), 1u), (int32_t)std::max(desc.Height >> (mip - 1), 1u), 1 };
			blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, desc.ArraySize };
			blit.dstOffsets[1] = { (int32_t)std::max(desc.Width >> mip, 1u), (int32_t)std::max(desc.Height >> mip, 1u), 1 };
			vkCmdBlitImage(GetCommandBuffer(), image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
				VK_FILTER_LINEAR);
			RequireTextureState(texture, TextureSubresourceRange(mip, 1, 0, TextureSubresourceRange::AllArraySlices), ResourceStates::CopySource);
		}
		CommitBarriers();
	}

	// ---- Render passes

	static VkAttachmentLoadOp ConvertLoadOp(LoadOp op)
	{
		return op == LoadOp::Load ? VK_ATTACHMENT_LOAD_OP_LOAD : op == LoadOp::Clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	}

	static VkAttachmentStoreOp ConvertStoreOp(StoreOp op)
	{
		return op == StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
	}

	void VulkanCommandList::BeginRenderPass(const RenderPassDesc& desc)
	{
		if (!CheckOutsideRenderPass("BeginRenderPass"))
		{
			return;
		}
		VulkanRenderPasses::Key key;
		std::vector<VkImageView> views;
		std::vector<Texture*> textures;
		std::vector<VkClearValue> clearValues;
		uint32_t width = 0, height = 0, layers = 1;

		// An attachment's view, and the render area (the first attachment's mip)
		auto attach = [&](const FramebufferAttachment& attachment, VkImageAspectFlags aspects) -> Format
		{
			Texture* texture = attachment.Texture;
			const TextureDesc& textureDesc = texture->GetDesc();
			const TextureSubresourceRange range = Resolve(attachment.Subresources, textureDesc);
			const Format format = attachment.Format == Format::UNKNOWN ? textureDesc.Format : attachment.Format;
			const TextureDimension dimension = range.NumArraySlices > 1 ? TextureDimension::Texture2DArray :
				textureDesc.SampleCount > 1 ? TextureDimension::Texture2DMS : TextureDimension::Texture2D;
			views.push_back(static_cast<VulkanTexture*>(texture)->GetView(TextureSubresourceRange(range.BaseMipLevel, 1, range.BaseArraySlice,
				range.NumArraySlices), dimension, format, aspects));
			textures.push_back(texture);
			if (width == 0)
			{
				width = std::max(textureDesc.Width >> range.BaseMipLevel, 1u);
				height = std::max(textureDesc.Height >> range.BaseMipLevel, 1u);
				layers = range.NumArraySlices;
			}
			return format;
		};

		const bool resolves = std::any_of(desc.ColorTargets.begin(), desc.ColorTargets.end(), [](const RenderPassDesc::ColorTarget& t) { return t.Resolve.Valid(); });
		for (const RenderPassDesc::ColorTarget& target : desc.ColorTargets)
		{
			if (!target.Attachment.Valid() || (resolves && !target.Resolve.Valid()))
			{
				Log::GetLogger()->error("RHI Vulkan: render pass '{0}': a color target without its texture (or its resolve target)", desc.DebugName);
				return;
			}
			RequireTextureState(target.Attachment.Texture, target.Attachment.Subresources, ResourceStates::RenderTarget, target.Load != LoadOp::Load);
			VulkanRenderPasses::Attachment attachment;
			attachment.Format = ConvertFormat(attach(target.Attachment, VK_IMAGE_ASPECT_COLOR_BIT));
			attachment.Samples = (VkSampleCountFlagBits)target.Attachment.Texture->GetDesc().SampleCount;
			attachment.Load = ConvertLoadOp(target.Load);
			attachment.Store = ConvertStoreOp(target.Store);
			attachment.Layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			key.Colors.push_back(attachment);
			VkClearValue clear = {};
			clear.color = { { target.ClearColor.R, target.ClearColor.G, target.ClearColor.B, target.ClearColor.A } };
			clearValues.push_back(clear);
		}
		for (const RenderPassDesc::ColorTarget& target : desc.ColorTargets)
		{
			if (!resolves)
			{
				break;
			}
			RequireTextureState(target.Resolve.Texture, target.Resolve.Subresources, ResourceStates::RenderTarget, true);
			VulkanRenderPasses::Attachment attachment;
			attachment.Format = ConvertFormat(attach(target.Resolve, VK_IMAGE_ASPECT_COLOR_BIT));
			attachment.Load = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
			attachment.Layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			key.Resolves.push_back(attachment);
			clearValues.push_back({});
		}
		if (desc.Depth.Attachment.Valid())
		{
			const FramebufferAttachment& depth = desc.Depth.Attachment;
			const Format format = depth.Format == Format::UNKNOWN ? depth.Texture->GetDesc().Format : depth.Format;
			const FormatInfo& info = GetFormatInfo(format);
			const bool discard = !depth.IsReadOnly && desc.Depth.DepthLoad != LoadOp::Load && (!info.HasStencil || desc.Depth.StencilLoad != LoadOp::Load);
			RequireTextureState(depth.Texture, depth.Subresources, depth.IsReadOnly ? ResourceStates::DepthRead : ResourceStates::DepthWrite, discard);
			attach(depth, GetAspects(format));
			key.Depth.Format = ConvertFormat(format);
			key.Depth.Samples = (VkSampleCountFlagBits)depth.Texture->GetDesc().SampleCount;
			key.Depth.Load = ConvertLoadOp(desc.Depth.DepthLoad);
			key.Depth.Store = ConvertStoreOp(desc.Depth.DepthStore);
			key.Depth.StencilLoad = info.HasStencil ? ConvertLoadOp(desc.Depth.StencilLoad) : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
			key.Depth.StencilStore = info.HasStencil ? ConvertStoreOp(desc.Depth.StencilStore) : VK_ATTACHMENT_STORE_OP_DONT_CARE;
			if (depth.IsReadOnly && m_Device.HasStoreOpNone())
			{
				// Nothing is written: storing would count as a write, which the shaders that read the depth meanwhile and after
				// would have to wait for
				key.Depth.StencilLoad = info.HasStencil ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
				key.Depth.Store = key.Depth.StencilStore = VK_ATTACHMENT_STORE_OP_NONE_EXT;
			}
			key.Depth.Layout = depth.IsReadOnly ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
			VkClearValue clear = {};
			clear.depthStencil = { desc.Depth.ClearDepth, desc.Depth.ClearStencil };
			clearValues.push_back(clear);
		}
		if (views.empty())
		{
			Log::GetLogger()->error("RHI Vulkan: render pass '{0}' without targets", desc.DebugName);
			return;
		}
		CommitBarriers();

		VulkanRenderPasses& renderPasses = m_Device.GetRenderPasses();
		const VkRenderPass renderPass = renderPasses.GetRenderPass(key);
		const VkFramebuffer framebuffer = renderPass ? renderPasses.GetFramebuffer(renderPass, views, textures, width, height, layers) : VK_NULL_HANDLE;
		if (!framebuffer)
		{
			return;
		}
		VkRenderPassBeginInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
		info.renderPass = renderPass;
		info.framebuffer = framebuffer;
		info.renderArea.extent = { width, height };
		info.clearValueCount = (uint32_t)clearValues.size();
		info.pClearValues = clearValues.data();
		vkCmdBeginRenderPass(GetCommandBuffer(), &info, VK_SUBPASS_CONTENTS_INLINE);
		m_InRenderPass = true;
		m_ViewportSet = false; // (another render area)
	}

	void VulkanCommandList::EndRenderPass()
	{
		if (!m_InRenderPass)
		{
			Log::GetLogger()->error("RHI Vulkan: EndRenderPass without a render pass (command list '{0}')", m_Params.DebugName);
			return;
		}
		vkCmdEndRenderPass(GetCommandBuffer());
		m_InRenderPass = false;
	}

	// ---- Draws and dispatches

	void VulkanCommandList::ClearState()
	{
		m_GraphicsPipeline = nullptr;
		m_ComputePipeline = nullptr;
		m_DrawConstantsLayout = VK_NULL_HANDLE;
		m_DrawConstantsStages = 0;
		m_DrawConstantsSize = 0;
		m_GraphicsBindings.clear();
		m_ComputeBindings.clear();
		m_VertexBuffers.clear();
		m_IndexBuffer = IndexBufferBinding();
		m_ViewportSet = false;
		m_IndirectParams = nullptr;
		m_ComputeIndirectParams = nullptr;
	}

	void VulkanCommandList::BindDescriptorSets(VkPipelineBindPoint bindPoint, VkPipelineLayout layout, const std::vector<BindingSet*>& bindings)
	{
		for (BindingSet* bindingSet : bindings)
		{
			const VkDescriptorSet descriptorSet = GetVkDescriptorSet(bindingSet); // (a binding set's or a bindless table's)
			if (!descriptorSet)
			{
				continue; // (draw constants only)
			}
			Keep(bindingSet);
			vkCmdBindDescriptorSets(GetCommandBuffer(), bindPoint, layout, static_cast<VulkanBindingLayout*>(bindingSet->GetLayout())->GetRegisterSpace(),
				1, &descriptorSet, 0, nullptr);
		}
	}

	void VulkanCommandList::SetGraphicsState(const GraphicsState& state)
	{
		VulkanGraphicsPipeline* pipeline = static_cast<VulkanGraphicsPipeline*>(state.Pipeline);
		if (!m_InRenderPass || !pipeline)
		{
			Log::GetLogger()->error("RHI Vulkan: SetGraphicsState {0} (command list '{1}')", pipeline ? "outside a render pass" : "without a pipeline",
				m_Params.DebugName);
			return;
		}
		const VkCommandBuffer commandBuffer = GetCommandBuffer();
		const VkPipelineLayout layout = pipeline->GetLayout().Layout;
		if (pipeline != m_GraphicsPipeline)
		{
			Keep(pipeline);
			vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->GetPipeline());
			m_GraphicsPipeline = pipeline;
			m_GraphicsBindings.clear(); // (another layout: bound again)
			m_ViewportSet = false;      // (its scissor may differ)
		}
		m_DrawConstantsLayout = layout;
		m_DrawConstantsStages = pipeline->GetLayout().DrawConstantsStages;
		m_DrawConstantsSize = pipeline->GetLayout().DrawConstantsSize;

		if (state.Bindings != m_GraphicsBindings)
		{
			BindDescriptorSets(VK_PIPELINE_BIND_POINT_GRAPHICS, layout, state.Bindings);
			m_GraphicsBindings = state.Bindings;
		}

		auto sameVertexBuffers = [&]()
		{
			if (state.VertexBuffers.size() != m_VertexBuffers.size())
			{
				return false;
			}
			for (size_t i = 0; i < m_VertexBuffers.size(); i++)
			{
				const VertexBufferBinding& a = state.VertexBuffers[i];
				const VertexBufferBinding& b = m_VertexBuffers[i];
				if (a.Buffer != b.Buffer || a.Slot != b.Slot || a.Offset != b.Offset)
				{
					return false;
				}
			}
			return true;
		};
		if (!sameVertexBuffers())
		{
			for (const VertexBufferBinding& binding : state.VertexBuffers)
			{
				Keep(binding.Buffer);
				const VkBuffer buffer = GetVkBuffer(binding.Buffer);
				const VkDeviceSize offset = binding.Offset;
				vkCmdBindVertexBuffers(commandBuffer, binding.Slot, 1, &buffer, &offset);
			}
			m_VertexBuffers = state.VertexBuffers;
		}
		if (state.IndexBuffer.Buffer && (state.IndexBuffer.Buffer != m_IndexBuffer.Buffer || state.IndexBuffer.Offset != m_IndexBuffer.Offset ||
			state.IndexBuffer.Format != m_IndexBuffer.Format))
		{
			Keep(state.IndexBuffer.Buffer);
			vkCmdBindIndexBuffer(commandBuffer, GetVkBuffer(state.IndexBuffer.Buffer), state.IndexBuffer.Offset,
				state.IndexBuffer.Format == Format::R16_UINT ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
			m_IndexBuffer = state.IndexBuffer;
		}

		// The viewports and scissors only when they changed (a pass of many draws sets the same ones for each)
		auto sameViewport = [&]()
		{
			const ViewportState& a = state.Viewport;
			const ViewportState& b = m_Viewport;
			if (a.Viewports.size() != b.Viewports.size() || a.ScissorRects.size() != b.ScissorRects.size())
			{
				return false;
			}
			for (size_t i = 0; i < a.Viewports.size(); i++)
			{
				const Viewport& x = a.Viewports[i];
				const Viewport& y = b.Viewports[i];
				if (x.MinX != y.MinX || x.MaxX != y.MaxX || x.MinY != y.MinY || x.MaxY != y.MaxY || x.MinZ != y.MinZ || x.MaxZ != y.MaxZ)
				{
					return false;
				}
			}
			for (size_t i = 0; i < a.ScissorRects.size(); i++)
			{
				const Rect& x = a.ScissorRects[i];
				const Rect& y = b.ScissorRects[i];
				if (x.MinX != y.MinX || x.MaxX != y.MaxX || x.MinY != y.MinY || x.MaxY != y.MaxY)
				{
					return false;
				}
			}
			return true;
		};
		const bool viewportChanged = !m_ViewportSet || !sameViewport();
		if (viewportChanged)
		{
			m_Viewport = state.Viewport;
			m_ViewportSet = true;
		}
		std::vector<VkViewport> viewports;
		std::vector<VkRect2D> scissors;
		for (const Viewport& v : state.Viewport.Viewports)
		{
			if (!viewportChanged)
			{
				break;
			}
			viewports.push_back({ v.MinX, v.MinY, v.MaxX - v.MinX, v.MaxY - v.MinY, v.MinZ, v.MaxZ });
			if (!pipeline->GetDesc().RenderState.RasterState.ScissorEnable)
			{
				// (A flipped viewport, MinY over MaxY: the same rectangle)
				const float x0 = std::min(v.MinX, v.MaxX), y0 = std::min(v.MinY, v.MaxY);
				scissors.push_back({ { (int32_t)x0, (int32_t)y0 }, { (uint32_t)std::abs(v.MaxX - v.MinX), (uint32_t)std::abs(v.MaxY - v.MinY) } });
			}
		}
		if (viewportChanged && pipeline->GetDesc().RenderState.RasterState.ScissorEnable)
		{
			for (const Rect& r : state.Viewport.ScissorRects)
			{
				scissors.push_back({ { r.MinX, r.MinY }, { (uint32_t)(r.MaxX - r.MinX), (uint32_t)(r.MaxY - r.MinY) } });
			}
		}
		if (!viewports.empty())
		{
			vkCmdSetViewport(commandBuffer, 0, (uint32_t)viewports.size(), viewports.data());
		}
		if (!scissors.empty())
		{
			vkCmdSetScissor(commandBuffer, 0, (uint32_t)scissors.size(), scissors.data());
		}
		if (pipeline->HasDynamicBlendConstants())
		{
			const float constants[4] = { state.BlendConstantColor.R, state.BlendConstantColor.G, state.BlendConstantColor.B, state.BlendConstantColor.A };
			vkCmdSetBlendConstants(commandBuffer, constants);
		}
		if (pipeline->GetDesc().RenderState.DepthStencilState.DynamicStencilRef)
		{
			vkCmdSetStencilReference(commandBuffer, VK_STENCIL_FACE_FRONT_AND_BACK, state.DynamicStencilRefValue);
		}
		if (pipeline->DrawsLines())
		{
			vkCmdSetLineWidth(commandBuffer, std::clamp(state.LineWidth, 1.0f, m_Device.GetLimits().MaxLineWidth));
		}
		m_IndirectParams = state.IndirectParams;
		Keep(state.IndirectParams);
	}

	void VulkanCommandList::Draw(const DrawArguments& args)
	{
		if (!m_GraphicsPipeline || !m_InRenderPass)
		{
			Log::GetLogger()->error("RHI Vulkan: Draw without a graphics state in a render pass (command list '{0}')", m_Params.DebugName);
			return;
		}
		vkCmdDraw(GetCommandBuffer(), args.VertexCount, args.InstanceCount, args.StartVertexLocation, args.StartInstanceLocation);
	}

	void VulkanCommandList::DrawIndexed(const DrawArguments& args)
	{
		if (!m_GraphicsPipeline || !m_InRenderPass || !m_IndexBuffer.Buffer)
		{
			Log::GetLogger()->error("RHI Vulkan: DrawIndexed without a graphics state and an index buffer in a render pass (command list '{0}')",
				m_Params.DebugName);
			return;
		}
		vkCmdDrawIndexed(GetCommandBuffer(), args.VertexCount, args.InstanceCount, args.StartIndexLocation, (int32_t)args.StartVertexLocation,
			args.StartInstanceLocation);
	}

	void VulkanCommandList::DrawIndirect(uint32_t offsetBytes, uint32_t drawCount)
	{
		if (!m_GraphicsPipeline || !m_InRenderPass || !m_IndirectParams)
		{
			Log::GetLogger()->error("RHI Vulkan: DrawIndirect without a graphics state and its arguments (command list '{0}')", m_Params.DebugName);
			return;
		}
		vkCmdDrawIndirect(GetCommandBuffer(), GetVkBuffer(m_IndirectParams), offsetBytes, drawCount, sizeof(DrawIndirectArguments));
	}

	void VulkanCommandList::DrawIndexedIndirect(uint32_t offsetBytes, uint32_t drawCount)
	{
		if (!m_GraphicsPipeline || !m_InRenderPass || !m_IndirectParams || !m_IndexBuffer.Buffer)
		{
			Log::GetLogger()->error("RHI Vulkan: DrawIndexedIndirect without a graphics state, an index buffer and its arguments (command list '{0}')",
				m_Params.DebugName);
			return;
		}
		vkCmdDrawIndexedIndirect(GetCommandBuffer(), GetVkBuffer(m_IndirectParams), offsetBytes, drawCount, sizeof(DrawIndexedIndirectArguments));
	}

	void VulkanCommandList::SetComputeState(const ComputeState& state)
	{
		VulkanComputePipeline* pipeline = static_cast<VulkanComputePipeline*>(state.Pipeline);
		if (!pipeline || !CheckOutsideRenderPass("SetComputeState"))
		{
			return;
		}
		if (m_AutomaticBarriers)
		{
			for (BindingSet* bindingSet : state.Bindings)
			{
				SetResourceStatesForBindingSet(bindingSet);
			}
			if (state.IndirectParams)
			{
				RequireBufferState(state.IndirectParams, ResourceStates::IndirectArgument);
			}
			CommitBarriers();
		}
		const VkCommandBuffer commandBuffer = GetCommandBuffer();
		const VkPipelineLayout layout = pipeline->GetLayout().Layout;
		if (pipeline != m_ComputePipeline)
		{
			Keep(pipeline);
			vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline->GetPipeline());
			m_ComputePipeline = pipeline;
			m_ComputeBindings.clear();
		}
		m_DrawConstantsLayout = layout;
		m_DrawConstantsStages = pipeline->GetLayout().DrawConstantsStages;
		m_DrawConstantsSize = pipeline->GetLayout().DrawConstantsSize;
		if (state.Bindings != m_ComputeBindings)
		{
			BindDescriptorSets(VK_PIPELINE_BIND_POINT_COMPUTE, layout, state.Bindings);
			m_ComputeBindings = state.Bindings;
		}
		m_ComputeIndirectParams = state.IndirectParams;
		Keep(state.IndirectParams);
	}

	void VulkanCommandList::Dispatch(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ)
	{
		if (!m_ComputePipeline || !CheckOutsideRenderPass("Dispatch"))
		{
			return;
		}
		vkCmdDispatch(GetCommandBuffer(), groupsX, groupsY, groupsZ);
	}

	void VulkanCommandList::DispatchIndirect(uint32_t offsetBytes)
	{
		if (!m_ComputePipeline || !m_ComputeIndirectParams || !CheckOutsideRenderPass("DispatchIndirect"))
		{
			return;
		}
		vkCmdDispatchIndirect(GetCommandBuffer(), GetVkBuffer(m_ComputeIndirectParams), offsetBytes);
	}

	void VulkanCommandList::SetDrawConstants(const void* data, size_t byteSize)
	{
		if (!m_DrawConstantsLayout || byteSize > m_DrawConstantsSize || byteSize % 4 != 0)
		{
			Log::GetLogger()->error("RHI Vulkan: SetDrawConstants of {0} bytes: the pipeline set has {1} (command list '{2}')", byteSize, m_DrawConstantsSize,
				m_Params.DebugName);
			return;
		}
		vkCmdPushConstants(GetCommandBuffer(), m_DrawConstantsLayout, m_DrawConstantsStages, 0, (uint32_t)byteSize, data);
	}

	// ---- Queries and markers

	void VulkanCommandList::BeginTimerQuery(TimerQuery* query)
	{
		VulkanTimerQuery* timer = static_cast<VulkanTimerQuery*>(query);
		if (!timer)
		{
			return;
		}
		if (timer->Started)
		{
			Log::GetLogger()->error("RHI Vulkan: a timer query begun again without Device::ResetTimerQuery");
			return;
		}
		Keep(timer);
		vkCmdWriteTimestamp(GetCommandBuffer(), VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timer->GetPool(), 0);
		timer->Started = true;
	}

	void VulkanCommandList::EndTimerQuery(TimerQuery* query)
	{
		VulkanTimerQuery* timer = static_cast<VulkanTimerQuery*>(query);
		if (!timer || !timer->Started || timer->Ended)
		{
			return;
		}
		vkCmdWriteTimestamp(GetCommandBuffer(), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timer->GetPool(), 1);
		timer->Ended = true;
	}

	void VulkanCommandList::BeginPipelineStatisticsQuery(PipelineStatisticsQuery* query)
	{
		VulkanPipelineStatisticsQuery* stats = static_cast<VulkanPipelineStatisticsQuery*>(query);
		if (!stats)
		{
			return;
		}
		if (stats->Started)
		{
			Log::GetLogger()->error("RHI Vulkan: a pipeline statistics query begun again without Device::ResetPipelineStatisticsQuery");
			return;
		}
		Keep(stats);
		vkCmdBeginQuery(GetCommandBuffer(), stats->GetPool(), 0, 0);
		stats->Started = true;
	}

	void VulkanCommandList::EndPipelineStatisticsQuery(PipelineStatisticsQuery* query)
	{
		VulkanPipelineStatisticsQuery* stats = static_cast<VulkanPipelineStatisticsQuery*>(query);
		if (!stats || !stats->Started || stats->Ended)
		{
			return;
		}
		vkCmdEndQuery(GetCommandBuffer(), stats->GetPool(), 0);
		stats->Ended = true;
	}

	static PFN_vkCmdBeginDebugUtilsLabelEXT GetBeginLabel()
	{
		static PFN_vkCmdBeginDebugUtilsLabelEXT s_Begin = (PFN_vkCmdBeginDebugUtilsLabelEXT)vkGetInstanceProcAddr(::VulkanContext::GetInstance(),
			"vkCmdBeginDebugUtilsLabelEXT");
		return s_Begin;
	}

	static PFN_vkCmdEndDebugUtilsLabelEXT GetEndLabel()
	{
		static PFN_vkCmdEndDebugUtilsLabelEXT s_End = (PFN_vkCmdEndDebugUtilsLabelEXT)vkGetInstanceProcAddr(::VulkanContext::GetInstance(),
			"vkCmdEndDebugUtilsLabelEXT");
		return s_End;
	}

	void VulkanCommandList::BeginMarker(const char* name)
	{
		if (PFN_vkCmdBeginDebugUtilsLabelEXT begin = GetBeginLabel(); begin && GetEndLabel() && name)
		{
			VkDebugUtilsLabelEXT label = {};
			label.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT;
			label.pLabelName = name;
			begin(GetCommandBuffer(), &label);
		}
	}

	void VulkanCommandList::EndMarker()
	{
		if (PFN_vkCmdEndDebugUtilsLabelEXT end = GetEndLabel(); end && GetBeginLabel())
		{
			end(GetCommandBuffer());
		}
	}
}
