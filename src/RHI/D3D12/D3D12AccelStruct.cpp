#include "RHI/D3D12/D3D12CommandList.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>


namespace RHI::D3D12
{
	static constexpr uint64_t StructureAlignment = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
	static constexpr uint64_t ScratchAlignment = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
	// The buffers the structures share; one larger than a quarter of it gets its own
	static constexpr uint64_t BlockSize = 8ull * 1024 * 1024;

	// ---- Descriptions

	static D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS ConvertBuildFlags(rt::AccelStructBuildFlags flags)
	{
		using rt::AccelStructBuildFlags;
		D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS result = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_NONE;
		if (rt::Any(flags & AccelStructBuildFlags::AllowUpdate)) result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
		if (rt::Any(flags & AccelStructBuildFlags::AllowCompaction)) result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
		if (rt::Any(flags & AccelStructBuildFlags::PreferFastTrace)) result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
		if (rt::Any(flags & AccelStructBuildFlags::PreferFastBuild)) result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
		return result;
	}

	static D3D12_RAYTRACING_GEOMETRY_DESC ConvertGeometry(const rt::GeometryDesc& desc)
	{
		const rt::GeometryTriangles& source = desc.Triangles;
		D3D12_RAYTRACING_GEOMETRY_DESC geometry = {};
		geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
		geometry.Flags = rt::Any(desc.Flags & rt::GeometryFlags::Opaque) ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
		D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& triangles = geometry.Triangles;
		triangles.IndexFormat = source.IndexFormat == Format::R16_UINT ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
		triangles.VertexFormat = ConvertFormat(source.VertexFormat).Shader;
		triangles.IndexCount = source.IndexCount / 3 * 3;
		triangles.VertexCount = source.VertexCount;
		triangles.IndexBuffer = source.IndexBuffer ? static_cast<D3D12Buffer*>(source.IndexBuffer)->GetAddress() + source.IndexOffset : 0;
		triangles.VertexBuffer.StartAddress = source.VertexBuffer ? static_cast<D3D12Buffer*>(source.VertexBuffer)->GetAddress() + source.VertexOffset : 0;
		triangles.VertexBuffer.StrideInBytes = source.VertexStride;
		return geometry;
	}

	static D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS MakeInputs(const rt::AccelStructDesc& desc, uint32_t count, const D3D12_RAYTRACING_GEOMETRY_DESC* geometries,
		D3D12_GPU_VIRTUAL_ADDRESS instances = 0)
	{
		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
		inputs.Type = desc.IsTopLevel ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
		inputs.Flags = ConvertBuildFlags(desc.BuildFlags);
		inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
		inputs.NumDescs = count;
		if (desc.IsTopLevel)
		{
			inputs.InstanceDescs = instances;
		}
		else
		{
			inputs.pGeometryDescs = geometries;
		}
		return inputs;
	}

	// ---- Memory

	D3D12AccelStructMemory::D3D12AccelStructMemory(const BufferHandle& buffer, D3D12MA::VirtualBlock* block, D3D12MA::VirtualAllocation allocation, uint64_t offset, uint64_t byteSize)
		: m_Buffer(buffer), m_Block(block), m_Allocation(allocation), m_Address(static_cast<D3D12Buffer*>(buffer.Get())->GetAddress() + offset), m_ByteSize(byteSize)
	{
	}

	D3D12AccelStructMemory::~D3D12AccelStructMemory()
	{
		if (m_Block)
		{
			m_Block->FreeAllocation(m_Allocation); // (its last reference: the GPU is done with it)
		}
	}

	AccelStructMemoryHandle AccelStructHeap::Allocate(D3D12Device& device, uint64_t byteSize, const std::string& name)
	{
		byteSize = AlignUp(byteSize, StructureAlignment);
		BufferDesc desc;
		desc.IsAccelStructStorage = true;
		if (byteSize > BlockSize / 4)
		{
			desc.ByteSize = byteSize;
			desc.DebugName = name;
			const BufferHandle buffer = device.CreateBuffer(desc);
			return buffer ? AccelStructMemoryHandle(new D3D12AccelStructMemory(buffer, nullptr, {}, 0, byteSize)) : nullptr;
		}
		D3D12MA::VIRTUAL_ALLOCATION_DESC wanted = {};
		wanted.Size = byteSize;
		wanted.Alignment = StructureAlignment;
		D3D12MA::VirtualAllocation allocation = {};
		UINT64 offset = 0;
		std::lock_guard<std::mutex> lock(m_Mutex);
		// The blocks nothing is in any more, but one, go
		bool hasEmpty = false;
		m_Blocks.erase(std::remove_if(m_Blocks.begin(), m_Blocks.end(), [&](const Block& block)
		{
			const bool isSpare = block.Ranges->IsEmpty() && hasEmpty;
			hasEmpty = hasEmpty || block.Ranges->IsEmpty();
			return isSpare;
		}), m_Blocks.end());
		for (const Block& block : m_Blocks)
		{
			if (SUCCEEDED(block.Ranges->Allocate(&wanted, &allocation, &offset)))
			{
				return new D3D12AccelStructMemory(block.Buffer, block.Ranges.Get(), allocation, offset, byteSize);
			}
		}
		Block block;
		desc.ByteSize = BlockSize;
		desc.DebugName = "Acceleration structures";
		block.Buffer = device.CreateBuffer(desc);
		D3D12MA::VIRTUAL_BLOCK_DESC blockDesc = {};
		blockDesc.Size = BlockSize;
		if (!block.Buffer || !device.CheckResult(D3D12MA::CreateVirtualBlock(&blockDesc, &block.Ranges), "memory for acceleration structures") ||
			!device.CheckResult(block.Ranges->Allocate(&wanted, &allocation, &offset), "memory for an acceleration structure"))
		{
			return nullptr;
		}
		m_Blocks.push_back(block);
		return new D3D12AccelStructMemory(block.Buffer, block.Ranges.Get(), allocation, offset, byteSize);
	}

	// ---- The structures

	bool D3D12AccelStruct::Create(D3D12Device& device)
	{
		// How big the structure and the working memory of its builds can get, for its triangles or its most instances
		std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries;
		for (rt::GeometryDesc& geometry : m_Desc.BottomLevelGeometries)
		{
			geometries.push_back(ConvertGeometry(geometry));
			geometry.Triangles.VertexBuffer = geometry.Triangles.IndexBuffer = nullptr; // (the description keeps no references)
		}
		if (m_Desc.IsTopLevel ? m_Desc.TopLevelMaxInstances == 0 : geometries.empty())
		{
			Log::GetLogger()->error("RHI DirectX 12: acceleration structure '{0}' of nothing", m_Desc.DebugName);
			return false;
		}
		const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = MakeInputs(m_Desc, m_Desc.IsTopLevel ? m_Desc.TopLevelMaxInstances : (uint32_t)geometries.size(), geometries.data());
		D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
		device.GetDevice()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
		if (sizes.ResultDataMaxSizeInBytes == 0)
		{
			device.PollMessages();
			Log::GetLogger()->error("RHI DirectX 12: acceleration structure '{0}' not made", m_Desc.DebugName);
			return false;
		}
		m_BuildScratchSize = sizes.ScratchDataSizeInBytes;
		m_UpdateScratchSize = sizes.UpdateScratchDataSizeInBytes;
		m_Memory = device.GetAccelStructHeap().Allocate(device, sizes.ResultDataMaxSizeInBytes, m_Desc.DebugName);
		return m_Memory != nullptr;
	}

	// ---- Compaction

	void AccelStructCompactions::Add(const AccelStructSizesPtr& sizes)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_Pending.push_back(sizes);
	}

	void AccelStructCompactions::Clear()
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_Pending.clear();
	}

	std::vector<AccelStructCompactions::Ready> AccelStructCompactions::TakeReady(D3D12Device& device)
	{
		std::vector<Ready> ready;
		std::lock_guard<std::mutex> lock(m_Mutex);
		if (m_Pending.empty())
		{
			return ready;
		}
		const uint64_t completed = device.GetCompletedSubmission();
		for (size_t i = 0; i < m_Pending.size();)
		{
			const AccelStructSizes& sizes = *m_Pending[i];
			if (sizes.Submission == 0 || sizes.Submission > completed)
			{
				i++;
				continue;
			}
			for (size_t s = 0; s < sizes.Structures.size(); s++)
			{
				uint64_t byteSize = 0;
				std::memcpy(&byteSize, static_cast<D3D12Buffer*>(sizes.Results.Get())->GetMapped() + s * sizeof(byteSize), sizeof(byteSize));
				// (One only this batch still holds was given up by its owner meanwhile)
				if (byteSize > 0 && sizes.Structures[s]->GetReferenceCount() > 1)
				{
					ready.push_back({ sizes.Structures[s], byteSize });
				}
			}
			m_Pending.erase(m_Pending.begin() + i);
		}
		return ready;
	}

	// ---- The command list's part

	// A structure has one state all its life; what orders the builds and the rays are the storage barriers. One for all of them
	// (CommitBarriers), not one each: they share their buffers
	void D3D12CommandList::RequireAccelStructState(rt::AccelStruct* as, ResourceStates state)
	{
		if (!as)
		{
			return;
		}
		const bool writes = Any(state & ResourceStates::AccelStructWrite);
		auto found = m_AccelStructs.find(as);
		if (found == m_AccelStructs.end())
		{
			if (!writes)
			{
				return; // as every list leaves it
			}
			Keep(as);
			found = m_AccelStructs.emplace(as, false).first;
		}
		m_AccelStructBarrier = m_AccelStructBarrier || writes || found->second;
		found->second = writes;
	}

	void D3D12CommandList::SetAccelStructState(rt::AccelStruct* as, ResourceStates stateBits)
	{
		if (CheckOutsideRenderPass("SetAccelStructState"))
		{
			RequireAccelStructState(as, stateBits);
		}
	}

	D3D12_GPU_VIRTUAL_ADDRESS D3D12CommandList::GetScratch(uint64_t byteSize)
	{
		constexpr uint64_t MinScratch = 1024 * 1024;
		constexpr uint64_t MaxKeptScratch = 32 * 1024 * 1024; // more (a loaded scene's builds) isn't kept after its recording
		byteSize = AlignUp(std::max<uint64_t>(byteSize, 1), ScratchAlignment);
		auto create = [this](uint64_t size)
		{
			BufferDesc desc;
			desc.ByteSize = size;
			desc.IsStorageBuffer = true;
			desc.DebugName = "Acceleration structure scratch";
			BufferHandle scratch = m_Device.CreateBuffer(desc);
			if (scratch)
			{
				RequireBufferState(scratch.Get(), ResourceStates::Storage);
			}
			return scratch;
		};
		if (byteSize > MaxKeptScratch)
		{
			const BufferHandle scratch = create(byteSize);
			return scratch ? static_cast<D3D12Buffer*>(scratch.Get())->GetAddress() : 0;
		}
		if (!m_Scratch || m_ScratchUsed + byteSize > m_Scratch->GetDesc().ByteSize)
		{
			m_Scratch = create(std::max(byteSize + byteSize / 2, MinScratch));
			m_ScratchUsed = 0;
			if (!m_Scratch)
			{
				return 0;
			}
		}
		else if (m_ScratchUsed == 0)
		{
			RequireBufferState(m_Scratch.Get(), ResourceStates::Storage); // (after the last recording's builds)
		}
		const D3D12_GPU_VIRTUAL_ADDRESS address = static_cast<D3D12Buffer*>(m_Scratch.Get())->GetAddress() + m_ScratchUsed;
		m_ScratchUsed += byteSize;
		return address;
	}

	// A buffer this list hasn't touched is in COMMON, which a build may read as it is, and so may the draws after it
	void D3D12CommandList::RequireBuildInput(Buffer* buffer)
	{
		const auto tracked = m_Buffers.find(static_cast<D3D12Buffer*>(buffer));
		if (tracked != m_Buffers.end() && tracked->second.Current != D3D12_RESOURCE_STATE_COMMON)
		{
			RequireBufferState(buffer, ResourceStates::AccelStructBuildInput | ResourceStates::ShaderResource | ResourceStates::VertexBuffer | ResourceStates::IndexBuffer);
			return;
		}
		Keep(buffer);
		if (buffer->GetDesc().CpuAccess == CpuAccess::Write)
		{
			m_WrittenBuffers.insert(static_cast<D3D12Buffer*>(buffer));
		}
	}

	void D3D12CommandList::BuildBottomLevelAccelStructs(const rt::BottomLevelBuildDesc* builds, size_t numBuilds)
	{
		if (!builds || numBuilds == 0 || !CheckOutsideRenderPass("BuildBottomLevelAccelStructs"))
		{
			return;
		}
		// Each build's part of the scratch memory: they may run side by side
		auto isUpdate = [&](size_t i) { return static_cast<D3D12AccelStruct*>(builds[i].Structure)->Built && rt::Any(builds[i].BuildFlags & rt::AccelStructBuildFlags::PerformUpdate); };
		std::vector<uint64_t> scratchOffsets(numBuilds);
		uint64_t scratchSize = 0;
		for (size_t i = 0; i < numBuilds; i++)
		{
			const D3D12AccelStruct* as = static_cast<const D3D12AccelStruct*>(builds[i].Structure);
			if (!as || !as->GetMemory() || !builds[i].Geometry.Triangles.VertexBuffer || !builds[i].Geometry.Triangles.IndexBuffer)
			{
				Log::GetLogger()->error("RHI DirectX 12: a bottom level build without its structure or its buffers (command list '{0}'): none is built", m_Params.DebugName);
				return;
			}
			scratchOffsets[i] = scratchSize;
			scratchSize += AlignUp(as->GetScratchSize(isUpdate(i)), ScratchAlignment);
		}
		const D3D12_GPU_VIRTUAL_ADDRESS scratch = GetScratch(scratchSize);
		if (!scratch)
		{
			return;
		}
		for (size_t i = 0; i < numBuilds; i++)
		{
			RequireAccelStructState(builds[i].Structure, ResourceStates::AccelStructWrite);
			RequireBuildInput(builds[i].Geometry.Triangles.VertexBuffer);
			RequireBuildInput(builds[i].Geometry.Triangles.IndexBuffer);
		}
		CommitBarriers();

		AccelStructSizesPtr sizes;
		std::vector<D3D12_GPU_VIRTUAL_ADDRESS> compacted;
		for (size_t i = 0; i < numBuilds; i++)
		{
			D3D12AccelStruct* as = static_cast<D3D12AccelStruct*>(builds[i].Structure);
			Keep(as->GetMemory());
			const D3D12_RAYTRACING_GEOMETRY_DESC geometry = ConvertGeometry(builds[i].Geometry);
			D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {};
			desc.Inputs = MakeInputs(as->GetDesc(), 1, &geometry);
			desc.DestAccelerationStructureData = as->GetMemory()->GetAddress();
			desc.ScratchAccelerationStructureData = scratch + scratchOffsets[i];
			if (isUpdate(i))
			{
				desc.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
				desc.SourceAccelerationStructureData = desc.DestAccelerationStructureData; // in place
			}
			List()->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
			if (!as->Built && rt::Any(as->GetDesc().BuildFlags & rt::AccelStructBuildFlags::AllowCompaction))
			{
				if (!sizes)
				{
					sizes = std::make_shared<AccelStructSizes>();
				}
				sizes->Structures.push_back(as);
				compacted.push_back(desc.DestAccelerationStructureData);
			}
			as->Built = true;
		}
		if (sizes)
		{
			RequestCompactedSizes(sizes, compacted);
		}
	}

	// The GPU writes them into memory of its own, copied from there into memory the CPU reads
	void D3D12CommandList::RequestCompactedSizes(const AccelStructSizesPtr& sizes, const std::vector<D3D12_GPU_VIRTUAL_ADDRESS>& structures)
	{
		BufferDesc desc;
		desc.ByteSize = structures.size() * sizeof(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE_DESC);
		desc.IsStorageBuffer = true;
		desc.DebugName = "Compacted sizes";
		const BufferHandle written = m_Device.CreateBuffer(desc);
		desc.IsStorageBuffer = false;
		desc.CpuAccess = CpuAccess::Read;
		desc.DebugName = "Compacted sizes (results)";
		sizes->Results = m_Device.CreateBuffer(desc);
		if (!written || !sizes->Results)
		{
			return; // (they stay as they were built)
		}
		for (const RefCountPtr<D3D12AccelStruct>& structure : sizes->Structures)
		{
			RequireAccelStructState(structure.Get(), ResourceStates::AccelStructRead);
		}
		RequireBufferState(written.Get(), ResourceStates::Storage);
		CommitBarriers();
		const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC info = { static_cast<D3D12Buffer*>(written.Get())->GetAddress(),
			D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE };
		List()->EmitRaytracingAccelerationStructurePostbuildInfo(&info, (UINT)structures.size(), structures.data());
		CopyBuffer(sizes->Results.Get(), 0, written.Get(), 0, desc.ByteSize);
		m_CompactedSizes.push_back(sizes);
		m_Device.GetCompactions().Add(sizes);
	}

	void D3D12CommandList::CompactBottomLevelAccelStructs()
	{
		if (!CheckOutsideRenderPass("CompactBottomLevelAccelStructs"))
		{
			return;
		}
		uint64_t builtBytes = 0, compactedBytes = 0;
		uint32_t count = 0;
		for (const AccelStructCompactions::Ready& ready : m_Device.GetCompactions().TakeReady(m_Device))
		{
			D3D12AccelStruct* as = ready.Structure.Get();
			const AccelStructMemoryHandle memory = m_Device.GetAccelStructHeap().Allocate(m_Device, ready.ByteSize, as->GetDesc().DebugName);
			if (!memory)
			{
				continue; // (it stays as it was built)
			}
			// Built in an earlier list, which left it readable; the frames in flight trace against the old memory until they are done
			Keep(as->GetMemory());
			Keep(memory.Get());
			List()->CopyRaytracingAccelerationStructure(memory->GetAddress(), as->GetMemory()->GetAddress(), D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
			builtBytes += as->GetByteSize();
			compactedBytes += memory->GetByteSize();
			count++;
			as->SetCompacted(memory);
			Keep(as);
			m_AccelStructs[as] = true; // its new memory, just written
		}
		if (count > 0)
		{
			Log::GetLogger()->info("RHI DirectX 12: {0} acceleration structure(s) compacted, {1} KB to {2} KB", count, builtBytes / 1024, compactedBytes / 1024);
		}
	}

	void D3D12CommandList::BuildTopLevelAccelStruct(rt::AccelStruct* structure, const rt::InstanceDesc* instances, size_t numInstances, rt::AccelStructBuildFlags buildFlags)
	{
		D3D12AccelStruct* as = static_cast<D3D12AccelStruct*>(structure);
		if (!as || !as->GetMemory() || !CheckOutsideRenderPass("BuildTopLevelAccelStruct"))
		{
			return;
		}
		if (numInstances > as->GetDesc().TopLevelMaxInstances)
		{
			Log::GetLogger()->error("RHI DirectX 12: {0} instances for acceleration structure '{1}', made for {2}", numInstances, as->GetDesc().DebugName,
				as->GetDesc().TopLevelMaxInstances);
			numInstances = as->GetDesc().TopLevelMaxInstances;
		}
		const bool update = as->Built && rt::Any(buildFlags & rt::AccelStructBuildFlags::PerformUpdate);
		const Upload input = AllocateUpload(std::max<size_t>(numInstances, 1) * sizeof(D3D12_RAYTRACING_INSTANCE_DESC), D3D12_RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT);
		const D3D12_GPU_VIRTUAL_ADDRESS scratch = input.Resource ? GetScratch(as->GetScratchSize(update)) : 0;
		if (!scratch)
		{
			return;
		}
		for (size_t i = 0; i < numInstances; i++)
		{
			const rt::InstanceDesc& source = instances[i];
			D3D12_RAYTRACING_INSTANCE_DESC instance = {};
			static_assert(sizeof(instance.Transform) == sizeof(source.Transform), "both are 3 rows of 4 floats");
			std::memcpy(instance.Transform, source.Transform, sizeof(source.Transform));
			instance.InstanceID = source.InstanceID & 0xFFFFFF;
			instance.InstanceMask = source.InstanceMask;
			instance.Flags = (rt::Any(source.Flags & rt::InstanceFlags::TriangleCullDisable) ? D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE : 0) |
				(rt::Any(source.Flags & rt::InstanceFlags::ForceOpaque) ? D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_OPAQUE : 0);
			if (D3D12AccelStruct* bottomLevel = static_cast<D3D12AccelStruct*>(source.BottomLevelAS); bottomLevel && bottomLevel->GetMemory())
			{
				instance.AccelerationStructure = bottomLevel->GetMemory()->GetAddress(); // (0: never hit)
				RequireAccelStructState(bottomLevel, ResourceStates::AccelStructRead);
				Keep(bottomLevel->GetMemory()); // (traced against through this one)
			}
			std::memcpy(input.Mapped + i * sizeof(instance), &instance, sizeof(instance));
		}
		RequireAccelStructState(as, ResourceStates::AccelStructWrite);
		CommitBarriers();
		Keep(as->GetMemory());
		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {};
		desc.Inputs = MakeInputs(as->GetDesc(), (uint32_t)numInstances, nullptr, input.Resource->GetGPUVirtualAddress() + input.Offset);
		desc.DestAccelerationStructureData = as->GetMemory()->GetAddress();
		desc.ScratchAccelerationStructureData = scratch;
		if (update)
		{
			desc.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
			desc.SourceAccelerationStructureData = desc.DestAccelerationStructureData;
		}
		List()->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
		as->Built = true;
	}
}
