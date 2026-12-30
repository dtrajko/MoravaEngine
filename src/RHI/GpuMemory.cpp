#include "RHI/GpuMemory.h"

#include "Core/Log.h"

#include <algorithm>
#include <map>
#include <mutex>


namespace RHI
{
	struct Resident
	{
		std::string Name;
		std::string Kind;
		uint64_t Bytes = 0;
		bool IsTexture = false;
	};

	struct Residents
	{
		std::mutex Mutex; // (textures are made on loading threads too)
		std::map<uint64_t, Resident> List;
		GpuMemoryTotals Totals;
		uint64_t LastNumber = 0;
	};

	// (Never destroyed: some resources live until the process ends)
	static Residents& GetResidents()
	{
		static Residents* s_Residents = new Residents();
		return *s_Residents;
	}

	static uint64_t Add(Resident&& resident)
	{
		Residents& residents = GetResidents();
		std::lock_guard<std::mutex> lock(residents.Mutex);
		(resident.IsTexture ? residents.Totals.Textures : residents.Totals.Buffers) += resident.Bytes;
		residents.List.emplace(++residents.LastNumber, std::move(resident));
		return residents.LastNumber;
	}

	uint64_t GetTextureBytes(const TextureDesc& desc)
	{
		const FormatInfo& info = GetFormatInfo(desc.Format);
		const uint32_t block = std::max<uint32_t>(info.BlockSize, 1u);
		const bool is3D = desc.Dimension == TextureDimension::Texture3D;
		uint64_t bytes = 0;
		for (uint32_t mip = 0; mip < desc.MipLevels; mip++)
		{
			const uint64_t width = std::max(desc.Width >> mip, 1u), height = std::max(desc.Height >> mip, 1u);
			const uint64_t depth = is3D ? std::max(desc.Depth >> mip, 1u) : 1u;
			bytes += (width + block - 1) / block * ((height + block - 1) / block) * depth * info.BytesPerBlock;
		}
		return bytes * (is3D ? 1u : desc.ArraySize) * std::max(desc.SampleCount, 1u);
	}

	void GpuMemoryEntry::Set(const TextureDesc& desc, uint64_t bytes)
	{
		Clear();
		Resident resident;
		resident.Name = desc.DebugName;
		resident.Kind = std::to_string(desc.Width) + " x " + std::to_string(desc.Height) +
			(desc.Dimension == TextureDimension::Texture3D ? " x " + std::to_string(desc.Depth) : desc.ArraySize > 1 ? ", " + std::to_string(desc.ArraySize) + " layers" : std::string()) +
			(desc.MipLevels > 1 ? ", " + std::to_string(desc.MipLevels) + " mips" : std::string()) + ", " + GetFormatInfo(desc.Format).Name;
		resident.Bytes = bytes > 0 ? bytes : GetTextureBytes(desc);
		resident.IsTexture = true;
		m_Number = Add(std::move(resident));
	}

	void GpuMemoryEntry::Set(const BufferDesc& desc, uint64_t bytes)
	{
		Clear();
		if (desc.CpuAccess != CpuAccess::None)
		{
			return;
		}
		Resident resident;
		resident.Name = desc.DebugName;
		resident.Kind = "buffer";
		resident.Bytes = bytes > 0 ? bytes : desc.ByteSize;
		m_Number = Add(std::move(resident));
	}

	void GpuMemoryEntry::Clear()
	{
		if (m_Number == 0)
		{
			return;
		}
		Residents& residents = GetResidents();
		std::lock_guard<std::mutex> lock(residents.Mutex);
		const auto found = residents.List.find(m_Number);
		if (found != residents.List.end())
		{
			(found->second.IsTexture ? residents.Totals.Textures : residents.Totals.Buffers) -= found->second.Bytes;
			residents.List.erase(found);
		}
		m_Number = 0;
	}

	GpuMemoryTotals GetGpuMemoryTotals()
	{
		Residents& residents = GetResidents();
		std::lock_guard<std::mutex> lock(residents.Mutex);
		return residents.Totals;
	}

	std::vector<GpuMemoryUse> GetGpuMemoryUse()
	{
		struct Sum
		{
			GpuMemoryUse Use;
			uint64_t Largest = 0;
		};
		std::map<std::pair<std::string, bool>, Sum> sums;
		{
			Residents& residents = GetResidents();
			std::lock_guard<std::mutex> lock(residents.Mutex);
			for (const auto& [number, resident] : residents.List)
			{
				Sum& sum = sums[{ resident.Name, resident.IsTexture }];
				sum.Use.Name = resident.Name;
				sum.Use.Count++;
				sum.Use.Bytes += resident.Bytes;
				if (resident.Bytes >= sum.Largest)
				{
					sum.Largest = resident.Bytes;
					sum.Use.Kind = resident.Kind;
				}
			}
		}
		std::vector<GpuMemoryUse> uses;
		for (auto& [key, sum] : sums)
		{
			uses.push_back(std::move(sum.Use));
		}
		std::stable_sort(uses.begin(), uses.end(), [](const GpuMemoryUse& a, const GpuMemoryUse& b) { return a.Bytes > b.Bytes; });
		return uses;
	}

	void LogGpuMemory(size_t count)
	{
		constexpr double MB = 1024.0 * 1024.0;
		const GpuMemoryTotals totals = GetGpuMemoryTotals();
		Log::GetLogger()->info("GPU memory: {0:.0f} MB: textures {1:.0f} MB, buffers {2:.0f} MB", totals.GetAll() / MB, totals.Textures / MB, totals.Buffers / MB);
		const std::vector<GpuMemoryUse> uses = GetGpuMemoryUse();
		for (size_t i = 0; i < uses.size() && i < count; i++)
		{
			Log::GetLogger()->info("  {0:.1f} MB  {1}{2} ({3})", uses[i].Bytes / MB, uses[i].Name.empty() ? "(no name)" : uses[i].Name,
				uses[i].Count > 1 ? ", " + std::to_string(uses[i].Count) + " of them" : std::string(), uses[i].Kind);
		}
	}
}
