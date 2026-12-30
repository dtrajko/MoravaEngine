#include "RHI/D3D12/D3D12Device.h"

#include "Core/Log.h"

#include <algorithm>


namespace RHI::D3D12
{
	// ---- Buffers

	D3D12Buffer::~D3D12Buffer()
	{
		if (!GetBackendDevice())
		{
			m_Resource.Detach();   // (after DestroyDevice: left to the process's end)
			m_Allocation.Detach();
			return;
		}
		GetBackendDevice()->GetShaderHeap().Free(m_View);
	}

	bool D3D12Buffer::Create(D3D12Device& device)
	{
		// (A constant buffer's view is a multiple of 256 bytes, a raw view of 4)
		m_Size = AlignUp<uint64_t>(m_Desc.ByteSize, m_Desc.IsConstantBuffer || m_Desc.IsVolatile ? 256 : 16);
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = m_Size;
		desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		desc.Flags = IsStorage() || (HasStates() && m_Desc.IsAccelStructStorage) ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
		D3D12MA::ALLOCATION_DESC allocation = {};
		// (The memory of acceleration structures is in its one state from the start)
		D3D12_RESOURCE_STATES state = m_Desc.IsAccelStructStorage ? D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE : D3D12_RESOURCE_STATE_COMMON;
		allocation.HeapType = D3D12_HEAP_TYPE_DEFAULT;
		if (m_Desc.CpuAccess == CpuAccess::Write)
		{
			allocation.HeapType = D3D12_HEAP_TYPE_UPLOAD;
			state = D3D12_RESOURCE_STATE_GENERIC_READ;
		}
		else if (m_Desc.CpuAccess == CpuAccess::Read)
		{
			allocation.HeapType = D3D12_HEAP_TYPE_READBACK;
			state = D3D12_RESOURCE_STATE_COPY_DEST;
		}
		HRESULT result = device.GetAllocator()->CreateResource(&allocation, &desc, state, nullptr, &m_Allocation, IID_PPV_ARGS(&m_Resource));
		if (SUCCEEDED(result) && !HasStates())
		{
			const D3D12_RANGE nothing = {};
			result = m_Resource->Map(0, m_Desc.CpuAccess == CpuAccess::Write ? &nothing : nullptr, reinterpret_cast<void**>(&m_Mapped));
		}
		if (FAILED(result))
		{
			device.PollMessages();
			Log::GetLogger()->error("RHI DirectX 12: buffer '{0}' of {1} bytes not made: 0x{2:08x}", m_Desc.DebugName, m_Size, (uint32_t)result);
			return false;
		}
		SetName(m_Resource.Get(), m_Desc.DebugName);
		m_Memory.Set(m_Desc, m_Allocation->GetSize());
		if (m_Desc.IsAccelStructBuildInput)
		{
			m_View = device.GetShaderHeap().Allocate();
			if (m_View == DescriptorHeap::None)
			{
				return false;
			}
			D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
			view.Format = DXGI_FORMAT_R32_TYPELESS;
			view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
			view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			view.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
			view.Buffer.NumElements = (UINT)(m_Size / 4);
			device.GetDevice()->CreateShaderResourceView(m_Resource.Get(), &view, device.GetShaderHeap().GetCpu(m_View));
		}
		return true;
	}

	// ---- Textures

	D3D12Texture::~D3D12Texture()
	{
		if (!GetBackendDevice())
		{
			m_Resource.Detach();
			m_Allocation.Detach();
			return;
		}
		ReleaseNative();
	}

	void D3D12Texture::ReleaseNative()
	{
		D3D12Device& device = *GetBackendDevice();
		DescriptorHeap& heap = GetFormatInfo(m_Desc.Format).HasDepth ? device.GetDepthTargets() : device.GetTargets();
		for (const auto& [key, index] : m_Targets)
		{
			heap.Free(index);
		}
		m_Targets.clear();
		m_Resource = nullptr;
		m_Allocation = nullptr;
	}

	void D3D12Texture::Adopt(const ComPtr<ID3D12Resource>& resource)
	{
		m_Resource = resource;
		m_IsTarget = true;
		SetName(m_Resource.Get(), m_Desc.DebugName);
		States.assign(1, D3D12_RESOURCE_STATE_PRESENT);
	}

	TextureSubresourceRange D3D12Texture::Resolve(TextureSubresourceRange range) const
	{
		range.BaseMipLevel = std::min(range.BaseMipLevel, m_Desc.MipLevels);
		range.BaseArraySlice = std::min(range.BaseArraySlice, GetSlices());
		range.NumMipLevels = std::min(range.NumMipLevels, m_Desc.MipLevels - range.BaseMipLevel);
		range.NumArraySlices = std::min(range.NumArraySlices, GetSlices() - range.BaseArraySlice);
		return range;
	}

	static D3D12_RESOURCE_DESC GetNativeDesc(const TextureDesc& texture)
	{
		const FormatInfo& info = GetFormatInfo(texture.Format);
		const FormatMapping& format = ConvertFormat(texture.Format);
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = texture.Dimension == TextureDimension::Texture3D ? D3D12_RESOURCE_DIMENSION_TEXTURE3D :
			texture.Dimension == TextureDimension::Texture1D ? D3D12_RESOURCE_DIMENSION_TEXTURE1D : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		desc.Width = texture.Width;
		desc.Height = texture.Height;
		desc.DepthOrArraySize = (UINT16)(texture.Dimension == TextureDimension::Texture3D ? texture.Depth : texture.ArraySize);
		desc.MipLevels = (UINT16)texture.MipLevels;
		// Typeless only where it is seen in another format: the GPU compresses a texture of a known one better
		const bool typeless = texture.IsTypeless || (info.HasDepth ? texture.IsShaderResource : info.IsSRGB && texture.IsStorage);
		desc.Format = typeless ? format.Resource : format.Target;
		desc.SampleDesc.Count = std::max(texture.SampleCount, 1u);
		// Said for depth with stencil: the allocator would first try the small alignment of small textures, which these can't have
		desc.Alignment = info.HasStencil && desc.SampleDesc.Count == 1 ? D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT : 0;
		return desc;
	}

	bool D3D12Texture::Create(D3D12Device& device)
	{
		const FormatInfo& info = GetFormatInfo(m_Desc.Format);
		D3D12_RESOURCE_DESC desc = GetNativeDesc(m_Desc);
		if (info.HasDepth)
		{
			if (m_Desc.IsRenderTarget)
			{
				desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | (m_Desc.IsShaderResource ? D3D12_RESOURCE_FLAG_NONE : D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
			}
		}
		else
		{
			// (GenerateMips draws the levels)
			const bool makesMips = m_Desc.MipLevels > 1 && info.BlockSize == 1 && info.Kind != FormatKind::Integer && m_Desc.Dimension != TextureDimension::Texture3D &&
				Any(device.QueryFormatSupport(m_Desc.Format) & FormatSupport::RenderTarget);
			m_IsTarget = m_Desc.IsRenderTarget || makesMips;
			desc.Flags |= m_IsTarget ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_NONE;
			desc.Flags |= m_Desc.IsStorage ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
		}
		const bool isTarget = (desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) != 0;

		D3D12_CLEAR_VALUE clear = {};
		clear.Format = ConvertFormat(m_Desc.Format).Target;
		if (info.HasDepth)
		{
			clear.DepthStencil = { m_Desc.ClearValue.R, (UINT8)m_Desc.ClearValue.G };
		}
		else
		{
			const float color[4] = { m_Desc.ClearValue.R, m_Desc.ClearValue.G, m_Desc.ClearValue.B, m_Desc.ClearValue.A };
			std::copy(std::begin(color), std::end(color), clear.Color);
		}
		D3D12MA::ALLOCATION_DESC allocation = {};
		allocation.HeapType = D3D12_HEAP_TYPE_DEFAULT;
		// Targets in memory of their own: faster on some GPUs, and one in shared memory has to be cleared or discarded before its first use
		allocation.Flags = isTarget ? D3D12MA::ALLOCATION_FLAG_COMMITTED : D3D12MA::ALLOCATION_FLAG_NONE;
		const D3D12_RESOURCE_STATES state = m_Desc.KeepInitialState ? ConvertState(m_Desc.InitialState) : D3D12_RESOURCE_STATE_COMMON;
		const HRESULT result = device.GetAllocator()->CreateResource(&allocation, &desc, state, isTarget && m_Desc.UseClearValue ? &clear : nullptr, &m_Allocation,
			IID_PPV_ARGS(&m_Resource));
		if (FAILED(result))
		{
			device.PollMessages();
			Log::GetLogger()->error("RHI DirectX 12: texture '{0}' ({1} x {2}, {3}) not made: 0x{4:08x}", m_Desc.DebugName, m_Desc.Width, m_Desc.Height, info.Name,
				(uint32_t)result);
			return false;
		}
		SetName(m_Resource.Get(), m_Desc.DebugName);
		m_Memory.Set(m_Desc, m_Allocation->GetSize());
		States.assign((size_t)m_Desc.MipLevels * GetSlices(), state);
		return true;
	}

	static TextureDimension GetViewDimension(const TextureDesc& desc, TextureDimension asked)
	{
		return asked != TextureDimension::Unknown ? asked : desc.Dimension;
	}

	D3D12_SHADER_RESOURCE_VIEW_DESC D3D12Texture::GetShaderView(TextureDimension dimension, Format format, const TextureSubresourceRange& asked) const
	{
		const TextureSubresourceRange range = Resolve(asked);
		D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
		view.Format = ConvertFormat(format == Format::UNKNOWN ? m_Desc.Format : format).Shader;
		view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		switch (GetViewDimension(m_Desc, dimension))
		{
		case TextureDimension::Texture1D:
			view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1D;
			view.Texture1D = { range.BaseMipLevel, range.NumMipLevels, 0.0f };
			break;
		case TextureDimension::Texture2DArray:
			view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
			view.Texture2DArray = { range.BaseMipLevel, range.NumMipLevels, range.BaseArraySlice, range.NumArraySlices, 0, 0.0f };
			break;
		case TextureDimension::TextureCube:
			if (range.BaseArraySlice == 0)
			{
				view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
				view.TextureCube = { range.BaseMipLevel, range.NumMipLevels, 0.0f };
				break;
			}
			[[fallthrough]]; // (one cube of an array)
		case TextureDimension::TextureCubeArray:
			view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
			view.TextureCubeArray = { range.BaseMipLevel, range.NumMipLevels, range.BaseArraySlice, range.NumArraySlices / 6, 0.0f };
			break;
		case TextureDimension::Texture2DMS:
			view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
			break;
		case TextureDimension::Texture3D:
			view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
			view.Texture3D = { range.BaseMipLevel, range.NumMipLevels, 0.0f };
			break;
		default:
			if (m_Desc.SampleCount > 1)
			{
				view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
			}
			else if (range.BaseArraySlice > 0)
			{
				// (One later layer of an array: a plain 2D view has only the first, so the shader has to declare an array)
				view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
				view.Texture2DArray = { range.BaseMipLevel, range.NumMipLevels, range.BaseArraySlice, 1, 0, 0.0f };
			}
			else
			{
				view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
				view.Texture2D = { range.BaseMipLevel, range.NumMipLevels, 0, 0.0f };
			}
			break;
		}
		return view;
	}

	D3D12_UNORDERED_ACCESS_VIEW_DESC D3D12Texture::GetStorageView(TextureDimension dimension, Format format, const TextureSubresourceRange& asked) const
	{
		const TextureSubresourceRange range = Resolve(asked);
		D3D12_UNORDERED_ACCESS_VIEW_DESC view = {};
		view.Format = GetStorageFormat(format == Format::UNKNOWN ? m_Desc.Format : format);
		switch (GetViewDimension(m_Desc, dimension))
		{
		case TextureDimension::Texture1D:
			view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1D;
			view.Texture1D = { range.BaseMipLevel };
			break;
		case TextureDimension::Texture3D:
			view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
			view.Texture3D = { range.BaseMipLevel, 0, ~0u };
			break;
		// (HLSL has no storage cubes: the shaders write one as its layers, Include/StorageCube.glslh)
		case TextureDimension::Texture2DArray:
		case TextureDimension::TextureCube:
		case TextureDimension::TextureCubeArray:
			view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
			view.Texture2DArray = { range.BaseMipLevel, range.BaseArraySlice, range.NumArraySlices, 0 };
			break;
		default:
			view.ViewDimension = range.BaseArraySlice > 0 ? D3D12_UAV_DIMENSION_TEXTURE2DARRAY : D3D12_UAV_DIMENSION_TEXTURE2D;
			if (range.BaseArraySlice > 0)
			{
				view.Texture2DArray = { range.BaseMipLevel, range.BaseArraySlice, 1, 0 };
			}
			else
			{
				view.Texture2D = { range.BaseMipLevel, 0 };
			}
			break;
		}
		return view;
	}

	D3D12_CPU_DESCRIPTOR_HANDLE D3D12Texture::GetTarget(Format format, const TextureSubresourceRange& asked)
	{
		D3D12Device& device = *GetBackendDevice();
		const TextureSubresourceRange range = Resolve(asked);
		const DXGI_FORMAT native = ConvertFormat(format == Format::UNKNOWN ? m_Desc.Format : format).Target;
		std::lock_guard<std::mutex> lock(m_TargetsMutex);
		const auto [it, isNew] = m_Targets.emplace(TargetKey(range.BaseMipLevel, range.BaseArraySlice, range.NumArraySlices, (uint32_t)native), 0u);
		if (isNew)
		{
			it->second = device.GetTargets().Allocate();
			if (it->second == DescriptorHeap::None)
			{
				m_Targets.erase(it);
				return {};
			}
			D3D12_RENDER_TARGET_VIEW_DESC view = {};
			view.Format = native;
			if (m_Desc.Dimension == TextureDimension::Texture3D)
			{
				view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE3D;
				view.Texture3D = { range.BaseMipLevel, 0, ~0u };
			}
			else if (m_Desc.SampleCount > 1)
			{
				view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DMS;
			}
			else
			{
				view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
				view.Texture2DArray = { range.BaseMipLevel, range.BaseArraySlice, range.NumArraySlices, 0 };
			}
			device.GetDevice()->CreateRenderTargetView(m_Resource.Get(), &view, device.GetTargets().GetCpu(it->second));
		}
		return device.GetTargets().GetCpu(it->second);
	}

	D3D12_CPU_DESCRIPTOR_HANDLE D3D12Texture::GetDepthTarget(const TextureSubresourceRange& asked, bool readOnly)
	{
		D3D12Device& device = *GetBackendDevice();
		const TextureSubresourceRange range = Resolve(asked);
		std::lock_guard<std::mutex> lock(m_TargetsMutex);
		const auto [it, isNew] = m_Targets.emplace(TargetKey(range.BaseMipLevel, range.BaseArraySlice, range.NumArraySlices, readOnly ? 1u : 0u), 0u);
		if (isNew)
		{
			it->second = device.GetDepthTargets().Allocate();
			if (it->second == DescriptorHeap::None)
			{
				m_Targets.erase(it);
				return {};
			}
			D3D12_DEPTH_STENCIL_VIEW_DESC view = {};
			view.Format = ConvertFormat(m_Desc.Format).Target;
			if (readOnly)
			{
				view.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH | (GetFormatInfo(m_Desc.Format).HasStencil ? D3D12_DSV_FLAG_READ_ONLY_STENCIL : D3D12_DSV_FLAG_NONE);
			}
			if (m_Desc.SampleCount > 1)
			{
				view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMS;
			}
			else
			{
				view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
				view.Texture2DArray = { range.BaseMipLevel, range.BaseArraySlice, range.NumArraySlices };
			}
			device.GetDevice()->CreateDepthStencilView(m_Resource.Get(), &view, device.GetDepthTargets().GetCpu(it->second));
		}
		return device.GetDepthTargets().GetCpu(it->second);
	}

	// ---- Staging textures

	bool D3D12StagingTexture::Create(D3D12Device& device, CpuAccess cpuAccess)
	{
		const D3D12_RESOURCE_DESC desc = GetNativeDesc(m_Desc);
		const uint32_t count = m_Desc.MipLevels * (m_Desc.Dimension == TextureDimension::Texture3D ? 1u : m_Desc.ArraySize);
		m_Places.resize(count);
		UINT64 size = 0;
		device.GetDevice()->GetCopyableFootprints(&desc, 0, count, 0, m_Places.data(), nullptr, nullptr, &size);
		if (size == ~0ull)
		{
			Log::GetLogger()->error("RHI DirectX 12: staging texture '{0}': its description isn't one of a texture", m_Desc.DebugName);
			return false;
		}
		BufferDesc bufferDesc;
		bufferDesc.ByteSize = size;
		bufferDesc.CpuAccess = cpuAccess;
		bufferDesc.DebugName = m_Desc.DebugName + " (staging)";
		m_Buffer = device.CreateBuffer(bufferDesc);
		return m_Buffer != nullptr;
	}

	const D3D12_PLACED_SUBRESOURCE_FOOTPRINT* D3D12StagingTexture::GetPlace(uint32_t mip, uint32_t slice) const
	{
		const size_t index = (size_t)slice * m_Desc.MipLevels + mip;
		return mip < m_Desc.MipLevels && index < m_Places.size() ? &m_Places[index] : nullptr;
	}

	// ---- Samplers

	static D3D12_TEXTURE_ADDRESS_MODE ConvertAddressMode(SamplerAddressMode mode)
	{
		switch (mode)
		{
		case SamplerAddressMode::Wrap: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		case SamplerAddressMode::Border: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
		case SamplerAddressMode::Mirror: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
		case SamplerAddressMode::MirrorOnce: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE;
		default: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		}
	}

	D3D12Sampler::D3D12Sampler(const SamplerDesc& desc) : m_Desc(desc)
	{
		const D3D12_FILTER_REDUCTION_TYPE reduction = desc.ReductionType == SamplerReductionType::Comparison ? D3D12_FILTER_REDUCTION_TYPE_COMPARISON :
			desc.ReductionType == SamplerReductionType::Minimum ? D3D12_FILTER_REDUCTION_TYPE_MINIMUM :
			desc.ReductionType == SamplerReductionType::Maximum ? D3D12_FILTER_REDUCTION_TYPE_MAXIMUM : D3D12_FILTER_REDUCTION_TYPE_STANDARD;
		auto filter = [](bool linear) { return linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT; };
		m_Native.Filter = desc.MaxAnisotropy > 1.0f ? D3D12_ENCODE_ANISOTROPIC_FILTER(reduction) :
			D3D12_ENCODE_BASIC_FILTER(filter(desc.MinFilter), filter(desc.MagFilter), filter(desc.MipFilter), reduction);
		m_Native.AddressU = ConvertAddressMode(desc.AddressU);
		m_Native.AddressV = ConvertAddressMode(desc.AddressV);
		m_Native.AddressW = ConvertAddressMode(desc.AddressW);
		m_Native.MipLODBias = desc.MipBias;
		m_Native.MaxAnisotropy = (UINT)std::clamp(desc.MaxAnisotropy, 1.0f, 16.0f);
		m_Native.ComparisonFunc = desc.ReductionType == SamplerReductionType::Comparison ? ConvertComparisonFunc(desc.ComparisonFunc) : D3D12_COMPARISON_FUNC_NEVER;
		m_Native.BorderColor[0] = desc.BorderColor.R;
		m_Native.BorderColor[1] = desc.BorderColor.G;
		m_Native.BorderColor[2] = desc.BorderColor.B;
		m_Native.BorderColor[3] = desc.BorderColor.A;
		m_Native.MinLOD = desc.MinLod;
		m_Native.MaxLOD = desc.MaxLod;
	}

	// ---- Queries

	bool QueryPool::Create(D3D12Device& device, D3D12_QUERY_HEAP_TYPE type, uint32_t capacity, uint32_t resultSize, const char* name)
	{
		D3D12_QUERY_HEAP_DESC desc = {};
		desc.Type = type;
		desc.Count = capacity;
		if (FAILED(device.GetDevice()->CreateQueryHeap(&desc, IID_PPV_ARGS(&m_Heap))))
		{
			Log::GetLogger()->error("RHI DirectX 12: the {0} not made", name);
			return false;
		}
		SetName(m_Heap.Get(), name);
		BufferDesc bufferDesc;
		bufferDesc.ByteSize = (uint64_t)capacity * resultSize;
		bufferDesc.CpuAccess = CpuAccess::Read;
		bufferDesc.DebugName = std::string(name) + " (results)";
		m_Results = device.CreateBuffer(bufferDesc);
		m_Ranges.Reset(capacity);
		m_ResultSize = resultSize;
		return m_Results != nullptr;
	}

	D3D12TimerQuery::~D3D12TimerQuery()
	{
		if (D3D12Device* device = GetBackendDevice())
		{
			device->GetTimers().Free(State.First, 2);
		}
	}

	D3D12PipelineStatisticsQuery::~D3D12PipelineStatisticsQuery()
	{
		if (D3D12Device* device = GetBackendDevice())
		{
			device->GetStatistics().Free(State.First, 1);
		}
	}
}
