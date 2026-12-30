#pragma once

#include "RHI/RHIResources.h"

#include <cstdint>
#include <string>
#include <vector>


/**
 * What is in the GPU's memory (docs/rendering/RHI_Plan.html, G2.3): every texture and buffer a backend makes has an Entry, for as
 * long as it lives. Totals and a list by name: for the log (--gpu-memory) and the Renderer Stats panel. Not in it: the window's
 * back buffers, and what the driver keeps for itself (pipelines, its own copies).
 */
namespace RHI
{
	// The bytes of all of a texture's mips and layers, without the GPU's own padding
	uint64_t GetTextureBytes(const TextureDesc& desc);

	class GpuMemoryEntry
	{
	public:
		GpuMemoryEntry() = default;
		~GpuMemoryEntry() { Clear(); }
		GpuMemoryEntry(const GpuMemoryEntry&) = delete;
		GpuMemoryEntry& operator=(const GpuMemoryEntry&) = delete;

		// bytes: what the backend allocated (0: not known, the description's)
		void Set(const TextureDesc& desc, uint64_t bytes = 0);
		void Set(const BufferDesc& desc, uint64_t bytes = 0); // (nothing for a buffer in the CPU's memory)
		void Clear();

	private:
		uint64_t m_Number = 0;
	};

	struct GpuMemoryUse
	{
		std::string Name;   // the resource's debug name
		std::string Kind;   // "2048 x 2048, 12 mips, BC7_UNORM" or "buffer" (several of one name: the largest one's)
		uint32_t Count = 0;
		uint64_t Bytes = 0;
	};

	struct GpuMemoryTotals
	{
		uint64_t Textures = 0;
		uint64_t Buffers = 0;
		uint64_t GetAll() const { return Textures + Buffers; }
	};

	GpuMemoryTotals GetGpuMemoryTotals();
	// Resources of the same name together, the largest first
	std::vector<GpuMemoryUse> GetGpuMemoryUse();
	// The totals and the largest ones, into the log
	void LogGpuMemory(size_t count);
}
