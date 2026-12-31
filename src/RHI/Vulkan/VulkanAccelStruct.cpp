#include "RHI/Vulkan/VulkanAccelStruct.h"
#include "RHI/Vulkan/VulkanCommandList.h"
#include "RHI/Vulkan/VulkanDevice.h"
#include "RHI/Vulkan/VulkanResources.h"
#include "RHI/Vulkan/VulkanTarget.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>

// The RHI frees only what the GPU is done with (RunGarbageCollection): its calls need no wait before them
#include "Platform/Vulkan/VulkanSyncShimUndef.h"


namespace RHI::Vulkan
{
	static struct AccelStructFunctions
	{
		PFN_vkCreateAccelerationStructureKHR Create = nullptr;
		PFN_vkDestroyAccelerationStructureKHR Destroy = nullptr;
		PFN_vkGetAccelerationStructureBuildSizesKHR GetBuildSizes = nullptr;
		PFN_vkGetAccelerationStructureDeviceAddressKHR GetDeviceAddress = nullptr;
		PFN_vkCmdBuildAccelerationStructuresKHR CmdBuild = nullptr;
		PFN_vkCmdCopyAccelerationStructureKHR CmdCopy = nullptr;
		PFN_vkCmdWriteAccelerationStructuresPropertiesKHR CmdWriteProperties = nullptr;
	} s_Vk;

	bool LoadAccelStructFunctions(VkDevice device)
	{
		s_Vk.Create = (PFN_vkCreateAccelerationStructureKHR)vkGetDeviceProcAddr(device, "vkCreateAccelerationStructureKHR");
		s_Vk.Destroy = (PFN_vkDestroyAccelerationStructureKHR)vkGetDeviceProcAddr(device, "vkDestroyAccelerationStructureKHR");
		s_Vk.GetBuildSizes = (PFN_vkGetAccelerationStructureBuildSizesKHR)vkGetDeviceProcAddr(device, "vkGetAccelerationStructureBuildSizesKHR");
		s_Vk.GetDeviceAddress = (PFN_vkGetAccelerationStructureDeviceAddressKHR)vkGetDeviceProcAddr(device, "vkGetAccelerationStructureDeviceAddressKHR");
		s_Vk.CmdBuild = (PFN_vkCmdBuildAccelerationStructuresKHR)vkGetDeviceProcAddr(device, "vkCmdBuildAccelerationStructuresKHR");
		s_Vk.CmdCopy = (PFN_vkCmdCopyAccelerationStructureKHR)vkGetDeviceProcAddr(device, "vkCmdCopyAccelerationStructureKHR");
		s_Vk.CmdWriteProperties = (PFN_vkCmdWriteAccelerationStructuresPropertiesKHR)vkGetDeviceProcAddr(device, "vkCmdWriteAccelerationStructuresPropertiesKHR");
		return s_Vk.Create && s_Vk.Destroy && s_Vk.GetBuildSizes && s_Vk.GetDeviceAddress && s_Vk.CmdBuild && s_Vk.CmdCopy && s_Vk.CmdWriteProperties;
	}

	static VkDeviceAddress AlignUp(VkDeviceAddress value, uint64_t alignment)
	{
		return (value + alignment - 1) / alignment * alignment;
	}

	static VkBuildAccelerationStructureFlagsKHR ConvertBuildFlags(rt::AccelStructBuildFlags flags)
	{
		using rt::AccelStructBuildFlags;
		VkBuildAccelerationStructureFlagsKHR result = 0;
		if (rt::Any(flags & AccelStructBuildFlags::AllowUpdate)) result |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
		if (rt::Any(flags & AccelStructBuildFlags::AllowCompaction)) result |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
		if (rt::Any(flags & AccelStructBuildFlags::PreferFastTrace)) result |= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
		if (rt::Any(flags & AccelStructBuildFlags::PreferFastBuild)) result |= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
		return result;
	}

	static VkAccelerationStructureGeometryKHR ConvertGeometry(const rt::GeometryDesc& desc)
	{
		const rt::GeometryTriangles& source = desc.Triangles;
		VkAccelerationStructureGeometryKHR geometry = {};
		geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
		geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
		geometry.flags = rt::Any(desc.Flags & rt::GeometryFlags::Opaque) ? VK_GEOMETRY_OPAQUE_BIT_KHR : 0;
		VkAccelerationStructureGeometryTrianglesDataKHR& triangles = geometry.geometry.triangles;
		triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
		triangles.vertexFormat = ConvertFormat(source.VertexFormat);
		triangles.vertexData.deviceAddress = source.VertexBuffer ? source.VertexBuffer->GetGpuVirtualAddress() + source.VertexOffset : 0;
		triangles.vertexStride = source.VertexStride;
		triangles.maxVertex = source.VertexCount > 0 ? source.VertexCount - 1 : 0;
		triangles.indexType = source.IndexFormat == Format::R16_UINT ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
		triangles.indexData.deviceAddress = source.IndexBuffer ? source.IndexBuffer->GetGpuVirtualAddress() + source.IndexOffset : 0;
		return geometry;
	}

	static VkAccelerationStructureGeometryKHR MakeInstancesGeometry(VkDeviceAddress instances)
	{
		VkAccelerationStructureGeometryKHR geometry = {};
		geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
		geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
		geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
		geometry.geometry.instances.data.deviceAddress = instances;
		return geometry;
	}

	static VkAccelerationStructureBuildGeometryInfoKHR MakeBuildInfo(const rt::AccelStructDesc& desc, uint32_t geometryCount,
		const VkAccelerationStructureGeometryKHR* geometries)
	{
		VkAccelerationStructureBuildGeometryInfoKHR info = {};
		info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
		info.type = desc.IsTopLevel ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		info.flags = ConvertBuildFlags(desc.BuildFlags); // (an update's must be those of the build before it)
		info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		info.geometryCount = geometryCount;
		info.pGeometries = geometries;
		return info;
	}

	// ---- The structures

	bool VulkanAccelStructMemory::Create(VkDevice device, uint64_t byteSize, bool topLevel, const std::string& name)
	{
		m_Device = device;
		m_ByteSize = byteSize;
		BufferDesc desc;
		desc.ByteSize = byteSize;
		desc.IsAccelStructStorage = true;
		desc.DebugName = name;
		m_Storage = GetBackendDevice()->CreateBuffer(desc);
		if (!m_Storage)
		{
			return false;
		}
		VkAccelerationStructureCreateInfoKHR info = {};
		info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
		info.buffer = GetVkBuffer(m_Storage.Get());
		info.size = byteSize;
		info.type = topLevel ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		if (s_Vk.Create(device, &info, nullptr, &m_Handle) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: acceleration structure '{0}' ({1} bytes) not made", name, byteSize);
			return false;
		}
		SetObjectName(device, VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR, (uint64_t)m_Handle, name);
		VkAccelerationStructureDeviceAddressInfoKHR addressInfo = {};
		addressInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
		addressInfo.accelerationStructure = m_Handle;
		m_Address = s_Vk.GetDeviceAddress(device, &addressInfo);
		return true;
	}

	void VulkanAccelStructMemory::DestroyNative()
	{
		if (m_Handle)
		{
			s_Vk.Destroy(m_Device, m_Handle, nullptr);
			m_Handle = VK_NULL_HANDLE;
		}
		m_Storage = nullptr;
	}

	NativeObject VulkanAccelStruct::GetNativeObject(ObjectType type)
	{
		return type == ObjectType::VK_AccelerationStructure && m_Memory ? NativeObject((uint64_t)m_Memory->GetHandle()) : NativeObject();
	}

	bool VulkanAccelStruct::Create(VkDevice device)
	{
		// How big the structure and the working memory of its builds can get, for its triangles or its most instances
		std::vector<VkAccelerationStructureGeometryKHR> geometries;
		std::vector<uint32_t> counts;
		if (m_Desc.IsTopLevel)
		{
			geometries.push_back(MakeInstancesGeometry(0));
			counts.push_back(m_Desc.TopLevelMaxInstances);
		}
		for (rt::GeometryDesc& geometry : m_Desc.BottomLevelGeometries)
		{
			geometries.push_back(ConvertGeometry(geometry));
			counts.push_back(geometry.Triangles.IndexCount / 3);
			geometry.Triangles.VertexBuffer = geometry.Triangles.IndexBuffer = nullptr; // (the description keeps no references)
		}
		if (geometries.empty())
		{
			Log::GetLogger()->error("RHI Vulkan: acceleration structure '{0}' of nothing", m_Desc.DebugName);
			return false;
		}
		const VkAccelerationStructureBuildGeometryInfoKHR info = MakeBuildInfo(m_Desc, (uint32_t)geometries.size(), geometries.data());
		VkAccelerationStructureBuildSizesInfoKHR sizes = {};
		sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
		s_Vk.GetBuildSizes(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, counts.data(), &sizes);
		m_BuildScratchSize = sizes.buildScratchSize;
		m_UpdateScratchSize = sizes.updateScratchSize;
		m_Memory = new VulkanAccelStructMemory();
		return m_Memory->Create(device, sizes.accelerationStructureSize, m_Desc.IsTopLevel, m_Desc.DebugName);
	}

	// ---- Compaction

	bool VulkanCompactions::Queries::Create(VkDevice device, uint32_t count)
	{
		m_Device = device;
		VkQueryPoolCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
		info.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;
		info.queryCount = count;
		if (vkCreateQueryPool(device, &info, nullptr, &Pool) != VK_SUCCESS)
		{
			return false;
		}
		VulkanTarget::Get().ResetQueryPool(device, Pool, 0, count);
		return true;
	}

	void VulkanCompactions::Queries::DestroyNative()
	{
		if (Pool)
		{
			vkDestroyQueryPool(m_Device, Pool, nullptr);
			Pool = VK_NULL_HANDLE;
		}
	}

	ResourceHandle VulkanCompactions::Request(VkCommandBuffer commandBuffer, const std::vector<VulkanAccelStruct*>& structures)
	{
		Batch batch;
		batch.Sizes = new Queries();
		if (!batch.Sizes->Create(m_Device, (uint32_t)structures.size()))
		{
			return nullptr; // (they stay as they were built)
		}
		std::vector<VkAccelerationStructureKHR> handles;
		for (VulkanAccelStruct* structure : structures)
		{
			batch.Structures.push_back(structure);
			handles.push_back(structure->GetMemory()->GetHandle());
		}
		s_Vk.CmdWriteProperties(commandBuffer, (uint32_t)handles.size(), handles.data(), VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR,
			batch.Sizes->Pool, 0);
		ResourceHandle queries(batch.Sizes.Get());
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_Pending.push_back(std::move(batch));
		return queries;
	}

	std::vector<VulkanCompactions::Ready> VulkanCompactions::TakeReady()
	{
		std::vector<Ready> ready;
		std::lock_guard<std::mutex> lock(m_Mutex);
		for (size_t i = 0; i < m_Pending.size();)
		{
			Batch& batch = m_Pending[i];
			std::vector<VkDeviceSize> sizes(batch.Structures.size());
			if (vkGetQueryPoolResults(m_Device, batch.Sizes->Pool, 0, (uint32_t)sizes.size(), sizes.size() * sizeof(VkDeviceSize), sizes.data(),
				sizeof(VkDeviceSize), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
			{
				i++; // (VK_NOT_READY: the GPU hasn't built them yet)
				continue;
			}
			for (size_t s = 0; s < sizes.size(); s++)
			{
				// (One only this batch still holds was given up by its owner meanwhile)
				if (sizes[s] > 0 && batch.Structures[s]->GetReferenceCount() > 1)
				{
					ready.push_back({ batch.Structures[s], sizes[s] });
				}
			}
			m_Pending.erase(m_Pending.begin() + i);
		}
		return ready;
	}

	// ---- The command list's part

	void VulkanCommandList::RequireAccelStructState(rt::AccelStruct* as, ResourceStates state)
	{
		if (!as)
		{
			return;
		}
		auto found = m_AccelStructs.find(as);
		if (found == m_AccelStructs.end())
		{
			if (state == ResourceStates::AccelStructRead)
			{
				return; // as every list leaves it
			}
			Keep(as);
			found = m_AccelStructs.emplace(as, ResourceStates::AccelStructRead).first;
		}
		if (found->second == state && !IsWriteState(state))
		{
			return;
		}
		const VulkanState before = ConvertBufferState(found->second);
		const VulkanState after = ConvertBufferState(state);
		m_MemorySrcAccess |= before.Access;
		m_MemoryDstAccess |= after.Access;
		m_BarrierSrcStages |= before.Stages;
		m_BarrierDstStages |= after.Stages;
		found->second = state;
	}

	void VulkanCommandList::SetAccelStructState(rt::AccelStruct* as, ResourceStates stateBits)
	{
		if (CheckOutsideRenderPass("SetAccelStructState"))
		{
			RequireAccelStructState(as, stateBits);
		}
	}

	VkDeviceAddress VulkanCommandList::GetScratch(uint64_t byteSize)
	{
		constexpr uint64_t MinScratch = 1024 * 1024;
		constexpr uint64_t MaxKeptScratch = 32 * 1024 * 1024; // more (a loaded scene's builds) isn't kept after its recording
		const uint64_t alignment = m_Device.GetScratchAlignment();
		const uint64_t needed = byteSize + alignment;
		auto create = [this](uint64_t size)
		{
			BufferDesc desc;
			desc.ByteSize = size;
			desc.IsStorageBuffer = true;
			desc.IsAccelStructStorage = true; // (for its address)
			desc.DebugName = "Acceleration structure scratch";
			return m_Device.CreateBuffer(desc);
		};
		if (needed > MaxKeptScratch)
		{
			const BufferHandle scratch = create(needed);
			Keep(scratch.Get());
			return scratch ? AlignUp(scratch->GetGpuVirtualAddress(), alignment) : 0;
		}
		if (!m_Scratch || m_ScratchUsed + needed > m_Scratch->GetDesc().ByteSize)
		{
			m_Scratch = create(std::max(needed + needed / 2, MinScratch));
			m_ScratchUsed = 0;
			if (!m_Scratch)
			{
				return 0;
			}
		}
		Keep(m_Scratch.Get());
		const VkDeviceAddress address = AlignUp(m_Scratch->GetGpuVirtualAddress() + m_ScratchUsed, alignment);
		m_ScratchUsed += needed;
		return address;
	}

	void VulkanCommandList::BuildBottomLevelAccelStructs(const rt::BottomLevelBuildDesc* builds, size_t numBuilds)
	{
		if (!builds || numBuilds == 0 || !CheckOutsideRenderPass("BuildBottomLevelAccelStructs"))
		{
			return;
		}
		// Each build's part of the scratch memory: they may run side by side
		const uint64_t alignment = m_Device.GetScratchAlignment();
		std::vector<uint64_t> scratchOffsets(numBuilds);
		uint64_t scratchSize = 0;
		for (size_t i = 0; i < numBuilds; i++)
		{
			const VulkanAccelStruct* as = static_cast<const VulkanAccelStruct*>(builds[i].Structure);
			if (!as || !as->GetMemory() || !builds[i].Geometry.Triangles.VertexBuffer || !builds[i].Geometry.Triangles.IndexBuffer)
			{
				Log::GetLogger()->error("RHI Vulkan: a bottom level build without its structure or its buffers (command list '{0}'): none is built",
					m_Params.DebugName);
				return;
			}
			const bool update = as->Built && rt::Any(builds[i].BuildFlags & rt::AccelStructBuildFlags::PerformUpdate);
			scratchOffsets[i] = scratchSize;
			scratchSize += AlignUp(as->GetScratchSize(update), alignment);
		}
		const VkDeviceAddress scratch = GetScratch(scratchSize);
		if (!scratch)
		{
			return;
		}

		std::vector<VkAccelerationStructureGeometryKHR> geometries(numBuilds);
		std::vector<VkAccelerationStructureBuildGeometryInfoKHR> infos(numBuilds);
		std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(numBuilds);
		std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> rangePointers(numBuilds);
		std::vector<VulkanAccelStruct*> compacted;
		for (size_t i = 0; i < numBuilds; i++)
		{
			VulkanAccelStruct* as = static_cast<VulkanAccelStruct*>(builds[i].Structure);
			const rt::GeometryTriangles& triangles = builds[i].Geometry.Triangles;
			RequireAccelStructState(as, ResourceStates::AccelStructWrite);
			Keep(as->GetMemory());
			Keep(triangles.VertexBuffer);
			Keep(triangles.IndexBuffer);
			geometries[i] = ConvertGeometry(builds[i].Geometry);
			infos[i] = MakeBuildInfo(as->GetDesc(), 1, &geometries[i]);
			infos[i].dstAccelerationStructure = as->GetMemory()->GetHandle();
			if (as->Built && rt::Any(builds[i].BuildFlags & rt::AccelStructBuildFlags::PerformUpdate))
			{
				infos[i].mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
				infos[i].srcAccelerationStructure = infos[i].dstAccelerationStructure; // in place
			}
			infos[i].scratchData.deviceAddress = scratch + scratchOffsets[i];
			ranges[i] = {};
			ranges[i].primitiveCount = triangles.IndexCount / 3;
			rangePointers[i] = &ranges[i];
			if (!as->Built && m_Device.GetCompactions().IsSupported() && rt::Any(as->GetDesc().BuildFlags & rt::AccelStructBuildFlags::AllowCompaction))
			{
				compacted.push_back(as);
			}
			as->Built = true;
		}
		CommitBarriers();
		s_Vk.CmdBuild(GetCommandBuffer(), (uint32_t)numBuilds, infos.data(), rangePointers.data());

		if (!compacted.empty())
		{
			for (VulkanAccelStruct* as : compacted)
			{
				RequireAccelStructState(as, ResourceStates::AccelStructRead);
			}
			CommitBarriers();
			const ResourceHandle queries = m_Device.GetCompactions().Request(GetCommandBuffer(), compacted);
			Keep(queries.Get());
		}
	}

	void VulkanCommandList::CompactBottomLevelAccelStructs()
	{
		if (!CheckOutsideRenderPass("CompactBottomLevelAccelStructs"))
		{
			return;
		}
		uint64_t builtBytes = 0, compactedBytes = 0;
		uint32_t count = 0;
		for (const VulkanCompactions::Ready& ready : m_Device.GetCompactions().TakeReady())
		{
			VulkanAccelStruct* as = ready.Structure.Get();
			RefCountPtr<VulkanAccelStructMemory> memory(new VulkanAccelStructMemory());
			if (!memory->Create(m_Device.GetVkDevice(), ready.ByteSize, false, as->GetDesc().DebugName))
			{
				continue; // (it stays as it was built)
			}
			// Built in an earlier list, which left it readable; the frames in flight trace against the old memory until they are done
			Keep(as);
			Keep(as->GetMemory());
			Keep(memory.Get());
			VkCopyAccelerationStructureInfoKHR info = {};
			info.sType = VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR;
			info.src = as->GetMemory()->GetHandle();
			info.dst = memory->GetHandle();
			info.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
			s_Vk.CmdCopy(GetCommandBuffer(), &info);
			builtBytes += as->GetByteSize();
			compactedBytes += ready.ByteSize;
			count++;
			as->SetCompacted(memory);
			m_AccelStructs[as] = ResourceStates::AccelStructWrite; // its new memory, just written
		}
		if (count > 0)
		{
			Log::GetLogger()->info("RHI Vulkan: {0} acceleration structure(s) compacted, {1} KB to {2} KB", count, builtBytes / 1024, compactedBytes / 1024);
		}
	}

	void VulkanCommandList::BuildTopLevelAccelStruct(rt::AccelStruct* structure, const rt::InstanceDesc* instances, size_t numInstances,
		rt::AccelStructBuildFlags buildFlags)
	{
		VulkanAccelStruct* as = static_cast<VulkanAccelStruct*>(structure);
		if (!as || !as->GetMemory() || !CheckOutsideRenderPass("BuildTopLevelAccelStruct"))
		{
			return;
		}
		if (numInstances > as->GetDesc().TopLevelMaxInstances)
		{
			Log::GetLogger()->error("RHI Vulkan: {0} instances for acceleration structure '{1}', made for {2}", numInstances, as->GetDesc().DebugName,
				as->GetDesc().TopLevelMaxInstances);
			numInstances = as->GetDesc().TopLevelMaxInstances;
		}

		// The instances as the build reads them, in memory of this recording's own (their address a multiple of 16)
		constexpr uint64_t InstanceAlignment = 16;
		void* mapped = nullptr;
		const VkBuffer input = CreateStaging(std::max<size_t>(numInstances, 1) * sizeof(VkAccelerationStructureInstanceKHR) + InstanceAlignment, &mapped,
			VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
		const bool update = as->Built && rt::Any(buildFlags & rt::AccelStructBuildFlags::PerformUpdate);
		const VkDeviceAddress scratch = input ? GetScratch(as->GetScratchSize(update)) : 0;
		if (!scratch)
		{
			return;
		}
		VkBufferDeviceAddressInfo addressInfo = {};
		addressInfo.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
		addressInfo.buffer = input;
		const VkDeviceAddress inputAddress = VulkanTarget::Get().GetBufferDeviceAddress(m_Device.GetVkDevice(), &addressInfo);
		const VkDeviceAddress alignedAddress = AlignUp(inputAddress, InstanceAlignment);
		uint8_t* target = (uint8_t*)mapped + (alignedAddress - inputAddress);
		for (size_t i = 0; i < numInstances; i++)
		{
			const rt::InstanceDesc& source = instances[i];
			VkAccelerationStructureInstanceKHR instance = {};
			static_assert(sizeof(instance.transform) == sizeof(source.Transform), "both are 3 rows of 4 floats");
			std::memcpy(&instance.transform, source.Transform, sizeof(source.Transform));
			instance.instanceCustomIndex = source.InstanceID & 0xFFFFFF;
			instance.mask = source.InstanceMask;
			instance.flags = (rt::Any(source.Flags & rt::InstanceFlags::TriangleCullDisable) ? VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR : 0) |
				(rt::Any(source.Flags & rt::InstanceFlags::ForceOpaque) ? VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR : 0);
			if (VulkanAccelStruct* bottomLevel = static_cast<VulkanAccelStruct*>(source.BottomLevelAS); bottomLevel && bottomLevel->GetMemory())
			{
				instance.accelerationStructureReference = bottomLevel->GetMemory()->GetAddress();
				RequireAccelStructState(bottomLevel, ResourceStates::AccelStructRead);
				Keep(bottomLevel->GetMemory()); // (traced against through this one)
			}
			std::memcpy(target + i * sizeof(instance), &instance, sizeof(instance));
		}

		RequireAccelStructState(as, ResourceStates::AccelStructWrite);
		CommitBarriers();
		Keep(as->GetMemory());
		const VkAccelerationStructureGeometryKHR geometry = MakeInstancesGeometry(alignedAddress);
		VkAccelerationStructureBuildGeometryInfoKHR info = MakeBuildInfo(as->GetDesc(), 1, &geometry);
		info.dstAccelerationStructure = as->GetMemory()->GetHandle();
		if (update)
		{
			info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
			info.srcAccelerationStructure = info.dstAccelerationStructure;
		}
		info.scratchData.deviceAddress = scratch;
		VkAccelerationStructureBuildRangeInfoKHR range = {};
		range.primitiveCount = (uint32_t)numInstances;
		const VkAccelerationStructureBuildRangeInfoKHR* rangePointer = &range;
		s_Vk.CmdBuild(GetCommandBuffer(), 1, &info, &rangePointer);
		as->Built = true;
	}
}
