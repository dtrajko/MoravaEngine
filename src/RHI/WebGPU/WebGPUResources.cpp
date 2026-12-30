#include "RHI/WebGPU/WebGPUDevice.h"

#include "Core/Log.h"


namespace RHI::WebGPU
{
	WebGPUBuffer::~WebGPUBuffer()
	{
		if (const std::shared_ptr<MappedBuffers> mapped = MappedIn.lock())
		{
			mapped->erase(this);
		}
	}

	bool WebGPUBuffer::Create(WebGPUDevice& device, wgpu::BufferUsage moreUsage)
	{
		m_Size = (m_Desc.ByteSize + 3) & ~3ull;
		wgpu::BufferDescriptor desc = {};
		desc.label = m_Desc.DebugName.c_str();
		desc.size = m_Size;
		desc.usage = wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::CopyDst | moreUsage;
		if (m_Desc.IsVertexBuffer) desc.usage |= wgpu::BufferUsage::Vertex;
		if (m_Desc.IsIndexBuffer) desc.usage |= wgpu::BufferUsage::Index;
		if (m_Desc.IsConstantBuffer) desc.usage |= wgpu::BufferUsage::Uniform;
		if (m_Desc.IsStorageBuffer) desc.usage |= wgpu::BufferUsage::Storage;
		if (m_Desc.IsDrawIndirectArgs) desc.usage |= wgpu::BufferUsage::Indirect;
		if (m_Desc.CpuAccess != CpuAccess::None)
		{
			Shadow.resize((size_t)m_Size);
		}
		m_Memory.Set(m_Desc, m_Size);
		return device.Checked([&] { m_Buffer = device.Get().CreateBuffer(&desc); });
	}

	// ---- Textures

	bool WebGPUTexture::Create(WebGPUDevice& device)
	{
		const FormatInfo& info = GetFormatInfo(m_Desc.Format);
		const FormatSupport support = device.QueryFormatSupport(m_Desc.Format);
		wgpu::TextureDescriptor desc = {};
		desc.label = m_Desc.DebugName.c_str();
		desc.format = ConvertFormat(m_Desc.Format);
		if (desc.format == wgpu::TextureFormat::Undefined || !Any(support & FormatSupport::Texture))
		{
			Log::GetLogger()->error("RHI WebGPU: texture '{0}': no textures of format {1} here", m_Desc.DebugName, info.Name);
			return false;
		}
		const bool is3D = m_Desc.Dimension == TextureDimension::Texture3D;
		desc.dimension = is3D ? wgpu::TextureDimension::e3D : m_Desc.Dimension == TextureDimension::Texture1D ? wgpu::TextureDimension::e1D : wgpu::TextureDimension::e2D;
		desc.size = { m_Desc.Width, m_Desc.Height, is3D ? m_Desc.Depth : m_Desc.ArraySize };
		desc.mipLevelCount = m_Desc.MipLevels;
		desc.sampleCount = std::max(m_Desc.SampleCount, 1u);
		desc.usage = wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
		if (m_Desc.IsShaderResource) desc.usage |= wgpu::TextureUsage::TextureBinding;
		if (m_Desc.IsStorage) desc.usage |= wgpu::TextureUsage::StorageBinding;
		// Clears and mip chains are render passes: every texture that can be a target is made as one
		if (Any(support & (FormatSupport::RenderTarget | FormatSupport::DepthStencil)) && desc.dimension != wgpu::TextureDimension::e1D)
		{
			desc.usage |= wgpu::TextureUsage::RenderAttachment;
		}
		else if (m_Desc.IsRenderTarget)
		{
			Log::GetLogger()->error("RHI WebGPU: texture '{0}': format {1} can't be a render target here", m_Desc.DebugName, info.Name);
			return false;
		}
		// (seen in the other of a linear and sRGB pair)
		std::vector<wgpu::TextureFormat> viewFormats;
		if (m_Desc.IsTypeless)
		{
			for (auto [linear, srgb] : { std::pair(Format::RGBA8_UNORM, Format::SRGBA8_UNORM), std::pair(Format::BGRA8_UNORM, Format::SBGRA8_UNORM),
				std::pair(Format::BC7_UNORM, Format::BC7_UNORM_SRGB) })
			{
				if (m_Desc.Format == linear) viewFormats.push_back(ConvertFormat(srgb));
				if (m_Desc.Format == srgb) viewFormats.push_back(ConvertFormat(linear));
			}
		}
		desc.viewFormatCount = viewFormats.size();
		desc.viewFormats = viewFormats.data();
		m_Usage = desc.usage;
		m_Memory.Set(m_Desc);
		return device.Checked([&] { m_Texture = device.Get().CreateTexture(&desc); });
	}

	TextureSubresourceRange WebGPUTexture::Resolve(TextureSubresourceRange range) const
	{
		const uint32_t slices = m_Desc.Dimension == TextureDimension::Texture3D ? 1 : m_Desc.ArraySize;
		range.BaseMipLevel = std::min(range.BaseMipLevel, m_Desc.MipLevels - 1);
		range.BaseArraySlice = std::min(range.BaseArraySlice, slices - 1);
		range.NumMipLevels = std::min(range.NumMipLevels, m_Desc.MipLevels - range.BaseMipLevel);
		range.NumArraySlices = std::min(range.NumArraySlices, slices - range.BaseArraySlice);
		return range;
	}

	wgpu::TextureView WebGPUTexture::GetView(wgpu::TextureViewDimension dimension, Format format, const TextureSubresourceRange& range, bool forShaders)
	{
		const TextureSubresourceRange r = Resolve(range);
		format = format == Format::UNKNOWN ? m_Desc.Format : format;
		const ViewKey key((uint32_t)dimension, (uint32_t)format, r.BaseMipLevel, r.NumMipLevels, r.BaseArraySlice, r.NumArraySlices, forShaders);
		wgpu::TextureView& view = m_Views[key];
		if (!view)
		{
			wgpu::TextureViewDescriptor desc = {};
			desc.label = m_Desc.DebugName.c_str();
			desc.dimension = dimension;
			desc.baseMipLevel = r.BaseMipLevel;
			desc.mipLevelCount = r.NumMipLevels;
			desc.baseArrayLayer = r.BaseArraySlice;
			desc.arrayLayerCount = r.NumArraySlices;
			desc.aspect = wgpu::TextureAspect::All;
			if (forShaders && HasDepth(m_Desc.Format) && HasStencil(m_Desc.Format))
			{
				desc.aspect = wgpu::TextureAspect::DepthOnly;   // (the format of the depth alone: WebGPU's choice)
			}
			else
			{
				desc.format = ConvertFormat(format);
			}
			view = m_Texture.CreateView(&desc);
		}
		return view;
	}

	// ---- Staging textures

	bool WebGPUStagingTexture::Create(WebGPUDevice& device, CpuAccess cpuAccess)
	{
		const FormatInfo& info = GetFormatInfo(m_Desc.Format);
		if (info.HasStencil)
		{
			Log::GetLogger()->error("RHI WebGPU: staging texture '{0}': depth-stencil textures can't be copied to the CPU", m_Desc.DebugName);
			return false;
		}
		uint64_t size = 0;
		for (uint32_t slice = 0; slice < m_Desc.ArraySize; slice++)
		{
			for (uint32_t mip = 0; mip < m_Desc.MipLevels; mip++)
			{
				const uint32_t width = std::max(m_Desc.Width >> mip, 1u), height = std::max(m_Desc.Height >> mip, 1u);
				const uint32_t depth = m_Desc.Dimension == TextureDimension::Texture3D ? std::max(m_Desc.Depth >> mip, 1u) : 1u;
				Place place;
				place.Offset = size;
				place.RowPitch = ((width + info.BlockSize - 1) / info.BlockSize * info.BytesPerBlock + 255) & ~255u;
				place.Rows = (height + info.BlockSize - 1) / info.BlockSize;
				size += (uint64_t)place.RowPitch * place.Rows * depth;
				m_Places.push_back(place);
			}
		}
		BufferDesc desc;
		desc.ByteSize = size;
		desc.CpuAccess = cpuAccess;
		desc.DebugName = m_Desc.DebugName;
		m_Buffer = device.CreateBuffer(desc);
		return (bool)m_Buffer;
	}

	bool WebGPUStagingTexture::Locate(uint32_t mip, uint32_t slice, Place& place) const
	{
		if (mip >= m_Desc.MipLevels || slice >= m_Desc.ArraySize)
		{
			return false;
		}
		place = m_Places[slice * m_Desc.MipLevels + mip];
		return true;
	}

	// ---- Samplers

	static wgpu::AddressMode ConvertAddressMode(SamplerAddressMode mode)
	{
		switch (mode)
		{
		case SamplerAddressMode::Wrap: return wgpu::AddressMode::Repeat;
		case SamplerAddressMode::Mirror: return wgpu::AddressMode::MirrorRepeat;
		default: return wgpu::AddressMode::ClampToEdge;   // (WebGPU has no border colors, and no mirror once)
		}
	}

	bool WebGPUSampler::Create(WebGPUDevice& device)
	{
		wgpu::SamplerDescriptor desc = {};
		desc.label = m_Desc.DebugName.c_str();
		desc.addressModeU = ConvertAddressMode(m_Desc.AddressU);
		desc.addressModeV = ConvertAddressMode(m_Desc.AddressV);
		desc.addressModeW = ConvertAddressMode(m_Desc.AddressW);
		desc.minFilter = m_Desc.MinFilter ? wgpu::FilterMode::Linear : wgpu::FilterMode::Nearest;
		desc.magFilter = m_Desc.MagFilter ? wgpu::FilterMode::Linear : wgpu::FilterMode::Nearest;
		desc.mipmapFilter = m_Desc.MipFilter ? wgpu::MipmapFilterMode::Linear : wgpu::MipmapFilterMode::Nearest;
		desc.lodMinClamp = m_Desc.MinLod;
		desc.lodMaxClamp = std::max(m_Desc.MaxLod, m_Desc.MinLod);
		// (anisotropy only with linear filters)
		desc.maxAnisotropy = m_Desc.MinFilter && m_Desc.MagFilter && m_Desc.MipFilter ? (uint16_t)std::clamp(m_Desc.MaxAnisotropy, 1.0f, 16.0f) : 1;
		if (m_Desc.ReductionType == SamplerReductionType::Comparison)
		{
			desc.compare = ConvertComparisonFunc(m_Desc.ComparisonFunc);
		}
		else if (m_Desc.ReductionType != SamplerReductionType::Standard)
		{
			Log::GetLogger()->error("RHI WebGPU: sampler '{0}': no minimum or maximum samplers", m_Desc.DebugName);
			return false;
		}
		return device.Checked([&] { m_Sampler = device.Get().CreateSampler(&desc); });
	}
}
