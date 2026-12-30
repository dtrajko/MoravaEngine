#pragma once

#include "RHI/GpuMemory.h"
#include "RHI/RHIDevice.h"

#include <webgpu/webgpu_cpp.h>

#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>


/**
 * Buffers, textures, samplers and queries on WebGPU. WebGPU counts the references to its objects itself and keeps what the
 * GPU still uses, so a released resource goes at once (Vulkan's garbage collection isn't needed).
 *
 * What the CPU reads or writes: WebGPU maps a buffer only for a while and a browser can't wait for it, so a CpuAccess
 * buffer has a copy in the CPU's memory. Written: sent to the GPU's buffer by UnmapBuffer, and while it stays mapped before
 * every submission (what changed). Read: every command list that
 * writes the buffer copies it out at its end, and the copy arrives some frames later (or MapBuffer waits for it, on the
 * desktop only).
 */
namespace RHI::WebGPU
{
	class WebGPUDevice;

	// ---- Formats (WebGPUFormats.cpp)
	wgpu::TextureFormat ConvertFormat(Format format);
	wgpu::VertexFormat ConvertVertexFormat(Format format);
	wgpu::CompareFunction ConvertComparisonFunc(ComparisonFunc func);
	inline bool HasDepth(Format format) { return GetFormatInfo(format).HasDepth; }
	inline bool HasStencil(Format format) { return GetFormatInfo(format).HasStencil; }

	class WebGPUBuffer;
	using MappedBuffers = std::set<WebGPUBuffer*>;

	class WebGPUBuffer final : public Buffer
	{
	public:
		explicit WebGPUBuffer(const BufferDesc& desc) : m_Desc(desc) {}
		~WebGPUBuffer() override;
		bool Create(WebGPUDevice& device, wgpu::BufferUsage moreUsage = wgpu::BufferUsage::None);

		const BufferDesc& GetDesc() const override { return m_Desc; }
		uint64_t GetGpuVirtualAddress() const override { return 0; }

		const wgpu::Buffer& Get() const { return m_Buffer; }
		uint64_t GetSize() const { return m_Size; }

		std::vector<uint8_t> Shadow;        // (CpuAccess::Read or Write) the CPU's copy
		std::vector<uint8_t> Sent;          // (Write, mapped during a submission) what the GPU's has of it: only what differs is sent
		std::weak_ptr<MappedBuffers> MappedIn;   // the device's list it is in while it is mapped for writing
		uint32_t PendingReadbacks = 0;      // copies recorded or on their way
		wgpu::Future LastReadback = {};     // the newest one submitted

	private:
		BufferDesc m_Desc;
		wgpu::Buffer m_Buffer;
		GpuMemoryEntry m_Memory;
		uint64_t m_Size = 0;                // a multiple of 4, as WebGPU's copies need
	};

	class WebGPUTexture final : public Texture
	{
	public:
		explicit WebGPUTexture(const TextureDesc& desc) : m_Desc(desc) {}
		bool Create(WebGPUDevice& device);
		void Adopt(const wgpu::Texture& texture, wgpu::TextureUsage usage) { m_Texture = texture; m_Usage = usage; }   // (a back buffer: the surface's)

		const TextureDesc& GetDesc() const override { return m_Desc; }
		const wgpu::Texture& Get() const { return m_Texture; }
		wgpu::TextureUsage GetUsage() const { return m_Usage; }

		// A view of it, made the first time (for shaders: of a depth-stencil texture its depth)
		wgpu::TextureView GetView(wgpu::TextureViewDimension dimension, Format format, const TextureSubresourceRange& range, bool forShaders);
		TextureSubresourceRange Resolve(TextureSubresourceRange range) const;   // "all" as numbers
		uint32_t GetMipWidth(uint32_t mip) const { return std::max(m_Desc.Width >> mip, 1u); }
		uint32_t GetMipHeight(uint32_t mip) const { return std::max(m_Desc.Height >> mip, 1u); }
		uint32_t GetMipDepth(uint32_t mip) const { return m_Desc.Dimension == TextureDimension::Texture3D ? std::max(m_Desc.Depth >> mip, 1u) : 1u; }

	private:
		using ViewKey = std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, bool>;
		TextureDesc m_Desc;
		wgpu::Texture m_Texture;
		GpuMemoryEntry m_Memory;
		wgpu::TextureUsage m_Usage = wgpu::TextureUsage::None;
		std::map<ViewKey, wgpu::TextureView> m_Views;
	};

	// Its mips and slices one after another in a CpuAccess buffer, each row at a multiple of 256 bytes
	class WebGPUStagingTexture final : public StagingTexture
	{
	public:
		explicit WebGPUStagingTexture(const TextureDesc& desc) : m_Desc(desc) {}
		bool Create(WebGPUDevice& device, CpuAccess cpuAccess);

		const TextureDesc& GetDesc() const override { return m_Desc; }
		WebGPUBuffer* GetBuffer() const { return static_cast<WebGPUBuffer*>(m_Buffer.Get()); }
		struct Place
		{
			uint64_t Offset = 0;
			uint32_t RowPitch = 0;
			uint32_t Rows = 0;    // rows of blocks in a depth slice
		};
		bool Locate(uint32_t mip, uint32_t slice, Place& place) const;

	private:
		TextureDesc m_Desc;
		BufferHandle m_Buffer;
		std::vector<Place> m_Places;
	};

	class WebGPUSampler final : public Sampler
	{
	public:
		explicit WebGPUSampler(const SamplerDesc& desc) : m_Desc(desc) {}
		bool Create(WebGPUDevice& device);
		const SamplerDesc& GetDesc() const override { return m_Desc; }
		const wgpu::Sampler& Get() const { return m_Sampler; }

	private:
		SamplerDesc m_Desc;
		wgpu::Sampler m_Sampler;
	};

	class WebGPUEventQuery final : public EventQuery
	{
	public:
		std::shared_ptr<bool> Done;    // (null: not set)
		wgpu::Future Future = {};
		uint64_t Submission = 0;       // the last one before it
	};

	// WebGPU writes timestamps at the beginning and end of passes only: two empty compute passes around the work
	class WebGPUTimerQuery final : public TimerQuery
	{
	public:
		wgpu::QuerySet Queries;
		BufferHandle Result;          // two timestamps in nanoseconds
		bool Begun = false;
		bool Ended = false;
	};
}
