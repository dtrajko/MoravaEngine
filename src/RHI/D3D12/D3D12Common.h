#pragma once

#include "RHI/RHIDevice.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <map>
#include <mutex>
#include <string>
#include <vector>


/**
 * What the DirectX 12 backend's files share: formats, states, and descriptors.
 */
namespace RHI::D3D12
{
	using Microsoft::WRL::ComPtr;

	class D3D12Device;
	// The run's device; null after it is destroyed (a resource released later is left to the process's end)
	D3D12Device* GetBackendDevice();
	// Logs once that a part of the backend comes in a later step of the plan
	void NotYet(const char* what, const char* phase);

	std::wstring ToWide(const std::string& text);
	std::string ToUtf8(const wchar_t* text);
	void SetName(ID3D12Object* object, const std::string& name);

	template<typename T>
	constexpr T AlignUp(T value, T alignment) { return (value + alignment - 1) / alignment * alignment; }

	// ---- Formats (D3D12Formats.cpp)

	// DirectX 12 names a texture's format where it is used: a depth texture that shaders read is made typeless, then seen as depth
	// by the depth target and as a color by the shader
	struct FormatMapping
	{
		Format Rhi = Format::UNKNOWN;
		DXGI_FORMAT Resource = DXGI_FORMAT_UNKNOWN; // typeless, where a format has other views
		DXGI_FORMAT Shader = DXGI_FORMAT_UNKNOWN;   // as shaders read it (a depth texture's depth)
		DXGI_FORMAT Target = DXGI_FORMAT_UNKNOWN;   // as a color or depth target; the format itself
	};
	const FormatMapping& ConvertFormat(Format format);
	// What a shader writes (sRGB formats can't be written: their linear twin)
	DXGI_FORMAT GetStorageFormat(Format format);

	D3D12_COMPARISON_FUNC ConvertComparisonFunc(ComparisonFunc func);

	// A texel of the color in the format (at most 16 bytes; 0: a format it doesn't know): for clears of textures that are no target
	uint32_t EncodeTexel(Format format, const Color& color, uint8_t* texel);
	// The same with one integer in every channel
	uint32_t EncodeTexel(Format format, uint32_t value, uint8_t* texel);

	// ---- States

	D3D12_RESOURCE_STATES ConvertState(ResourceStates state);
	bool IsWriteState(D3D12_RESOURCE_STATES state);
	// A subresource a command list hasn't used yet
	constexpr D3D12_RESOURCE_STATES UnknownState = (D3D12_RESOURCE_STATES)-1;

	// ---- Descriptors (D3D12Descriptors.cpp)

	// Ranges of numbers, given out and taken back
	class RangeAllocator
	{
	public:
		static constexpr uint32_t None = ~0u;

		explicit RangeAllocator(uint32_t capacity = 0) { Reset(capacity); }
		void Reset(uint32_t capacity);
		uint32_t Allocate(uint32_t count); // None: no room
		void Free(uint32_t first, uint32_t count);

	private:
		std::mutex m_Mutex;
		std::map<uint32_t, uint32_t> m_Free; // first -> count
	};

	class DescriptorHeap
	{
	public:
		static constexpr uint32_t None = RangeAllocator::None;

		bool Create(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, uint32_t capacity, bool shaderVisible);
		uint32_t Allocate(uint32_t count = 1);   // None: full (logged)
		void Free(uint32_t first, uint32_t count = 1) { m_Ranges.Free(first, count); }

		D3D12_CPU_DESCRIPTOR_HANDLE GetCpu(uint32_t index) const { return { m_Cpu.ptr + (SIZE_T)index * m_Size }; }
		D3D12_GPU_DESCRIPTOR_HANDLE GetGpu(uint32_t index) const { return { m_Gpu.ptr + (UINT64)index * m_Size }; }
		ID3D12DescriptorHeap* Get() const { return m_Heap.Get(); }

	private:
		ComPtr<ID3D12DescriptorHeap> m_Heap;
		D3D12_CPU_DESCRIPTOR_HANDLE m_Cpu = {};
		D3D12_GPU_DESCRIPTOR_HANDLE m_Gpu = {};
		uint32_t m_Size = 0;
		RangeAllocator m_Ranges;
	};

	// The sampler tables of the binding sets. The shaders' heap has room for 2,048 samplers in all, and most sets have the same few:
	// sets with the same samplers share a table
	class SamplerTables
	{
	public:
		bool Create(ID3D12Device* device);
		uint32_t Acquire(ID3D12Device* device, const std::vector<D3D12_SAMPLER_DESC>& samplers); // DescriptorHeap::None: full
		void Release(uint32_t table);
		DescriptorHeap& GetHeap() { return m_Heap; }

	private:
		struct Table
		{
			std::string Key;
			uint32_t Count = 0;
			uint32_t Users = 0;
		};
		DescriptorHeap m_Heap;
		std::mutex m_Mutex;
		std::map<uint32_t, Table> m_Tables; // by the first descriptor
		std::map<std::string, uint32_t> m_ByKey;
	};
}
