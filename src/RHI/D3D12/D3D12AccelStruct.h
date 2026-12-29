#pragma once

#include "RHI/D3D12/D3D12Resources.h"

#include <memory>


/**
 * Acceleration structures (Feature::RayTracingAccelStruct) on DirectX 12: their memory, the structures, their compaction, and in
 * D3D12AccelStruct.cpp the command list's builds. Ray tracing is ray queries in the shaders (DXR 1.1); there are no ray tracing
 * pipelines.
 *
 * Vulkan has an object for a structure, DirectX 12 only bytes in a buffer, known by their address. A buffer takes at least 64 KB
 * and most meshes' structures a few, so they share larger buffers.
 */
namespace RHI::D3D12
{
	class AccelStructHeap;

	// A structure's place in one of the heap's buffers: apart from the AccelStruct, which gets a smaller one when it is compacted
	// while the GPU may still trace against the first
	class D3D12AccelStructMemory final : public Resource
	{
	public:
		D3D12AccelStructMemory(const BufferHandle& buffer, D3D12MA::VirtualBlock* block, D3D12MA::VirtualAllocation allocation, uint64_t offset, uint64_t byteSize);
		~D3D12AccelStructMemory() override;
		D3D12_GPU_VIRTUAL_ADDRESS GetAddress() const { return m_Address; }
		uint64_t GetByteSize() const { return m_ByteSize; }

	private:
		BufferHandle m_Buffer;
		ComPtr<D3D12MA::VirtualBlock> m_Block;   // null: a buffer of its own
		D3D12MA::VirtualAllocation m_Allocation = {};
		D3D12_GPU_VIRTUAL_ADDRESS m_Address = 0;
		uint64_t m_ByteSize = 0;
	};
	using AccelStructMemoryHandle = RefCountPtr<D3D12AccelStructMemory>;

	class AccelStructHeap
	{
	public:
		AccelStructMemoryHandle Allocate(D3D12Device& device, uint64_t byteSize, const std::string& name); // null: no memory (logged)
		void Clear() { m_Blocks.clear(); }

	private:
		struct Block
		{
			BufferHandle Buffer;
			ComPtr<D3D12MA::VirtualBlock> Ranges;
		};
		std::mutex m_Mutex;
		std::vector<Block> m_Blocks;
	};

	class D3D12AccelStruct final : public rt::AccelStruct
	{
	public:
		explicit D3D12AccelStruct(const rt::AccelStructDesc& desc) : m_Desc(desc) {}
		bool Create(D3D12Device& device);

		const rt::AccelStructDesc& GetDesc() const override { return m_Desc; }
		bool IsCompacted() const override { return m_Compacted; }
		uint64_t GetByteSize() const override { return m_Memory ? m_Memory->GetByteSize() : 0; }

		D3D12AccelStructMemory* GetMemory() const { return m_Memory.Get(); }
		void SetCompacted(const AccelStructMemoryHandle& memory) { m_Memory = memory; m_Compacted = true; }
		uint64_t GetScratchSize(bool update) const { return update ? m_UpdateScratchSize : m_BuildScratchSize; }

		bool Built = false; // (an update needs a build before it)

	private:
		rt::AccelStructDesc m_Desc;
		AccelStructMemoryHandle m_Memory;
		uint64_t m_BuildScratchSize = 0;
		uint64_t m_UpdateScratchSize = 0;
		bool m_Compacted = false;
	};

	// Structures built with AllowCompaction by one command list, and the buffer the GPU writes the sizes they can get into
	struct AccelStructSizes
	{
		std::vector<RefCountPtr<D3D12AccelStruct>> Structures;
		BufferHandle Results;      // a uint64_t each, read by the CPU
		uint64_t Submission = 0;   // the one that writes them (0: not executed yet)
	};
	using AccelStructSizesPtr = std::shared_ptr<AccelStructSizes>;

	// The device's: a structure is built in one command list and compacted in a later one
	class AccelStructCompactions
	{
	public:
		struct Ready
		{
			RefCountPtr<D3D12AccelStruct> Structure;
			uint64_t ByteSize = 0;
		};
		void Add(const AccelStructSizesPtr& sizes);
		std::vector<Ready> TakeReady(D3D12Device& device);
		void Clear();

	private:
		std::mutex m_Mutex;
		std::vector<AccelStructSizesPtr> m_Pending;
	};
}
