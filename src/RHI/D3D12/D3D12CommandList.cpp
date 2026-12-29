#include "RHI/D3D12/D3D12CommandList.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>


namespace RHI::D3D12
{
	static ID3D12Resource* GetNative(Buffer* buffer) { return static_cast<D3D12Buffer*>(buffer)->Get(); }

	static D3D12_TEXTURE_COPY_LOCATION GetPlace(const D3D12Texture* texture, uint32_t subresource)
	{
		D3D12_TEXTURE_COPY_LOCATION place = {};
		place.pResource = texture->Get();
		place.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		place.SubresourceIndex = subresource;
		return place;
	}

	static D3D12_TEXTURE_COPY_LOCATION GetPlace(ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint)
	{
		D3D12_TEXTURE_COPY_LOCATION place = {};
		place.pResource = buffer;
		place.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		place.PlacedFootprint = footprint;
		return place;
	}

	// ---- Recording

	D3D12CommandList::~D3D12CommandList()
	{
		if (!GetBackendDevice())
		{
			return; // (after DestroyDevice: left to the process's end)
		}
		if (m_Open)
		{
			Close();
		}
		if (HasWork())
		{
			m_Device.Execute(*this); // closed and never executed: it runs now
		}
	}

	void D3D12CommandList::Open()
	{
		if (m_Open)
		{
			Close();
		}
		if (HasWork())
		{
			m_Device.Execute(*this); // opened again without being executed: its last recording runs now
		}
		m_Textures.clear();
		m_Buffers.clear();
		m_Barriers.clear();
		m_AccelStructs.clear();
		m_AccelStructBarrier = false;
		m_ScratchUsed = 0;
		m_Resolves.clear();
		m_InRenderPass = false;
		ClearState();
		m_Open = true;
	}

	void D3D12CommandList::Close()
	{
		if (!m_Open)
		{
			return;
		}
		if (m_InRenderPass)
		{
			Log::GetLogger()->error("RHI DirectX 12: command list '{0}' closed inside a render pass", m_Params.DebugName);
			EndRenderPass();
		}
		// The textures back to their initial states, for whatever uses them after this list (the buffers go to COMMON by themselves)
		std::vector<D3D12Texture*> back;
		for (const auto& [texture, tracked] : m_Textures)
		{
			if (texture->GetDesc().KeepInitialState && texture->GetDesc().InitialState != ResourceStates::Unknown)
			{
				back.push_back(texture);
			}
		}
		for (D3D12Texture* texture : back)
		{
			RequireTextureState(texture, AllSubresources, texture->GetDesc().InitialState);
		}
		// The acceleration structures readable, as the next list expects them
		for (const auto& [as, isWritten] : m_AccelStructs)
		{
			RequireAccelStructState(as, ResourceStates::AccelStructRead);
		}
		CommitBarriers();
		for (const QueryState* timer : m_Timers)
		{
			const QueryPool& pool = m_Device.GetTimers();
			List()->ResolveQueryData(pool.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timer->First, 2, pool.GetResults()->Get(), pool.GetResultOffset(timer->First));
		}
		for (const QueryState* statistics : m_Statistics)
		{
			const QueryPool& pool = m_Device.GetStatistics();
			List()->ResolveQueryData(pool.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, statistics->First, 1, pool.GetResults()->Get(), pool.GetResultOffset(statistics->First));
		}
		ClearState();
		m_Open = false;
	}

	ID3D12GraphicsCommandList4* D3D12CommandList::List()
	{
		if (!m_Recording)
		{
			m_Recording = m_Device.AcquireRecording();
			if (m_Device.HasDebugLayer())
			{
				SetName(m_Recording->List.Get(), m_Params.DebugName.empty() ? "a command list" : m_Params.DebugName); // (its messages name it)
			}
			ID3D12DescriptorHeap* heaps[] = { m_Device.GetShaderHeap().Get(), m_Device.GetSamplerTables().GetHeap().Get() };
			m_Recording->List->SetDescriptorHeaps(2, heaps);
		}
		return m_Recording->List.Get();
	}

	void D3D12CommandList::Keep(Resource* resource)
	{
		if (resource && m_Kept.insert(resource).second)
		{
			m_Held.References.push_back(ResourceHandle(resource));
		}
	}

	void D3D12CommandList::KeepRead(Buffer* buffer)
	{
		if (buffer && m_Kept.insert(buffer).second)
		{
			m_Held.References.push_back(ResourceHandle(buffer));
		}
		if (buffer && buffer->GetDesc().CpuAccess == CpuAccess::Write)
		{
			m_WrittenBuffers.insert(static_cast<D3D12Buffer*>(buffer));
		}
	}

	void D3D12CommandList::KeepSet(D3D12BindingSet* set)
	{
		if (set && m_Kept.insert(set).second)
		{
			m_Held.References.push_back(ResourceHandle(set));
			m_WrittenBuffers.insert(set->GetWrittenBuffers().begin(), set->GetWrittenBuffers().end());
		}
	}

	bool D3D12CommandList::CheckOutsideRenderPass(const char* what)
	{
		if (m_InRenderPass)
		{
			Log::GetLogger()->error("RHI DirectX 12: {0} inside a render pass (command list '{1}')", what, m_Params.DebugName);
			return false;
		}
		return true;
	}

	D3D12CommandList::Upload D3D12CommandList::AllocateUpload(uint64_t size, uint64_t alignment)
	{
		UploadChunk* chunk = m_Held.Chunks.empty() ? nullptr : m_Held.Chunks.back().get();
		uint64_t offset = chunk ? AlignUp(chunk->Used, alignment) : 0;
		if (!chunk || offset + size > chunk->Size)
		{
			UploadChunkPtr next = m_Device.AcquireChunk(size, m_Params.UploadChunkSize);
			if (!next)
			{
				return {};
			}
			chunk = next.get();
			offset = 0;
			m_Held.Chunks.push_back(std::move(next));
		}
		chunk->Used = offset + size;
		return { chunk->Resource.Get(), offset, chunk->Mapped + offset };
	}

	// ---- States and barriers

	D3D12CommandList::TrackedTexture& D3D12CommandList::Track(D3D12Texture* texture)
	{
		TrackedTexture& tracked = m_Textures[texture];
		if (tracked.Current.empty())
		{
			Keep(texture);
			// One that keeps its initial state is in it: the render passes before this in the list may have read it without a word
			// (they take no barriers), so the barrier belongs here, not before the list
			const TextureDesc& desc = texture->GetDesc();
			const ResourceStates named = desc.KeepInitialState ? desc.InitialState : ResourceStates::Unknown;
			const D3D12_RESOURCE_STATES state = named != ResourceStates::Unknown ? ConvertState(named) : UnknownState;
			tracked.First.assign(texture->States.size(), state);
			tracked.Current.assign(texture->States.size(), state);
			tracked.Named.assign(texture->States.size(), named);
		}
		return tracked;
	}

	static D3D12_RESOURCE_BARRIER MakeTransition(ID3D12Resource* resource, uint32_t subresource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
	{
		D3D12_RESOURCE_BARRIER barrier = {};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition = { resource, subresource, before, after };
		return barrier;
	}

	static D3D12_RESOURCE_BARRIER MakeStorageBarrier(ID3D12Resource* resource)
	{
		D3D12_RESOURCE_BARRIER barrier = {};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
		barrier.UAV.pResource = resource;
		return barrier;
	}

	// From one state to the next: nothing for a read the state covers already, a storage barrier between two writes by shaders
	static bool IsCovered(D3D12_RESOURCE_STATES current, D3D12_RESOURCE_STATES next)
	{
		return current == next || (!IsWriteState(current) && !IsWriteState(next) && (current & next) == next);
	}

	void D3D12CommandList::RequireTextureState(Texture* texture, const TextureSubresourceRange& subresources, ResourceStates state)
	{
		if (!texture || state == ResourceStates::Unknown)
		{
			return;
		}
		D3D12Texture* native = static_cast<D3D12Texture*>(texture);
		TrackedTexture& tracked = Track(native);
		const TextureSubresourceRange range = native->Resolve(subresources);
		const D3D12_RESOURCE_STATES next = ConvertState(state);
		const uint32_t planes = native->GetPlanes();
		const size_t firstBarrier = m_Barriers.size();
		uint32_t changed = 0;
		bool isUniform = true, writesAgain = false;
		for (uint32_t slice = range.BaseArraySlice; slice < range.BaseArraySlice + range.NumArraySlices; slice++)
		{
			for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
			{
				const uint32_t index = native->GetSubresource(mip, slice);
				D3D12_RESOURCE_STATES& current = tracked.Current[index];
				if (current == UnknownState)
				{
					tracked.First[index] = current = next; // (the barrier to it goes before this list)
				}
				else if (IsCovered(current, next))
				{
					writesAgain = writesAgain || next == D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
					if (current != next)
					{
						continue; // (the state that covers it stays)
					}
				}
				else
				{
					for (uint32_t plane = 0; plane < planes; plane++)
					{
						m_Barriers.push_back(MakeTransition(native->Get(), native->GetSubresource(mip, slice, plane), current, next));
					}
					isUniform = isUniform && m_Barriers[firstBarrier].Transition.StateBefore == current;
					changed++;
					current = next;
				}
				tracked.Named[index] = state;
			}
		}
		// All of the texture at once: one barrier
		if (isUniform && changed == tracked.Current.size() && m_Barriers.size() - firstBarrier > 1)
		{
			m_Barriers.resize(firstBarrier + 1);
			m_Barriers[firstBarrier].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		}
		if (writesAgain)
		{
			m_Barriers.push_back(MakeStorageBarrier(native->Get()));
		}
	}

	void D3D12CommandList::RequireBufferState(Buffer* buffer, ResourceStates state)
	{
		if (!buffer)
		{
			return;
		}
		D3D12Buffer* native = static_cast<D3D12Buffer*>(buffer);
		Keep(native);
		if (!native->HasStates())
		{
			if (native->GetDesc().CpuAccess == CpuAccess::Write)
			{
				m_WrittenBuffers.insert(native);
			}
			return;
		}
		TrackedBuffer& tracked = m_Buffers[native];
		tracked.Named = state;
		if (state == ResourceStates::Unknown)
		{
			return;
		}
		const D3D12_RESOURCE_STATES next = ConvertState(state);
		if (!IsCovered(tracked.Current, next))
		{
			m_Barriers.push_back(MakeTransition(native->Get(), 0, tracked.Current, next));
			tracked.Current = next;
		}
		else if (next == D3D12_RESOURCE_STATE_UNORDERED_ACCESS)
		{
			m_Barriers.push_back(MakeStorageBarrier(native->Get()));
		}
	}

	void D3D12CommandList::BeginTrackingTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates stateBits)
	{
		// The state it is in as this list begins with it: whoever says so may read it in a render pass before the list changes it.
		// (After its first use here the list knows better, and only the RHI's name for the state is noted)
		if (texture)
		{
			D3D12Texture* native = static_cast<D3D12Texture*>(texture);
			TrackedTexture& tracked = Track(native);
			const TextureSubresourceRange range = native->Resolve(subresources);
			for (uint32_t slice = range.BaseArraySlice; slice < range.BaseArraySlice + range.NumArraySlices; slice++)
			{
				for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
				{
					const uint32_t index = native->GetSubresource(mip, slice);
					if (tracked.Current[index] == UnknownState && stateBits != ResourceStates::Unknown)
					{
						tracked.First[index] = tracked.Current[index] = ConvertState(stateBits);
					}
					tracked.Named[index] = stateBits;
				}
			}
		}
	}

	void D3D12CommandList::BeginTrackingBufferState(Buffer* buffer, ResourceStates stateBits)
	{
		if (buffer && static_cast<D3D12Buffer*>(buffer)->HasStates())
		{
			Keep(buffer);
			m_Buffers[static_cast<D3D12Buffer*>(buffer)].Named = stateBits;
		}
	}

	void D3D12CommandList::SetTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates stateBits)
	{
		if (CheckOutsideRenderPass("SetTextureState"))
		{
			RequireTextureState(texture, subresources, stateBits);
		}
	}

	void D3D12CommandList::SetBufferState(Buffer* buffer, ResourceStates stateBits)
	{
		if (CheckOutsideRenderPass("SetBufferState"))
		{
			RequireBufferState(buffer, stateBits);
		}
	}

	void D3D12CommandList::SetResourceStatesForBindingSet(BindingSet* bindingSet)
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

	void D3D12CommandList::CommitBarriers()
	{
		if ((!m_Barriers.empty() || m_AccelStructBarrier) && CheckOutsideRenderPass("CommitBarriers"))
		{
			if (m_AccelStructBarrier)
			{
				m_Barriers.push_back(MakeStorageBarrier(nullptr)); // (null: of whatever was written as storage)
				m_AccelStructBarrier = false;
			}
			List()->ResourceBarrier((UINT)m_Barriers.size(), m_Barriers.data());
			m_Barriers.clear();
		}
	}

	ResourceStates D3D12CommandList::GetTextureSubresourceState(Texture* texture, uint32_t arraySlice, uint32_t mipLevel)
	{
		D3D12Texture* native = static_cast<D3D12Texture*>(texture);
		const auto tracked = m_Textures.find(native);
		const bool isThere = tracked != m_Textures.end() && mipLevel < native->GetDesc().MipLevels && arraySlice < native->GetSlices();
		return isThere ? tracked->second.Named[native->GetSubresource(mipLevel, arraySlice)] : ResourceStates::Unknown;
	}

	ResourceStates D3D12CommandList::GetBufferState(Buffer* buffer)
	{
		const auto tracked = m_Buffers.find(static_cast<D3D12Buffer*>(buffer));
		return tracked != m_Buffers.end() ? tracked->second.Named : ResourceStates::Unknown;
	}

	// ---- Buffers

	void D3D12CommandList::WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes)
	{
		if (!buffer || !data || byteSize == 0)
		{
			return;
		}
		D3D12Buffer* native = static_cast<D3D12Buffer*>(buffer);
		if (destOffsetBytes + byteSize > buffer->GetDesc().ByteSize)
		{
			Log::GetLogger()->error("RHI DirectX 12: WriteBuffer past the end of '{0}' ({1} + {2} > {3} bytes)", buffer->GetDesc().DebugName, destOffsetBytes, byteSize,
				buffer->GetDesc().ByteSize);
			return;
		}
		if (buffer->GetDesc().CpuAccess == CpuAccess::Write)
		{
			Keep(buffer);
			m_Writes.push_back({ native, destOffsetBytes, m_WrittenBytes.size(), byteSize });
			m_WrittenBytes.insert(m_WrittenBytes.end(), static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + byteSize);
			return;
		}
		if (!CheckOutsideRenderPass("WriteBuffer"))
		{
			return;
		}
		const Upload upload = AllocateUpload(byteSize, 16);
		if (upload.Resource)
		{
			std::memcpy(upload.Mapped, data, byteSize);
			RequireBufferState(buffer, ResourceStates::CopyDest);
			CommitBarriers();
			List()->CopyBufferRegion(native->Get(), destOffsetBytes, upload.Resource, upload.Offset, byteSize);
		}
	}

	bool D3D12CommandList::MakeClearViews(ID3D12Resource* resource, const D3D12_UNORDERED_ACCESS_VIEW_DESC& view, D3D12_GPU_DESCRIPTOR_HANDLE& shaders, D3D12_CPU_DESCRIPTOR_HANDLE& cpu)
	{
		const uint32_t shaderView = m_Device.GetShaderHeap().Allocate(), cpuView = m_Device.GetViewHeap().Allocate();
		if (shaderView != DescriptorHeap::None)
		{
			m_Held.ShaderDescriptors.push_back(shaderView);
		}
		if (cpuView != DescriptorHeap::None)
		{
			m_Held.ViewDescriptors.push_back(cpuView);
		}
		if (shaderView == DescriptorHeap::None || cpuView == DescriptorHeap::None)
		{
			return false;
		}
		m_Device.GetDevice()->CreateUnorderedAccessView(resource, nullptr, &view, m_Device.GetShaderHeap().GetCpu(shaderView));
		m_Device.GetDevice()->CreateUnorderedAccessView(resource, nullptr, &view, m_Device.GetViewHeap().GetCpu(cpuView));
		shaders = m_Device.GetShaderHeap().GetGpu(shaderView);
		cpu = m_Device.GetViewHeap().GetCpu(cpuView);
		return true;
	}

	void D3D12CommandList::ClearBufferUInt(Buffer* buffer, uint32_t clearValue, BufferRange range)
	{
		if (!buffer || !CheckOutsideRenderPass("ClearBufferUInt"))
		{
			return;
		}
		D3D12Buffer* native = static_cast<D3D12Buffer*>(buffer);
		const uint64_t end = buffer->GetDesc().ByteSize;
		const uint64_t size = range.ByteSize > 0 ? range.ByteSize : end - std::min(range.ByteOffset, end);
		if (range.ByteOffset + size > end || range.ByteOffset % 4 != 0 || buffer->GetDesc().CpuAccess == CpuAccess::Write)
		{
			Log::GetLogger()->error("RHI DirectX 12: ClearBufferUInt of '{0}' (bytes {1} to {2} of {3}) can't be done", buffer->GetDesc().DebugName, range.ByteOffset,
				range.ByteOffset + size, end);
			return;
		}
		if (native->IsStorage())
		{
			D3D12_UNORDERED_ACCESS_VIEW_DESC view = {};
			view.Format = DXGI_FORMAT_R32_TYPELESS;
			view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
			view.Buffer.NumElements = (UINT)(native->GetSize() / 4);
			view.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
			D3D12_GPU_DESCRIPTOR_HANDLE shaders = {};
			D3D12_CPU_DESCRIPTOR_HANDLE cpu = {};
			if (MakeClearViews(native->Get(), view, shaders, cpu))
			{
				RequireBufferState(buffer, ResourceStates::Storage);
				CommitBarriers();
				const UINT values[4] = { clearValue, clearValue, clearValue, clearValue };
				const D3D12_RECT elements = { (LONG)(range.ByteOffset / 4), 0, (LONG)((range.ByteOffset + size) / 4), 1 };
				List()->ClearUnorderedAccessViewUint(shaders, cpu, native->Get(), values, 1, &elements);
			}
			return;
		}
		// Not written by shaders: a piece of the value, copied over and over
		const uint64_t piece = std::min<uint64_t>(size, 64 * 1024);
		const Upload upload = AllocateUpload(piece, 16);
		if (upload.Resource)
		{
			std::fill_n(reinterpret_cast<uint32_t*>(upload.Mapped), piece / 4, clearValue);
			RequireBufferState(buffer, ResourceStates::CopyDest);
			CommitBarriers();
			for (uint64_t done = 0; done < size; done += piece)
			{
				List()->CopyBufferRegion(native->Get(), range.ByteOffset + done, upload.Resource, upload.Offset, std::min(piece, size - done));
			}
		}
	}

	void D3D12CommandList::CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes)
	{
		if (!dest || !src || dataSizeBytes == 0 || !CheckOutsideRenderPass("CopyBuffer"))
		{
			return;
		}
		RequireBufferState(src, ResourceStates::CopySource);
		RequireBufferState(dest, ResourceStates::CopyDest);
		CommitBarriers();
		List()->CopyBufferRegion(GetNative(dest), destOffsetBytes, GetNative(src), srcOffsetBytes, dataSizeBytes);
	}

	// ---- Clears of textures

	void D3D12CommandList::FillLevels(D3D12Texture* texture, const TextureSubresourceRange& range, const uint8_t* texel, uint32_t texelSize)
	{
		RequireTextureState(texture, range, ResourceStates::CopyDest);
		CommitBarriers();
		const D3D12_RESOURCE_DESC desc = texture->Get()->GetDesc();
		for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
		{
			D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
			UINT64 size = 0;
			m_Device.GetDevice()->GetCopyableFootprints(&desc, mip, 1, 0, &footprint, nullptr, nullptr, &size);
			const Upload upload = AllocateUpload(size, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
			if (!upload.Resource)
			{
				return;
			}
			for (uint64_t row = 0; row < (uint64_t)footprint.Footprint.Height * footprint.Footprint.Depth; row++)
			{
				uint8_t* place = upload.Mapped + row * footprint.Footprint.RowPitch;
				for (uint32_t x = 0; x < footprint.Footprint.Width; x++)
				{
					std::memcpy(place + (size_t)x * texelSize, texel, texelSize);
				}
			}
			footprint.Offset = upload.Offset;
			const D3D12_TEXTURE_COPY_LOCATION source = GetPlace(upload.Resource, footprint);
			for (uint32_t slice = range.BaseArraySlice; slice < range.BaseArraySlice + range.NumArraySlices; slice++)
			{
				const D3D12_TEXTURE_COPY_LOCATION place = GetPlace(texture, texture->GetSubresource(mip, slice));
				List()->CopyTextureRegion(&place, 0, 0, 0, &source, nullptr);
			}
		}
	}

	void D3D12CommandList::ClearTextureFloat(Texture* texture, TextureSubresourceRange subresources, const Color& clearColor)
	{
		if (!texture || !CheckOutsideRenderPass("ClearTextureFloat"))
		{
			return;
		}
		D3D12Texture* native = static_cast<D3D12Texture*>(texture);
		const TextureSubresourceRange range = native->Resolve(subresources);
		const float values[4] = { clearColor.R, clearColor.G, clearColor.B, clearColor.A };
		if (native->IsTarget())
		{
			RequireTextureState(texture, range, ResourceStates::RenderTarget);
			CommitBarriers();
			for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
			{
				List()->ClearRenderTargetView(native->GetTarget(Format::UNKNOWN, TextureSubresourceRange(mip, 1, range.BaseArraySlice, range.NumArraySlices)), values, 0, nullptr);
			}
			return;
		}
		if (texture->GetDesc().IsStorage && !GetFormatInfo(texture->GetDesc().Format).IsSRGB)
		{
			RequireTextureState(texture, range, ResourceStates::Storage);
			CommitBarriers();
			for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
			{
				D3D12_GPU_DESCRIPTOR_HANDLE shaders = {};
				D3D12_CPU_DESCRIPTOR_HANDLE cpu = {};
				const TextureSubresourceRange level(mip, 1, range.BaseArraySlice, range.NumArraySlices);
				if (MakeClearViews(native->Get(), native->GetStorageView(range.NumArraySlices > 1 ? TextureDimension::Texture2DArray : TextureDimension::Unknown, Format::UNKNOWN, level), shaders, cpu))
				{
					List()->ClearUnorderedAccessViewFloat(shaders, cpu, native->Get(), values, 0, nullptr);
				}
			}
			return;
		}
		uint8_t texel[16] = {};
		const uint32_t size = EncodeTexel(texture->GetDesc().Format, clearColor, texel);
		if (size == 0)
		{
			Log::GetLogger()->error("RHI DirectX 12: ClearTextureFloat of '{0}' ({1}) can't be done", texture->GetDesc().DebugName, GetFormatInfo(texture->GetDesc().Format).Name);
			return;
		}
		FillLevels(native, range, texel, size);
	}

	void D3D12CommandList::ClearTextureUInt(Texture* texture, TextureSubresourceRange subresources, uint32_t clearColor)
	{
		if (!texture || !CheckOutsideRenderPass("ClearTextureUInt"))
		{
			return;
		}
		D3D12Texture* native = static_cast<D3D12Texture*>(texture);
		const TextureSubresourceRange range = native->Resolve(subresources);
		if (texture->GetDesc().IsStorage)
		{
			RequireTextureState(texture, range, ResourceStates::Storage);
			CommitBarriers();
			const UINT values[4] = { clearColor, clearColor, clearColor, clearColor };
			for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
			{
				D3D12_GPU_DESCRIPTOR_HANDLE shaders = {};
				D3D12_CPU_DESCRIPTOR_HANDLE cpu = {};
				const TextureSubresourceRange level(mip, 1, range.BaseArraySlice, range.NumArraySlices);
				if (MakeClearViews(native->Get(), native->GetStorageView(range.NumArraySlices > 1 ? TextureDimension::Texture2DArray : TextureDimension::Unknown, Format::UNKNOWN, level), shaders, cpu))
				{
					List()->ClearUnorderedAccessViewUint(shaders, cpu, native->Get(), values, 0, nullptr);
				}
			}
			return;
		}
		uint8_t texel[16] = {};
		const uint32_t size = EncodeTexel(texture->GetDesc().Format, clearColor, texel);
		if (size == 0)
		{
			Log::GetLogger()->error("RHI DirectX 12: ClearTextureUInt of '{0}' ({1}): only for integer formats", texture->GetDesc().DebugName, GetFormatInfo(texture->GetDesc().Format).Name);
			return;
		}
		FillLevels(native, range, texel, size);
	}

	void D3D12CommandList::ClearDepthStencilTexture(Texture* texture, TextureSubresourceRange subresources, bool clearDepth, float depth, bool clearStencil, uint8_t stencil)
	{
		if (!texture || !CheckOutsideRenderPass("ClearDepthStencilTexture"))
		{
			return;
		}
		const FormatInfo& info = GetFormatInfo(texture->GetDesc().Format);
		const UINT flags = (clearDepth && info.HasDepth ? D3D12_CLEAR_FLAG_DEPTH : 0) | (clearStencil && info.HasStencil ? D3D12_CLEAR_FLAG_STENCIL : 0);
		if (flags == 0)
		{
			return;
		}
		if (!texture->GetDesc().IsRenderTarget)
		{
			Log::GetLogger()->error("RHI DirectX 12: ClearDepthStencilTexture of '{0}', which is no depth target", texture->GetDesc().DebugName);
			return;
		}
		D3D12Texture* native = static_cast<D3D12Texture*>(texture);
		const TextureSubresourceRange range = native->Resolve(subresources);
		RequireTextureState(texture, range, ResourceStates::DepthWrite);
		CommitBarriers();
		for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
		{
			List()->ClearDepthStencilView(native->GetDepthTarget(TextureSubresourceRange(mip, 1, range.BaseArraySlice, range.NumArraySlices), false), (D3D12_CLEAR_FLAGS)flags, depth,
				stencil, 0, nullptr);
		}
	}

	// ---- Copies of textures

	static D3D12_BOX GetBox(const D3D12Texture* texture, const TextureRegion& region)
	{
		D3D12_BOX box = {};
		box.left = region.X;
		box.top = region.Y;
		box.front = region.Z;
		box.right = region.Width == ~0u ? texture->GetMipWidth(region.MipLevel) : region.X + region.Width;
		box.bottom = region.Height == ~0u ? texture->GetMipHeight(region.MipLevel) : region.Y + region.Height;
		box.back = region.Depth == ~0u ? texture->GetMipDepth(region.MipLevel) : region.Z + region.Depth;
		// (Compressed: whole blocks, past the edge of a level that isn't a multiple of one)
		const uint32_t block = std::max<uint32_t>(GetFormatInfo(texture->GetDesc().Format).BlockSize, 1u);
		box.right = AlignUp(box.right, block);
		box.bottom = AlignUp(box.bottom, block);
		return box;
	}

	static bool IsWholeLevel(const D3D12Texture* texture, const TextureRegion& region)
	{
		return region.X == 0 && region.Y == 0 && region.Z == 0 && (region.Width == ~0u || region.Width == texture->GetMipWidth(region.MipLevel)) &&
			(region.Height == ~0u || region.Height == texture->GetMipHeight(region.MipLevel)) && (region.Depth == ~0u || region.Depth == texture->GetMipDepth(region.MipLevel));
	}

	void D3D12CommandList::CopyTexture(Texture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion)
	{
		if (!dest || !src || !CheckOutsideRenderPass("CopyTexture"))
		{
			return;
		}
		const D3D12Texture* from = static_cast<D3D12Texture*>(src);
		const D3D12Texture* to = static_cast<D3D12Texture*>(dest);
		RequireTextureState(src, TextureSubresourceRange(srcRegion.MipLevel, 1, srcRegion.ArraySlice, 1), ResourceStates::CopySource);
		RequireTextureState(dest, TextureSubresourceRange(destRegion.MipLevel, 1, destRegion.ArraySlice, 1), ResourceStates::CopyDest);
		CommitBarriers();
		const D3D12_BOX box = GetBox(from, srcRegion);
		const bool isWhole = IsWholeLevel(from, srcRegion); // (depth has to be copied whole)
		for (uint32_t plane = 0; plane < std::min(from->GetPlanes(), to->GetPlanes()); plane++)
		{
			const D3D12_TEXTURE_COPY_LOCATION source = GetPlace(from, from->GetSubresource(srcRegion.MipLevel, srcRegion.ArraySlice, plane));
			const D3D12_TEXTURE_COPY_LOCATION place = GetPlace(to, to->GetSubresource(destRegion.MipLevel, destRegion.ArraySlice, plane));
			List()->CopyTextureRegion(&place, destRegion.X, destRegion.Y, destRegion.Z, &source, isWhole ? nullptr : &box);
		}
	}

	void D3D12CommandList::CopyTexture(StagingTexture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion)
	{
		CopyStaging(static_cast<D3D12StagingTexture*>(dest), destRegion, src, srcRegion, false);
	}

	void D3D12CommandList::CopyTexture(Texture* dest, const TextureRegion& destRegion, StagingTexture* src, const TextureRegion& srcRegion)
	{
		CopyStaging(static_cast<D3D12StagingTexture*>(src), srcRegion, dest, destRegion, true);
	}

	void D3D12CommandList::CopyStaging(D3D12StagingTexture* staging, const TextureRegion& stagingRegion, Texture* texture, const TextureRegion& textureRegion, bool toTexture)
	{
		if (!staging || !texture || !CheckOutsideRenderPass("CopyTexture (staging)"))
		{
			return;
		}
		const D3D12_PLACED_SUBRESOURCE_FOOTPRINT* footprint = staging->GetPlace(stagingRegion.MipLevel, stagingRegion.ArraySlice);
		if (!footprint)
		{
			Log::GetLogger()->error("RHI DirectX 12: CopyTexture outside staging texture '{0}'", staging->GetDesc().DebugName);
			return;
		}
		Keep(staging);
		const D3D12Texture* native = static_cast<D3D12Texture*>(texture);
		RequireBufferState(staging->GetBuffer(), toTexture ? ResourceStates::CopySource : ResourceStates::CopyDest);
		RequireTextureState(texture, TextureSubresourceRange(textureRegion.MipLevel, 1, textureRegion.ArraySlice, 1), toTexture ? ResourceStates::CopyDest : ResourceStates::CopySource);
		CommitBarriers();
		const D3D12_TEXTURE_COPY_LOCATION inBuffer = GetPlace(staging->GetBuffer()->Get(), *footprint);
		const D3D12_TEXTURE_COPY_LOCATION inTexture = GetPlace(native, native->GetSubresource(textureRegion.MipLevel, textureRegion.ArraySlice));
		D3D12_BOX box = GetBox(native, textureRegion);
		if (toTexture)
		{
			// (The texture's region says how much, the staging texture's where it is)
			box = { stagingRegion.X, stagingRegion.Y, stagingRegion.Z, stagingRegion.X + box.right - box.left, stagingRegion.Y + box.bottom - box.top,
				stagingRegion.Z + box.back - box.front };
			List()->CopyTextureRegion(&inTexture, textureRegion.X, textureRegion.Y, textureRegion.Z, &inBuffer, &box);
		}
		else
		{
			List()->CopyTextureRegion(&inBuffer, stagingRegion.X, stagingRegion.Y, stagingRegion.Z, &inTexture, IsWholeLevel(native, textureRegion) ? nullptr : &box);
		}
	}

	void D3D12CommandList::WriteTexture(Texture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch)
	{
		if (!dest || !data || !CheckOutsideRenderPass("WriteTexture"))
		{
			return;
		}
		D3D12Texture* native = static_cast<D3D12Texture*>(dest);
		const FormatInfo& info = GetFormatInfo(dest->GetDesc().Format);
		if (mipLevel >= dest->GetDesc().MipLevels || arraySlice >= native->GetSlices() || info.HasDepth || info.HasStencil)
		{
			Log::GetLogger()->error("RHI DirectX 12: WriteTexture into '{0}' (mip level {1}, array slice {2}) can't be done", dest->GetDesc().DebugName, mipLevel, arraySlice);
			return;
		}
		const D3D12_RESOURCE_DESC desc = native->Get()->GetDesc();
		const uint32_t subresource = native->GetSubresource(mipLevel, arraySlice);
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
		UINT rows = 0;
		UINT64 rowBytes = 0, size = 0;
		m_Device.GetDevice()->GetCopyableFootprints(&desc, subresource, 1, 0, &footprint, &rows, &rowBytes, &size);
		const Upload upload = AllocateUpload(size, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
		if (!upload.Resource)
		{
			return;
		}
		for (uint32_t z = 0; z < footprint.Footprint.Depth; z++)
		{
			for (uint32_t row = 0; row < rows; row++)
			{
				std::memcpy(upload.Mapped + ((uint64_t)z * rows + row) * footprint.Footprint.RowPitch, static_cast<const uint8_t*>(data) + z * depthPitch + row * rowPitch, (size_t)rowBytes);
			}
		}
		footprint.Offset = upload.Offset;
		RequireTextureState(dest, TextureSubresourceRange(mipLevel, 1, arraySlice, 1), ResourceStates::CopyDest);
		CommitBarriers();
		const D3D12_TEXTURE_COPY_LOCATION source = GetPlace(upload.Resource, footprint), place = GetPlace(native, subresource);
		List()->CopyTextureRegion(&place, 0, 0, 0, &source, nullptr);
	}

	void D3D12CommandList::ResolveTexture(Texture* dest, const TextureSubresourceRange& destSubresources, Texture* src, const TextureSubresourceRange& srcSubresources)
	{
		if (!dest || !src || !CheckOutsideRenderPass("ResolveTexture"))
		{
			return;
		}
		const D3D12Texture* from = static_cast<D3D12Texture*>(src);
		const D3D12Texture* to = static_cast<D3D12Texture*>(dest);
		const TextureSubresourceRange srcRange = from->Resolve(srcSubresources), destRange = to->Resolve(destSubresources);
		RequireTextureState(src, srcRange, ResourceStates::ResolveSource);
		RequireTextureState(dest, destRange, ResourceStates::ResolveDest);
		CommitBarriers();
		for (uint32_t mip = 0; mip < std::min(srcRange.NumMipLevels, destRange.NumMipLevels); mip++)
		{
			for (uint32_t slice = 0; slice < std::min(srcRange.NumArraySlices, destRange.NumArraySlices); slice++)
			{
				List()->ResolveSubresource(to->Get(), to->GetSubresource(destRange.BaseMipLevel + mip, destRange.BaseArraySlice + slice), from->Get(),
					from->GetSubresource(srcRange.BaseMipLevel + mip, srcRange.BaseArraySlice + slice), ConvertFormat(src->GetDesc().Format).Shader);
			}
		}
	}

	// DirectX 12 has no filtered copy (Vulkan's blit): each level is drawn from the one before it
	void D3D12CommandList::GenerateMips(Texture* texture)
	{
		if (!texture || !CheckOutsideRenderPass("GenerateMips"))
		{
			return;
		}
		D3D12Texture* native = static_cast<D3D12Texture*>(texture);
		const TextureDesc& desc = texture->GetDesc();
		if (desc.MipLevels < 2)
		{
			return;
		}
		ID3D12PipelineState* pipeline = native->IsTarget() && desc.Dimension != TextureDimension::Texture3D ? m_Device.GetMipPipeline(ConvertFormat(desc.Format).Target) : nullptr;
		if (!pipeline)
		{
			Log::GetLogger()->error("RHI DirectX 12: GenerateMips of '{0}' ({1}): only for uncompressed color textures", desc.DebugName, GetFormatInfo(desc.Format).Name);
			return;
		}
		ClearState();
		ID3D12GraphicsCommandList4* list = List();
		list->SetGraphicsRootSignature(m_Device.GetMipRootSignature());
		list->SetPipelineState(pipeline);
		list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		for (uint32_t mip = 1; mip < desc.MipLevels; mip++)
		{
			RequireTextureState(texture, TextureSubresourceRange(mip - 1, 1, 0, TextureSubresourceRange::AllArraySlices), ResourceStates::ShaderResource);
			RequireTextureState(texture, TextureSubresourceRange(mip, 1, 0, TextureSubresourceRange::AllArraySlices), ResourceStates::RenderTarget);
			CommitBarriers();
			const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, (float)native->GetMipWidth(mip), (float)native->GetMipHeight(mip), 0.0f, 1.0f };
			const D3D12_RECT scissor = { 0, 0, (LONG)native->GetMipWidth(mip), (LONG)native->GetMipHeight(mip) };
			list->RSSetViewports(1, &viewport);
			list->RSSetScissorRects(1, &scissor);
			for (uint32_t slice = 0; slice < native->GetSlices(); slice++)
			{
				const uint32_t source = m_Device.GetShaderHeap().Allocate();
				if (source == DescriptorHeap::None)
				{
					return;
				}
				m_Held.ShaderDescriptors.push_back(source);
				D3D12_SHADER_RESOURCE_VIEW_DESC view = native->GetShaderView(TextureDimension::Texture2DArray, Format::UNKNOWN, TextureSubresourceRange(mip - 1, 1, slice, 1));
				m_Device.GetDevice()->CreateShaderResourceView(native->Get(), &view, m_Device.GetShaderHeap().GetCpu(source));
				const D3D12_CPU_DESCRIPTOR_HANDLE target = native->GetTarget(Format::UNKNOWN, TextureSubresourceRange(mip, 1, slice, 1));
				list->OMSetRenderTargets(1, &target, FALSE, nullptr);
				list->SetGraphicsRootDescriptorTable(0, m_Device.GetShaderHeap().GetGpu(source));
				list->DrawInstanced(3, 1, 0, 0);
			}
		}
		RequireTextureState(texture, AllSubresources, ResourceStates::ShaderResource);
		CommitBarriers();
	}

	// ---- Render passes

	static D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE ConvertLoadOp(LoadOp op)
	{
		return op == LoadOp::Load ? D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE : op == LoadOp::Clear ? D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_CLEAR :
			D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_DISCARD;
	}

	static D3D12_RENDER_PASS_ENDING_ACCESS_TYPE ConvertStoreOp(StoreOp op)
	{
		return op == StoreOp::Store ? D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_PRESERVE : D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_DISCARD;
	}

	void D3D12CommandList::BeginRenderPass(const RenderPassDesc& desc)
	{
		if (!CheckOutsideRenderPass("BeginRenderPass"))
		{
			return;
		}
		if ((desc.ColorTargets.empty() && !desc.Depth.Attachment.Valid()) || desc.ColorTargets.size() > MaxRenderTargets)
		{
			Log::GetLogger()->error("RHI DirectX 12: render pass '{0}' without targets, or with too many", desc.DebugName);
			return;
		}
		m_Resolves.clear();
		D3D12_RENDER_PASS_RENDER_TARGET_DESC colors[MaxRenderTargets] = {};
		for (size_t i = 0; i < desc.ColorTargets.size(); i++)
		{
			const RenderPassDesc::ColorTarget& target = desc.ColorTargets[i];
			D3D12Texture* texture = static_cast<D3D12Texture*>(target.Attachment.Texture);
			if (!texture || !texture->IsTarget())
			{
				Log::GetLogger()->error("RHI DirectX 12: render pass '{0}': color target {1} has no texture, or one that is no target", desc.DebugName, i);
				return;
			}
			TextureSubresourceRange range = texture->Resolve(target.Attachment.Subresources);
			range.NumMipLevels = 1;
			RequireTextureState(texture, range, ResourceStates::RenderTarget);
			const Format format = target.Attachment.Format == Format::UNKNOWN ? texture->GetDesc().Format : target.Attachment.Format;
			colors[i].cpuDescriptor = texture->GetTarget(format, range);
			colors[i].BeginningAccess.Type = ConvertLoadOp(target.Load);
			if (target.Load == LoadOp::Clear)
			{
				D3D12_CLEAR_VALUE& clear = colors[i].BeginningAccess.Clear.ClearValue;
				clear.Format = ConvertFormat(format).Target;
				clear.Color[0] = target.ClearColor.R;
				clear.Color[1] = target.ClearColor.G;
				clear.Color[2] = target.ClearColor.B;
				clear.Color[3] = target.ClearColor.A;
			}
			colors[i].EndingAccess.Type = ConvertStoreOp(target.Store);
			if (target.Resolve.Valid())
			{
				// (Resolved right after the pass: it has to keep what it drew until then)
				colors[i].EndingAccess.Type = D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_PRESERVE;
				m_Resolves.push_back({ texture, static_cast<D3D12Texture*>(target.Resolve.Texture), range, target.Resolve.Subresources });
			}
		}
		D3D12_RENDER_PASS_DEPTH_STENCIL_DESC depth = {};
		D3D12_RENDER_PASS_FLAGS flags = D3D12_RENDER_PASS_FLAG_NONE;
		if (desc.Depth.Attachment.Valid())
		{
			const FramebufferAttachment& attachment = desc.Depth.Attachment;
			D3D12Texture* texture = static_cast<D3D12Texture*>(attachment.Texture);
			const FormatInfo& info = GetFormatInfo(texture->GetDesc().Format);
			if (!info.HasDepth || !texture->GetDesc().IsRenderTarget)
			{
				Log::GetLogger()->error("RHI DirectX 12: render pass '{0}': '{1}' is no depth target", desc.DebugName, texture->GetDesc().DebugName);
				return;
			}
			TextureSubresourceRange range = texture->Resolve(attachment.Subresources);
			range.NumMipLevels = 1;
			RequireTextureState(texture, range, attachment.IsReadOnly ? ResourceStates::DepthRead : ResourceStates::DepthWrite);
			depth.cpuDescriptor = texture->GetDepthTarget(range, attachment.IsReadOnly);
			if (attachment.IsReadOnly && m_Device.HasReadOnlyPassFlags())
			{
				flags |= D3D12_RENDER_PASS_FLAG_BIND_READ_ONLY_DEPTH | (info.HasStencil ? D3D12_RENDER_PASS_FLAG_BIND_READ_ONLY_STENCIL : D3D12_RENDER_PASS_FLAG_NONE);
			}
			depth.DepthBeginningAccess.Type = attachment.IsReadOnly ? D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE : ConvertLoadOp(desc.Depth.DepthLoad);
			depth.DepthEndingAccess.Type = attachment.IsReadOnly ? D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_PRESERVE : ConvertStoreOp(desc.Depth.DepthStore);
			depth.DepthBeginningAccess.Clear.ClearValue.Format = depth.StencilBeginningAccess.Clear.ClearValue.Format = ConvertFormat(texture->GetDesc().Format).Target;
			depth.DepthBeginningAccess.Clear.ClearValue.DepthStencil.Depth = desc.Depth.ClearDepth;
			depth.StencilBeginningAccess.Clear.ClearValue.DepthStencil.Stencil = desc.Depth.ClearStencil;
			if (info.HasStencil)
			{
				depth.StencilBeginningAccess.Type = attachment.IsReadOnly ? D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE : ConvertLoadOp(desc.Depth.StencilLoad);
				depth.StencilEndingAccess.Type = attachment.IsReadOnly ? D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_PRESERVE : ConvertStoreOp(desc.Depth.StencilStore);
			}
			else
			{
				depth.StencilBeginningAccess.Type = D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_NO_ACCESS;
				depth.StencilEndingAccess.Type = D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_NO_ACCESS;
			}
		}
		CommitBarriers();
		List()->BeginRenderPass((UINT)desc.ColorTargets.size(), colors, desc.Depth.Attachment.Valid() ? &depth : nullptr, flags);
		m_InRenderPass = true;
		m_ViewportSet = false;
	}

	void D3D12CommandList::EndRenderPass()
	{
		if (!m_InRenderPass)
		{
			Log::GetLogger()->error("RHI DirectX 12: EndRenderPass without a render pass (command list '{0}')", m_Params.DebugName);
			return;
		}
		List()->EndRenderPass();
		m_InRenderPass = false;
		for (const PendingResolve& resolve : m_Resolves)
		{
			ResolveTexture(resolve.Dest, resolve.DestRange, resolve.Source, resolve.SourceRange);
		}
		m_Resolves.clear();
	}

	// ---- Draws and dispatches

	void D3D12CommandList::ClearState()
	{
		m_GraphicsPipeline = nullptr;
		m_ComputePipeline = nullptr;
		m_GraphicsLayout = nullptr;
		m_ComputeLayout = nullptr;
		m_GraphicsBindings.clear();
		m_ComputeBindings.clear();
		m_VertexBuffers.clear();
		m_IndexBuffer = IndexBufferBinding();
		m_ViewportSet = false;
		m_ClipY = 0.0f;
		m_FirstVertex = m_FirstInstance = ~0u;
		m_IndirectParams = nullptr;
		m_ComputeIndirectParams = nullptr;
	}

	// Only the tables of the sets that changed: from one draw to the next it is mostly the material's alone. before: the sets this
	// root signature has now (each is at the same place in every list of a pipeline's sets, and has a register space of its own)
	void D3D12CommandList::SetBindings(const std::vector<BindingSet*>& bindings, const std::vector<BindingSet*>& before, const RootLayout& layout, bool compute)
	{
		ID3D12GraphicsCommandList4* list = List();
		auto setTable = [&](int parameter, DescriptorHeap& heap, uint32_t first)
		{
			if (parameter >= 0 && first != DescriptorHeap::None)
			{
				compute ? list->SetComputeRootDescriptorTable((UINT)parameter, heap.GetGpu(first)) : list->SetGraphicsRootDescriptorTable((UINT)parameter, heap.GetGpu(first));
			}
		};
		for (size_t i = 0; i < bindings.size(); i++)
		{
			BindingSet* bindingSet = bindings[i];
			if (!bindingSet || (i < before.size() && before[i] == bindingSet))
			{
				continue;
			}
			if (!bindingSet->GetDesc())
			{
				Keep(bindingSet);
				const D3D12BindlessTable* table = static_cast<D3D12BindlessTable*>(bindingSet);
				setTable(layout.Resources[table->GetRegisterSpace()], m_Device.GetShaderHeap(), table->GetResources());
				setTable(layout.Buffers, m_Device.GetShaderHeap(), 0);
				continue;
			}
			D3D12BindingSet* set = static_cast<D3D12BindingSet*>(bindingSet);
			KeepSet(set);
			setTable(layout.Resources[set->GetRegisterSpace()], m_Device.GetShaderHeap(), set->GetResources());
			setTable(layout.Samplers[set->GetRegisterSpace()], m_Device.GetSamplerTables().GetHeap(), set->GetSamplers());
		}
	}

	static bool operator==(const VertexBufferBinding& a, const VertexBufferBinding& b) { return a.Buffer == b.Buffer && a.Slot == b.Slot && a.Offset == b.Offset; }
	static bool operator==(const Viewport& a, const Viewport& b)
	{
		return a.MinX == b.MinX && a.MaxX == b.MaxX && a.MinY == b.MinY && a.MaxY == b.MaxY && a.MinZ == b.MinZ && a.MaxZ == b.MaxZ;
	}
	static bool operator==(const Rect& a, const Rect& b) { return a.MinX == b.MinX && a.MaxX == b.MaxX && a.MinY == b.MinY && a.MaxY == b.MaxY; }

	template<typename T>
	static bool AreSame(const std::vector<T>& a, const std::vector<T>& b)
	{
		return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const T& x, const T& y) { return x == y; });
	}

	void D3D12CommandList::SetGraphicsState(const GraphicsState& state)
	{
		D3D12GraphicsPipeline* pipeline = static_cast<D3D12GraphicsPipeline*>(state.Pipeline);
		if (!m_InRenderPass || !pipeline)
		{
			Log::GetLogger()->error("RHI DirectX 12: SetGraphicsState {0} (command list '{1}')", pipeline ? "outside a render pass" : "without a pipeline", m_Params.DebugName);
			return;
		}
		ID3D12GraphicsCommandList4* list = List();
		m_IsCompute = false;
		if (pipeline != m_GraphicsPipeline)
		{
			Keep(pipeline);
			list->SetPipelineState(pipeline->Get());
			list->IASetPrimitiveTopology(pipeline->GetTopology());
			if (&pipeline->GetLayout() != m_GraphicsLayout)
			{
				m_GraphicsLayout = &pipeline->GetLayout();
				list->SetGraphicsRootSignature(m_GraphicsLayout->Signature.Get());
				m_GraphicsBindings.clear(); // (another root signature: its tables and constants are set again)
				m_ClipY = 0.0f;
				m_FirstVertex = m_FirstInstance = ~0u;
			}
			m_GraphicsPipeline = pipeline;
			m_ComputePipeline = nullptr;    // (a command list has one pipeline, of either kind)
			m_VertexBuffers.clear();        // (their strides are the pipeline's)
			m_ViewportSet = false;          // (its scissor may differ)
		}
		if (state.Bindings != m_GraphicsBindings)
		{
			SetBindings(state.Bindings, m_GraphicsBindings, *m_GraphicsLayout, false);
			m_GraphicsBindings = state.Bindings;
		}
		if (!AreSame(state.VertexBuffers, m_VertexBuffers))
		{
			for (const VertexBufferBinding& binding : state.VertexBuffers)
			{
				if (!binding.Buffer)
				{
					continue;
				}
				const D3D12Buffer* buffer = static_cast<D3D12Buffer*>(binding.Buffer);
				KeepRead(binding.Buffer);
				const uint64_t size = buffer->GetDesc().ByteSize;
				const D3D12_VERTEX_BUFFER_VIEW view = { buffer->GetAddress() + binding.Offset, (UINT)(size - std::min(binding.Offset, size)), pipeline->GetVertexStride(binding.Slot) };
				list->IASetVertexBuffers(binding.Slot, 1, &view);
			}
			m_VertexBuffers = state.VertexBuffers;
		}
		if (state.IndexBuffer.Buffer && (state.IndexBuffer.Buffer != m_IndexBuffer.Buffer || state.IndexBuffer.Offset != m_IndexBuffer.Offset || state.IndexBuffer.Format != m_IndexBuffer.Format))
		{
			const D3D12Buffer* buffer = static_cast<D3D12Buffer*>(state.IndexBuffer.Buffer);
			KeepRead(state.IndexBuffer.Buffer);
			const uint64_t size = buffer->GetDesc().ByteSize;
			const D3D12_INDEX_BUFFER_VIEW view = { buffer->GetAddress() + state.IndexBuffer.Offset, (UINT)(size - std::min<uint64_t>(state.IndexBuffer.Offset, size)),
				state.IndexBuffer.Format == Format::R16_UINT ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT };
			list->IASetIndexBuffer(&view);
			m_IndexBuffer = state.IndexBuffer;
		}

		// The viewports and scissors only when they changed (a pass of many draws sets the same ones for each)
		if (!m_ViewportSet || !AreSame(state.Viewport.Viewports, m_Viewport.Viewports) || !AreSame(state.Viewport.ScissorRects, m_Viewport.ScissorRects))
		{
			m_Viewport = state.Viewport;
			m_ViewportSet = true;
			const bool hasScissor = pipeline->GetDesc().RenderState.RasterState.ScissorEnable;
			std::vector<D3D12_VIEWPORT> viewports;
			std::vector<D3D12_RECT> scissors;
			for (const Viewport& v : state.Viewport.Viewports)
			{
				// A flipped one (MinY over MaxY) is Vulkan's: here the same rectangle, and the vertex shader turns y or not
				const float x = std::min(v.MinX, v.MaxX), y = std::min(v.MinY, v.MaxY), width = std::abs(v.MaxX - v.MinX), height = std::abs(v.MaxY - v.MinY);
				viewports.push_back({ x, y, width, height, v.MinZ, v.MaxZ });
				if (!hasScissor)
				{
					scissors.push_back({ (LONG)x, (LONG)y, (LONG)(x + width), (LONG)(y + height) });
				}
			}
			if (hasScissor)
			{
				for (const Rect& r : state.Viewport.ScissorRects)
				{
					scissors.push_back({ r.MinX, r.MinY, r.MaxX, r.MaxY });
				}
			}
			if (!viewports.empty())
			{
				list->RSSetViewports((UINT)viewports.size(), viewports.data());
			}
			if (!scissors.empty())
			{
				list->RSSetScissorRects((UINT)scissors.size(), scissors.data());
			}
		}
		// Vulkan's clip space has y down, DirectX 12's up: turned for a plain viewport, right already for a flipped one
		const float clipY = !state.Viewport.Viewports.empty() && state.Viewport.Viewports[0].MinY > state.Viewport.Viewports[0].MaxY ? 1.0f : -1.0f;
		if (clipY != m_ClipY)
		{
			list->SetGraphicsRoot32BitConstants((UINT)m_GraphicsLayout->ClipY, 1, &clipY, 0);
			m_ClipY = clipY;
		}
		if (pipeline->HasBlendConstants())
		{
			const float constants[4] = { state.BlendConstantColor.R, state.BlendConstantColor.G, state.BlendConstantColor.B, state.BlendConstantColor.A };
			list->OMSetBlendFactor(constants);
		}
		const DepthStencilState& depth = pipeline->GetDesc().RenderState.DepthStencilState;
		if (depth.StencilEnable)
		{
			list->OMSetStencilRef(depth.DynamicStencilRef ? state.DynamicStencilRefValue : depth.StencilRefValue);
		}
		m_IndirectParams = state.IndirectParams;
		KeepRead(state.IndirectParams);
	}

	// SV_VertexID and SV_InstanceID begin at 0 whatever the draw's first vertex and instance are, Vulkan's don't: the shaders add these
	void D3D12CommandList::SetFirstVertex(uint32_t vertex, uint32_t instance)
	{
		if (vertex != m_FirstVertex || instance != m_FirstInstance)
		{
			const uint32_t values[2] = { vertex, instance };
			List()->SetGraphicsRoot32BitConstants((UINT)m_GraphicsLayout->FirstVertex, 2, values, 0);
			m_FirstVertex = vertex;
			m_FirstInstance = instance;
		}
	}

	void D3D12CommandList::Draw(const DrawArguments& args)
	{
		if (!m_GraphicsPipeline || !m_InRenderPass)
		{
			Log::GetLogger()->error("RHI DirectX 12: Draw without a graphics state in a render pass (command list '{0}')", m_Params.DebugName);
			return;
		}
		SetFirstVertex(args.StartVertexLocation, args.StartInstanceLocation);
		List()->DrawInstanced(args.VertexCount, args.InstanceCount, args.StartVertexLocation, args.StartInstanceLocation);
	}

	void D3D12CommandList::DrawIndexed(const DrawArguments& args)
	{
		if (!m_GraphicsPipeline || !m_InRenderPass || !m_IndexBuffer.Buffer)
		{
			Log::GetLogger()->error("RHI DirectX 12: DrawIndexed without a graphics state and an index buffer in a render pass (command list '{0}')", m_Params.DebugName);
			return;
		}
		SetFirstVertex(args.StartVertexLocation, args.StartInstanceLocation);
		List()->DrawIndexedInstanced(args.VertexCount, args.InstanceCount, args.StartIndexLocation, (INT)args.StartVertexLocation, args.StartInstanceLocation);
	}

	// (The first vertex and instance are in the GPU's memory: a shader that asks for gl_VertexIndex or gl_InstanceIndex would need
	// them as arguments too. No pass draws indirectly yet)
	void D3D12CommandList::DrawIndirect(uint32_t offsetBytes, uint32_t drawCount)
	{
		if (!m_GraphicsPipeline || !m_InRenderPass || !m_IndirectParams)
		{
			Log::GetLogger()->error("RHI DirectX 12: DrawIndirect without a graphics state and its arguments (command list '{0}')", m_Params.DebugName);
			return;
		}
		SetFirstVertex(0, 0);
		List()->ExecuteIndirect(m_Device.GetIndirectSignature(D3D12Device::IndirectKind::Draw), drawCount, GetNative(m_IndirectParams), offsetBytes, nullptr, 0);
	}

	void D3D12CommandList::DrawIndexedIndirect(uint32_t offsetBytes, uint32_t drawCount)
	{
		if (!m_GraphicsPipeline || !m_InRenderPass || !m_IndirectParams || !m_IndexBuffer.Buffer)
		{
			Log::GetLogger()->error("RHI DirectX 12: DrawIndexedIndirect without a graphics state, an index buffer and its arguments (command list '{0}')", m_Params.DebugName);
			return;
		}
		SetFirstVertex(0, 0);
		List()->ExecuteIndirect(m_Device.GetIndirectSignature(D3D12Device::IndirectKind::DrawIndexed), drawCount, GetNative(m_IndirectParams), offsetBytes, nullptr, 0);
	}

	void D3D12CommandList::SetComputeState(const ComputeState& state)
	{
		D3D12ComputePipeline* pipeline = static_cast<D3D12ComputePipeline*>(state.Pipeline);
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
		ID3D12GraphicsCommandList4* list = List();
		m_IsCompute = true;
		if (pipeline != m_ComputePipeline)
		{
			Keep(pipeline);
			list->SetPipelineState(pipeline->Get());
			if (&pipeline->GetLayout() != m_ComputeLayout)
			{
				m_ComputeLayout = &pipeline->GetLayout();
				list->SetComputeRootSignature(m_ComputeLayout->Signature.Get());
				m_ComputeBindings.clear();
			}
			m_ComputePipeline = pipeline;
			m_GraphicsPipeline = nullptr;
		}
		if (state.Bindings != m_ComputeBindings)
		{
			SetBindings(state.Bindings, m_ComputeBindings, *m_ComputeLayout, true);
			m_ComputeBindings = state.Bindings;
		}
		m_ComputeIndirectParams = state.IndirectParams;
		KeepRead(state.IndirectParams);
	}

	void D3D12CommandList::Dispatch(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ)
	{
		if (!m_ComputePipeline || !CheckOutsideRenderPass("Dispatch"))
		{
			return;
		}
		const uint32_t groups[3] = { groupsX, groupsY, groupsZ };
		List()->SetComputeRoot32BitConstants((UINT)m_ComputeLayout->ThreadGroups, 3, groups, 0);
		List()->Dispatch(groupsX, groupsY, groupsZ);
	}

	void D3D12CommandList::DispatchIndirect(uint32_t offsetBytes)
	{
		if (!m_ComputePipeline || !m_ComputeIndirectParams || !CheckOutsideRenderPass("DispatchIndirect"))
		{
			return;
		}
		List()->ExecuteIndirect(m_Device.GetIndirectSignature(D3D12Device::IndirectKind::Dispatch), 1, GetNative(m_ComputeIndirectParams), offsetBytes, nullptr, 0);
	}

	void D3D12CommandList::SetDrawConstants(const void* data, size_t byteSize)
	{
		const RootLayout* layout = m_IsCompute ? m_ComputeLayout : m_GraphicsLayout;
		if (!layout || layout->DrawConstants < 0 || byteSize > layout->DrawConstantsSize || byteSize % 4 != 0)
		{
			Log::GetLogger()->error("RHI DirectX 12: SetDrawConstants of {0} bytes: the pipeline set has {1} (command list '{2}')", byteSize, layout ? layout->DrawConstantsSize : 0,
				m_Params.DebugName);
			return;
		}
		m_IsCompute ? List()->SetComputeRoot32BitConstants((UINT)layout->DrawConstants, (UINT)(byteSize / 4), data, 0) :
			List()->SetGraphicsRoot32BitConstants((UINT)layout->DrawConstants, (UINT)(byteSize / 4), data, 0);
	}

	// ---- Queries and markers

	void D3D12CommandList::BeginTimerQuery(TimerQuery* query)
	{
		D3D12TimerQuery* timer = static_cast<D3D12TimerQuery*>(query);
		if (!timer)
		{
			return;
		}
		if (timer->State.Started)
		{
			Log::GetLogger()->error("RHI DirectX 12: a timer query begun again without Device::ResetTimerQuery");
			return;
		}
		Keep(timer);
		List()->EndQuery(m_Device.GetTimers().Get(), D3D12_QUERY_TYPE_TIMESTAMP, timer->State.First); // (a timestamp has only an end)
		timer->State.Started = true;
	}

	void D3D12CommandList::EndTimerQuery(TimerQuery* query)
	{
		D3D12TimerQuery* timer = static_cast<D3D12TimerQuery*>(query);
		if (!timer || !timer->State.Started || timer->State.Ended)
		{
			return;
		}
		Keep(timer);
		List()->EndQuery(m_Device.GetTimers().Get(), D3D12_QUERY_TYPE_TIMESTAMP, timer->State.First + 1);
		timer->State.Ended = true;
		m_Timers.push_back(&timer->State);
	}

	void D3D12CommandList::BeginPipelineStatisticsQuery(PipelineStatisticsQuery* query)
	{
		D3D12PipelineStatisticsQuery* statistics = static_cast<D3D12PipelineStatisticsQuery*>(query);
		if (!statistics)
		{
			return;
		}
		if (statistics->State.Started)
		{
			Log::GetLogger()->error("RHI DirectX 12: a pipeline statistics query begun again without Device::ResetPipelineStatisticsQuery");
			return;
		}
		Keep(statistics);
		List()->BeginQuery(m_Device.GetStatistics().Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, statistics->State.First);
		statistics->State.Started = true;
	}

	void D3D12CommandList::EndPipelineStatisticsQuery(PipelineStatisticsQuery* query)
	{
		D3D12PipelineStatisticsQuery* statistics = static_cast<D3D12PipelineStatisticsQuery*>(query);
		if (!statistics || !statistics->State.Started || statistics->State.Ended)
		{
			return;
		}
		List()->EndQuery(m_Device.GetStatistics().Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, statistics->State.First);
		statistics->State.Ended = true;
		m_Statistics.push_back(&statistics->State);
	}

	void D3D12CommandList::BeginMarker(const char* name)
	{
		if (name)
		{
			List()->BeginEvent(1, name, (UINT)std::strlen(name) + 1); // (1: plain text, as PIX, RenderDoc and Nsight read it)
		}
	}

	void D3D12CommandList::EndMarker()
	{
		List()->EndEvent();
	}
}
