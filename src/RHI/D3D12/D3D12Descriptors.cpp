#include "RHI/D3D12/D3D12Common.h"

#include "Core/Log.h"

#include <iterator>


namespace RHI::D3D12
{
	bool DescriptorHeap::Create(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, uint32_t capacity, bool shaderVisible)
	{
		D3D12_DESCRIPTOR_HEAP_DESC desc = {};
		desc.Type = type;
		desc.NumDescriptors = capacity;
		desc.Flags = shaderVisible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		const HRESULT result = device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&m_Heap));
		if (FAILED(result))
		{
			Log::GetLogger()->error("RHI DirectX 12: a descriptor heap of {0} not made: 0x{1:08x}", capacity, (uint32_t)result);
			return false;
		}
		m_Cpu = m_Heap->GetCPUDescriptorHandleForHeapStart();
		if (shaderVisible)
		{
			m_Gpu = m_Heap->GetGPUDescriptorHandleForHeapStart();
		}
		m_Size = device->GetDescriptorHandleIncrementSize(type);
		m_Ranges.Reset(capacity);
		return true;
	}

	uint32_t DescriptorHeap::Allocate(uint32_t count)
	{
		const uint32_t first = m_Ranges.Allocate(count);
		if (first == None)
		{
			Log::GetLogger()->error("RHI DirectX 12: a descriptor heap is full ({0} more asked for)", count);
		}
		return first;
	}

	// ---- Ranges

	void RangeAllocator::Reset(uint32_t capacity)
	{
		m_Free.clear();
		if (capacity > 0)
		{
			m_Free[0] = capacity;
		}
	}

	uint32_t RangeAllocator::Allocate(uint32_t count)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		for (auto it = m_Free.begin(); it != m_Free.end(); ++it)
		{
			if (it->second >= count)
			{
				const uint32_t first = it->first, left = it->second - count;
				m_Free.erase(it);
				if (left > 0)
				{
					m_Free[first + count] = left;
				}
				return first;
			}
		}
		return None;
	}

	void RangeAllocator::Free(uint32_t first, uint32_t count)
	{
		if (first == None || count == 0)
		{
			return;
		}
		std::lock_guard<std::mutex> lock(m_Mutex);
		auto it = m_Free.emplace(first, count).first;
		const auto next = std::next(it);
		if (next != m_Free.end() && it->first + it->second == next->first)
		{
			it->second += next->second;
			m_Free.erase(next);
		}
		if (it != m_Free.begin())
		{
			const auto previous = std::prev(it);
			if (previous->first + previous->second == it->first)
			{
				previous->second += it->second;
				m_Free.erase(it);
			}
		}
	}

	// ---- Sampler tables

	bool SamplerTables::Create(ID3D12Device* device)
	{
		return m_Heap.Create(device, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE, true);
	}

	uint32_t SamplerTables::Acquire(ID3D12Device* device, const std::vector<D3D12_SAMPLER_DESC>& samplers)
	{
		const std::string key(reinterpret_cast<const char*>(samplers.data()), samplers.size() * sizeof(D3D12_SAMPLER_DESC));
		std::lock_guard<std::mutex> lock(m_Mutex);
		if (auto known = m_ByKey.find(key); known != m_ByKey.end())
		{
			m_Tables[known->second].Users++;
			return known->second;
		}
		const uint32_t first = m_Heap.Allocate((uint32_t)samplers.size());
		if (first == DescriptorHeap::None)
		{
			return first;
		}
		for (size_t i = 0; i < samplers.size(); i++)
		{
			device->CreateSampler(&samplers[i], m_Heap.GetCpu(first + (uint32_t)i));
		}
		m_Tables[first] = { key, (uint32_t)samplers.size(), 1 };
		m_ByKey[key] = first;
		return first;
	}

	void SamplerTables::Release(uint32_t table)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		const auto it = m_Tables.find(table);
		if (it != m_Tables.end() && --it->second.Users == 0)
		{
			m_Heap.Free(table, it->second.Count);
			m_ByKey.erase(it->second.Key);
			m_Tables.erase(it);
		}
	}
}
