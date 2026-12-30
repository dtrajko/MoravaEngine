#pragma once

#include "RHI/D3D12/D3D12Common.h"
#include "RHI/GpuMemory.h"

#include <D3D12MemAlloc.h>

#include <algorithm>
#include <tuple>


/**
 * Buffers, textures, samplers and queries on DirectX 12. A command list keeps a reference to all it uses until the GPU has run
 * it: when a resource's last reference goes the GPU is done with it, and it is freed at once.
 *
 * States: DirectX 12 has to be told the state a texture is in, exactly, and has nothing for the RHI's "Unknown" (its contents
 * don't matter). So a texture knows the state each of its subresources is in after the last command list executed; a command
 * list notes the state it first needs one in (KeepInitialState: that one), and the device puts the barriers between the two
 * before the list (D3D12Device::Execute). Buffers need none of that: each is in COMMON again after every execution.
 */
namespace RHI::D3D12
{
	class D3D12Buffer final : public Buffer
	{
	public:
		explicit D3D12Buffer(const BufferDesc& desc) : m_Desc(desc) {}
		~D3D12Buffer() override;
		bool Create(D3D12Device& device);

		const BufferDesc& GetDesc() const override { return m_Desc; }
		uint64_t GetGpuVirtualAddress() const override { return m_Desc.IsAccelStructBuildInput || m_Desc.IsAccelStructStorage ? GetAddress() : 0; }
		uint64_t GetShaderAddress() const override { return m_View != DescriptorHeap::None ? (uint64_t)m_View << 32 : 0; }

		ID3D12Resource* Get() const { return m_Resource.Get(); }
		D3D12_GPU_VIRTUAL_ADDRESS GetAddress() const { return m_Resource->GetGPUVirtualAddress(); }
		uint64_t GetSize() const { return m_Size; }        // (rounded up)
		uint8_t* GetMapped() const { return m_Mapped; }    // CpuAccess::Read or Write
		// The GPU's own: one the CPU reads or writes stays in the one state its memory allows
		bool HasStates() const { return m_Desc.CpuAccess == CpuAccess::None; }
		bool IsStorage() const { return m_Desc.IsStorageBuffer && HasStates(); }

		uint64_t LastUse = 0;   // (CpuAccess::Write) the last submission that reads it: written again after it (D3D12Device::MakeWrites)

	private:
		BufferDesc m_Desc;
		ComPtr<D3D12MA::Allocation> m_Allocation;
		ComPtr<ID3D12Resource> m_Resource;
		uint64_t m_Size = 0;
		uint8_t* m_Mapped = nullptr;
		GpuMemoryEntry m_Memory;
		uint32_t m_View = DescriptorHeap::None; // (IsAccelStructBuildInput) the shaders' raw view of all of it: GetShaderAddress
	};

	class D3D12Texture final : public Texture
	{
	public:
		explicit D3D12Texture(const TextureDesc& desc) : m_Desc(desc) {}
		~D3D12Texture() override;
		bool Create(D3D12Device& device);
		// A back buffer: DXGI's resource, in the state a present leaves it in. ReleaseNative gives it back, whoever still holds the
		// texture (the swapchain changes size only then; the GPU is done with it)
		void Adopt(const ComPtr<ID3D12Resource>& resource);
		void ReleaseNative();

		const TextureDesc& GetDesc() const override { return m_Desc; }
		ID3D12Resource* Get() const { return m_Resource.Get(); }
		bool IsTarget() const { return m_IsTarget; }       // color targets, and the textures whose mips the GPU makes

		uint32_t GetSlices() const { return m_Desc.Dimension == TextureDimension::Texture3D ? 1u : m_Desc.ArraySize; }
		uint32_t GetPlanes() const { return GetFormatInfo(m_Desc.Format).HasStencil ? 2u : 1u; }
		uint32_t GetSubresource(uint32_t mip, uint32_t slice, uint32_t plane = 0) const { return mip + (slice + plane * GetSlices()) * m_Desc.MipLevels; }
		uint32_t GetMipWidth(uint32_t mip) const { return std::max(m_Desc.Width >> mip, 1u); }
		uint32_t GetMipHeight(uint32_t mip) const { return std::max(m_Desc.Height >> mip, 1u); }
		uint32_t GetMipDepth(uint32_t mip) const { return m_Desc.Dimension == TextureDimension::Texture3D ? std::max(m_Desc.Depth >> mip, 1u) : 1u; }
		// "All" as numbers, and within the texture
		TextureSubresourceRange Resolve(TextureSubresourceRange range) const;

		// Its views for shaders (dimension Unknown, format UNKNOWN: its own)
		D3D12_SHADER_RESOURCE_VIEW_DESC GetShaderView(TextureDimension dimension, Format format, const TextureSubresourceRange& range) const;
		D3D12_UNORDERED_ACCESS_VIEW_DESC GetStorageView(TextureDimension dimension, Format format, const TextureSubresourceRange& range) const;
		// As a target (one mip, the range's slices), made the first time
		D3D12_CPU_DESCRIPTOR_HANDLE GetTarget(Format format, const TextureSubresourceRange& range);
		D3D12_CPU_DESCRIPTOR_HANDLE GetDepthTarget(const TextureSubresourceRange& range, bool readOnly);

		// Each subresource's state after the last list executed (by GetSubresource, a depth-stencil texture's planes together)
		std::vector<D3D12_RESOURCE_STATES> States;

	private:
		using TargetKey = std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>;

		TextureDesc m_Desc;
		ComPtr<D3D12MA::Allocation> m_Allocation;
		ComPtr<ID3D12Resource> m_Resource;
		bool m_IsTarget = false;
		GpuMemoryEntry m_Memory;
		std::mutex m_TargetsMutex;
		std::map<TargetKey, uint32_t> m_Targets;   // in the device's heap of color or depth targets
	};

	// Its mips and slices one after another in a CpuAccess buffer, each row at a multiple of 256 bytes
	class D3D12StagingTexture final : public StagingTexture
	{
	public:
		explicit D3D12StagingTexture(const TextureDesc& desc) : m_Desc(desc) {}
		bool Create(D3D12Device& device, CpuAccess cpuAccess);

		const TextureDesc& GetDesc() const override { return m_Desc; }
		D3D12Buffer* GetBuffer() const { return static_cast<D3D12Buffer*>(m_Buffer.Get()); }
		const D3D12_PLACED_SUBRESOURCE_FOOTPRINT* GetPlace(uint32_t mip, uint32_t slice) const; // null: it has no such

	private:
		TextureDesc m_Desc;
		BufferHandle m_Buffer;
		std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> m_Places;
	};

	class D3D12Sampler final : public Sampler
	{
	public:
		explicit D3D12Sampler(const SamplerDesc& desc);
		const SamplerDesc& GetDesc() const override { return m_Desc; }
		const D3D12_SAMPLER_DESC& Get() const { return m_Native; }

	private:
		SamplerDesc m_Desc;
		D3D12_SAMPLER_DESC m_Native = {};
	};

	class D3D12EventQuery final : public EventQuery
	{
	public:
		bool IsSet = false;
		uint64_t Submission = 0;
	};

	// Queries of one kind: their heap, and the buffer the GPU writes their results into. A range of both is one query's
	class QueryPool
	{
	public:
		bool Create(D3D12Device& device, D3D12_QUERY_HEAP_TYPE type, uint32_t capacity, uint32_t resultSize, const char* name);
		void Destroy() { m_Results = nullptr; m_Heap = nullptr; }
		uint32_t Allocate(uint32_t count) { return m_Ranges.Allocate(count); }
		void Free(uint32_t first, uint32_t count) { m_Ranges.Free(first, count); }
		ID3D12QueryHeap* Get() const { return m_Heap.Get(); }
		D3D12Buffer* GetResults() const { return static_cast<D3D12Buffer*>(m_Results.Get()); }
		const void* GetResult(uint32_t index) const { return GetResults()->GetMapped() + (uint64_t)index * m_ResultSize; }
		uint64_t GetResultOffset(uint32_t index) const { return (uint64_t)index * m_ResultSize; }

	private:
		ComPtr<ID3D12QueryHeap> m_Heap;
		BufferHandle m_Results;
		RangeAllocator m_Ranges;
		uint32_t m_ResultSize = 0;
	};

	// What a timer and a pipeline statistics query share
	struct QueryState
	{
		uint32_t First = RangeAllocator::None;
		bool Started = false;
		bool Ended = false;
		uint64_t Submission = 0;   // the one that ended it (0: not executed yet)
	};

	class D3D12TimerQuery final : public TimerQuery
	{
	public:
		~D3D12TimerQuery() override;
		QueryState State;          // two timestamps
	};

	class D3D12PipelineStatisticsQuery final : public PipelineStatisticsQuery
	{
	public:
		~D3D12PipelineStatisticsQuery() override;
		QueryState State;
	};
}
