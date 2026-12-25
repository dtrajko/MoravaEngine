#include "RHI/WebGPU/WebGPUCommandList.h"

#include "Core/Log.h"

#include <cstring>


namespace RHI::WebGPU
{
	WebGPUCommandList::~WebGPUCommandList()
	{
		// (closed and never executed)
		for (Readback& readback : Readbacks)
		{
			static_cast<WebGPUBuffer*>(readback.Dest.Get())->PendingReadbacks--;
		}
		// (or opened and never closed)
		for (const auto& [buffer, handle] : m_ToRead)
		{
			static_cast<WebGPUBuffer*>(buffer)->PendingReadbacks--;
		}
	}

	void WebGPUCommandList::Open()
	{
		wgpu::CommandEncoderDescriptor desc = {};
		desc.label = m_Params.DebugName.c_str();
		m_Encoder = m_Device.Get().CreateCommandEncoder(&desc);
		m_States.clear();
		m_ConstantsPlace = {};
		ClearState();
	}

	void WebGPUCommandList::Close()
	{
		if (m_RenderPass)
		{
			Log::GetLogger()->error("RHI WebGPU: command list '{0}' closed inside a render pass", m_Params.DebugName);
			EndRenderPass();
		}
		EndComputePass();
		for (const auto& [buffer, handle] : m_ToRead)
		{
			WebGPUBuffer* source = static_cast<WebGPUBuffer*>(buffer);
			Readback readback;
			readback.Dest = buffer;
			readback.Size = source->GetSize();
			readback.Staging = m_Device.AcquireStaging(readback.Size);
			m_Encoder.CopyBufferToBuffer(source->Get(), 0, readback.Staging, 0, readback.Size);
			Readbacks.push_back(readback);
		}
		m_ToRead.clear();
		Commands = m_Encoder.Finish();
		m_Encoder = nullptr;
	}

	WebGPUCommandList::Upload WebGPUCommandList::Allocate(uint64_t size)
	{
		constexpr uint64_t Alignment = 256;   // (constant buffers' offsets, texture copies' rows)
		UploadChunk* chunk = Chunks.empty() ? nullptr : Chunks.back().get();
		uint64_t offset = chunk ? (chunk->Used + Alignment - 1) & ~(Alignment - 1) : 0;
		if (!chunk || chunk->Mapped || offset + size > chunk->Size) // (a mapped one holds one upload only: no constants)
		{
			Chunks.push_back(m_Device.AcquireChunk(size));
			chunk = Chunks.back().get();
			offset = 0;
		}
		chunk->Used = offset + size;
		return { chunk, offset, chunk->GetData() + offset };
	}

	bool WebGPUCommandList::OutsidePasses(const char* what)
	{
		if (m_RenderPass)
		{
			Log::GetLogger()->error("RHI WebGPU: {0} inside a render pass ('{1}')", what, m_Params.DebugName);
			return false;
		}
		EndComputePass();
		return true;
	}

	void WebGPUCommandList::EndComputePass()
	{
		if (m_ComputePass)
		{
			m_ComputePass.End();
			m_ComputePass = nullptr;
			ClearState();
		}
	}

	void WebGPUCommandList::MarkForReadback(Buffer* buffer)
	{
		if (buffer->GetDesc().CpuAccess == CpuAccess::Read && m_ToRead.emplace(buffer, buffer).second)
		{
			static_cast<WebGPUBuffer*>(buffer)->PendingReadbacks++;
		}
	}

	// ---- Clears: render passes that only clear

	void WebGPUCommandList::ClearColor(Texture* texture, TextureSubresourceRange subresources, const wgpu::Color& color)
	{
		WebGPUTexture* native = static_cast<WebGPUTexture*>(texture);
		if (!OutsidePasses("a texture clear"))
		{
			return;
		}
		if (!(native->GetUsage() & wgpu::TextureUsage::RenderAttachment))
		{
			Log::GetLogger()->error("RHI WebGPU: texture '{0}' can't be cleared (not a render target format)", native->GetDesc().DebugName);
			return;
		}
		const TextureSubresourceRange range = native->Resolve(subresources);
		const bool is3D = native->GetDesc().Dimension == TextureDimension::Texture3D;
		for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
		{
			const uint32_t first = is3D ? 0 : range.BaseArraySlice;
			const uint32_t count = is3D ? native->GetMipDepth(mip) : range.NumArraySlices;
			for (uint32_t slice = first; slice < first + count; slice++)
			{
				wgpu::RenderPassColorAttachment attachment = {};
				attachment.view = native->GetView(is3D ? wgpu::TextureViewDimension::e3D : wgpu::TextureViewDimension::e2D, Format::UNKNOWN,
					TextureSubresourceRange(mip, 1, is3D ? 0 : slice, 1), false);
				if (is3D)
				{
					attachment.depthSlice = slice;
				}
				attachment.loadOp = wgpu::LoadOp::Clear;
				attachment.storeOp = wgpu::StoreOp::Store;
				attachment.clearValue = color;
				wgpu::RenderPassDescriptor pass = {};
				pass.label = "clear";
				pass.colorAttachmentCount = 1;
				pass.colorAttachments = &attachment;
				m_Encoder.BeginRenderPass(&pass).End();
			}
		}
	}

	void WebGPUCommandList::ClearTextureFloat(Texture* texture, TextureSubresourceRange subresources, const Color& clearColor)
	{
		ClearColor(texture, subresources, { clearColor.R, clearColor.G, clearColor.B, clearColor.A });
	}

	void WebGPUCommandList::ClearTextureUInt(Texture* texture, TextureSubresourceRange subresources, uint32_t clearColor)
	{
		const double value = GetFormatInfo(texture->GetDesc().Format).IsSigned ? (double)(int32_t)clearColor : (double)clearColor;
		ClearColor(texture, subresources, { value, value, value, value });
	}

	void WebGPUCommandList::ClearDepthStencilTexture(Texture* texture, TextureSubresourceRange subresources, bool clearDepth, float depth, bool clearStencil, uint8_t stencil)
	{
		WebGPUTexture* native = static_cast<WebGPUTexture*>(texture);
		if (!OutsidePasses("a depth clear"))
		{
			return;
		}
		const TextureSubresourceRange range = native->Resolve(subresources);
		for (uint32_t mip = range.BaseMipLevel; mip < range.BaseMipLevel + range.NumMipLevels; mip++)
		{
			for (uint32_t slice = range.BaseArraySlice; slice < range.BaseArraySlice + range.NumArraySlices; slice++)
			{
				wgpu::RenderPassDepthStencilAttachment attachment = {};
				attachment.view = native->GetView(wgpu::TextureViewDimension::e2D, Format::UNKNOWN, TextureSubresourceRange(mip, 1, slice, 1), false);
				attachment.depthLoadOp = clearDepth ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
				attachment.depthStoreOp = wgpu::StoreOp::Store;
				attachment.depthClearValue = depth;
				if (HasStencil(native->GetDesc().Format))
				{
					attachment.stencilLoadOp = clearStencil ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
					attachment.stencilStoreOp = wgpu::StoreOp::Store;
					attachment.stencilClearValue = stencil;
				}
				wgpu::RenderPassDescriptor pass = {};
				pass.label = "clear";
				pass.depthStencilAttachment = &attachment;
				m_Encoder.BeginRenderPass(&pass).End();
			}
		}
	}

	// ---- Copies and uploads

	// A region's place and size in a texture ("to the end" as numbers; compressed: in whole blocks, as WebGPU counts them)
	static wgpu::TexelCopyTextureInfo Place(const WebGPUTexture& texture, const TextureRegion& region)
	{
		wgpu::TexelCopyTextureInfo info = {};
		info.texture = texture.Get();
		info.mipLevel = region.MipLevel;
		const bool is3D = texture.GetDesc().Dimension == TextureDimension::Texture3D;
		info.origin = { region.X, region.Y, is3D ? region.Z : region.ArraySlice };
		return info;
	}

	static wgpu::Extent3D Size(const WebGPUTexture& texture, const TextureRegion& region)
	{
		const uint32_t block = GetFormatInfo(texture.GetDesc().Format).BlockSize;
		auto blocks = [block](uint32_t size) { return (size + block - 1) / block * block; };
		return { blocks(std::min(region.Width, texture.GetMipWidth(region.MipLevel) - region.X)), blocks(std::min(region.Height, texture.GetMipHeight(region.MipLevel) - region.Y)),
			std::min(region.Depth, texture.GetMipDepth(region.MipLevel) - region.Z) };
	}

	void WebGPUCommandList::CopyTexture(Texture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion)
	{
		if (!OutsidePasses("a texture copy"))
		{
			return;
		}
		const WebGPUTexture& from = *static_cast<WebGPUTexture*>(src);
		const WebGPUTexture& to = *static_cast<WebGPUTexture*>(dest);
		const wgpu::TexelCopyTextureInfo source = Place(from, srcRegion), destination = Place(to, destRegion);
		const wgpu::Extent3D a = Size(from, srcRegion), b = Size(to, destRegion);
		const wgpu::Extent3D size = { std::min(a.width, b.width), std::min(a.height, b.height), std::min(a.depthOrArrayLayers, b.depthOrArrayLayers) };
		m_Encoder.CopyTextureToTexture(&source, &destination, &size);
	}

	static wgpu::TexelCopyBufferInfo Place(const WebGPUStagingTexture& staging, const TextureRegion& region, const WebGPUStagingTexture::Place& place)
	{
		const FormatInfo& format = GetFormatInfo(staging.GetDesc().Format);
		wgpu::TexelCopyBufferInfo info = {};
		info.buffer = staging.GetBuffer()->Get();
		info.layout.offset = place.Offset + (uint64_t)region.Z * place.RowPitch * place.Rows + (uint64_t)(region.Y / format.BlockSize) * place.RowPitch +
			(uint64_t)(region.X / format.BlockSize) * format.BytesPerBlock;
		info.layout.bytesPerRow = place.RowPitch;
		info.layout.rowsPerImage = place.Rows;
		return info;
	}

	void WebGPUCommandList::CopyTexture(StagingTexture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion)
	{
		const WebGPUStagingTexture& staging = *static_cast<WebGPUStagingTexture*>(dest);
		const WebGPUTexture& from = *static_cast<WebGPUTexture*>(src);
		WebGPUStagingTexture::Place place;
		if (!OutsidePasses("a texture copy") || !staging.Locate(destRegion.MipLevel, destRegion.ArraySlice, place))
		{
			return;
		}
		wgpu::TexelCopyTextureInfo source = Place(from, srcRegion);
		source.aspect = HasDepth(from.GetDesc().Format) ? wgpu::TextureAspect::DepthOnly : wgpu::TextureAspect::All;
		const wgpu::TexelCopyBufferInfo destination = Place(staging, destRegion, place);
		const wgpu::Extent3D size = Size(from, srcRegion);
		m_Encoder.CopyTextureToBuffer(&source, &destination, &size);
		MarkForReadback(staging.GetBuffer());
	}

	void WebGPUCommandList::CopyTexture(Texture* dest, const TextureRegion& destRegion, StagingTexture* src, const TextureRegion& srcRegion)
	{
		const WebGPUStagingTexture& staging = *static_cast<WebGPUStagingTexture*>(src);
		const WebGPUTexture& to = *static_cast<WebGPUTexture*>(dest);
		WebGPUStagingTexture::Place place;
		if (!OutsidePasses("a texture copy") || !staging.Locate(srcRegion.MipLevel, srcRegion.ArraySlice, place))
		{
			return;
		}
		const wgpu::TexelCopyBufferInfo source = Place(staging, srcRegion, place);
		const wgpu::TexelCopyTextureInfo destination = Place(to, destRegion);
		const wgpu::Extent3D size = Size(to, destRegion);
		m_Encoder.CopyBufferToTexture(&source, &destination, &size);
	}

	void WebGPUCommandList::WriteTexture(Texture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch)
	{
		const WebGPUTexture& to = *static_cast<WebGPUTexture*>(dest);
		const FormatInfo& format = GetFormatInfo(to.GetDesc().Format);
		if (!OutsidePasses("a texture upload"))
		{
			return;
		}
		TextureRegion region;
		region.MipLevel = mipLevel;
		region.ArraySlice = arraySlice;
		const wgpu::Extent3D size = Size(to, region);
		const uint32_t rows = size.height / format.BlockSize;
		const size_t rowBytes = (size_t)(size.width / format.BlockSize) * format.BytesPerBlock;
		const uint32_t pitch = (uint32_t)(rowBytes + 255) & ~255u;
		const Upload upload = Allocate((uint64_t)pitch * rows * size.depthOrArrayLayers);
		depthPitch = depthPitch == 0 ? rowPitch * rows : depthPitch;
		for (uint32_t z = 0; z < size.depthOrArrayLayers; z++)
		{
			if (rowPitch == pitch)
			{
				memcpy(upload.Data + (size_t)z * rows * pitch, (const uint8_t*)data + z * depthPitch, (size_t)pitch * (rows - 1) + rowBytes);
				continue;
			}
			for (uint32_t row = 0; row < rows; row++)
			{
				memcpy(upload.Data + ((size_t)z * rows + row) * pitch, (const uint8_t*)data + z * depthPitch + row * rowPitch, rowBytes);
			}
		}
		wgpu::TexelCopyBufferInfo source = {};
		source.buffer = upload.Chunk->Buffer;
		source.layout.offset = upload.Offset;
		source.layout.bytesPerRow = pitch;
		source.layout.rowsPerImage = rows;
		const wgpu::TexelCopyTextureInfo destination = Place(to, region);
		m_Encoder.CopyBufferToTexture(&source, &destination, &size);
	}

	void WebGPUCommandList::ResolveTexture(Texture* dest, const TextureSubresourceRange& destSubresources, Texture* src, const TextureSubresourceRange& srcSubresources)
	{
		if (!OutsidePasses("a texture resolve"))
		{
			return;
		}
		WebGPUTexture* from = static_cast<WebGPUTexture*>(src);
		WebGPUTexture* to = static_cast<WebGPUTexture*>(dest);
		wgpu::RenderPassColorAttachment attachment = {};
		attachment.view = from->GetView(wgpu::TextureViewDimension::e2D, Format::UNKNOWN, TextureSubresourceRange(0, 1, srcSubresources.BaseArraySlice, 1), false);
		attachment.resolveTarget = to->GetView(wgpu::TextureViewDimension::e2D, Format::UNKNOWN, TextureSubresourceRange(destSubresources.BaseMipLevel, 1, destSubresources.BaseArraySlice, 1), false);
		attachment.loadOp = wgpu::LoadOp::Load;
		attachment.storeOp = wgpu::StoreOp::Store;
		wgpu::RenderPassDescriptor pass = {};
		pass.label = "resolve";
		pass.colorAttachmentCount = 1;
		pass.colorAttachments = &attachment;
		m_Encoder.BeginRenderPass(&pass).End();
	}

	void WebGPUCommandList::GenerateMips(Texture* texture)
	{
		WebGPUTexture* native = static_cast<WebGPUTexture*>(texture);
		const TextureDesc& desc = native->GetDesc();
		const FormatSupport support = m_Device.QueryFormatSupport(desc.Format);
		if (!OutsidePasses("a mip chain"))
		{
			return;
		}
		if (!Any(support & FormatSupport::RenderTarget) || !Any(support & FormatSupport::ShaderSample) || desc.Dimension == TextureDimension::Texture3D || !desc.IsShaderResource)
		{
			Log::GetLogger()->error("RHI WebGPU: no mip chain for texture '{0}' ({1})", desc.DebugName, GetFormatInfo(desc.Format).Name);
			return;
		}
		const wgpu::RenderPipeline& pipeline = m_Device.GetMipPipeline(ConvertFormat(desc.Format));
		for (uint32_t slice = 0; slice < desc.ArraySize; slice++)
		{
			for (uint32_t mip = 1; mip < desc.MipLevels; mip++)
			{
				wgpu::BindGroupEntry entries[2] = {};
				entries[0].binding = 0;
				entries[0].textureView = native->GetView(wgpu::TextureViewDimension::e2D, Format::UNKNOWN, TextureSubresourceRange(mip - 1, 1, slice, 1), false);
				entries[1].binding = 1;
				entries[1].sampler = m_Device.GetLinearSampler();
				wgpu::BindGroupDescriptor groupDesc = {};
				groupDesc.layout = pipeline.GetBindGroupLayout(0);
				groupDesc.entryCount = 2;
				groupDesc.entries = entries;
				wgpu::RenderPassColorAttachment attachment = {};
				attachment.view = native->GetView(wgpu::TextureViewDimension::e2D, Format::UNKNOWN, TextureSubresourceRange(mip, 1, slice, 1), false);
				attachment.loadOp = wgpu::LoadOp::Clear;
				attachment.storeOp = wgpu::StoreOp::Store;
				wgpu::RenderPassDescriptor passDesc = {};
				passDesc.label = "mip chain";
				passDesc.colorAttachmentCount = 1;
				passDesc.colorAttachments = &attachment;
				wgpu::RenderPassEncoder pass = m_Encoder.BeginRenderPass(&passDesc);
				pass.SetPipeline(pipeline);
				pass.SetBindGroup(0, m_Device.Get().CreateBindGroup(&groupDesc));
				pass.Draw(3);
				pass.End();
			}
		}
	}

	void WebGPUCommandList::WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes)
	{
		WebGPUBuffer* native = static_cast<WebGPUBuffer*>(buffer);
		if (byteSize == 0 || !OutsidePasses("a buffer write"))
		{
			return;
		}
		if (destOffsetBytes + byteSize > native->GetSize() || destOffsetBytes % 4 != 0 || (byteSize % 4 != 0 && destOffsetBytes + byteSize != native->GetDesc().ByteSize))
		{
			Log::GetLogger()->error("RHI WebGPU: {0} bytes at {1} into buffer '{2}' of {3}: copies are in steps of 4 bytes", byteSize, destOffsetBytes, native->GetDesc().DebugName, native->GetSize());
			return;
		}
		const uint64_t size = ((uint64_t)byteSize + 3) & ~3ull;
		const Upload upload = Allocate(size);
		memcpy(upload.Data, data, byteSize);
		m_Encoder.CopyBufferToBuffer(upload.Chunk->Buffer, upload.Offset, native->Get(), destOffsetBytes, size);
		if (native->GetDesc().CpuAccess == CpuAccess::Write)
		{
			memcpy(native->Shadow.data() + destOffsetBytes, data, byteSize);   // (or the next UnmapBuffer would undo it)
			if (!native->Sent.empty())
			{
				memcpy(native->Sent.data() + destOffsetBytes, data, byteSize);
			}
		}
		MarkForReadback(buffer);
	}

	void WebGPUCommandList::ClearBufferUInt(Buffer* buffer, uint32_t clearValue, BufferRange range)
	{
		WebGPUBuffer* native = static_cast<WebGPUBuffer*>(buffer);
		if (!OutsidePasses("a buffer clear"))
		{
			return;
		}
		uint64_t offset = range.ByteOffset, left = range.ByteSize == 0 ? native->GetSize() - range.ByteOffset : range.ByteSize;
		if (clearValue == 0)
		{
			m_Encoder.ClearBuffer(native->Get(), offset, left);
			MarkForReadback(buffer);
			return;
		}
		// WebGPU clears to zero only: another value is copied from the upload memory, piece by piece from the same one
		const uint64_t piece = std::min<uint64_t>(left, 256 * 1024);
		const Upload upload = Allocate(piece);
		std::fill_n((uint32_t*)upload.Data, piece / 4, clearValue);
		for (; left > 0; offset += piece)
		{
			const uint64_t size = std::min(left, piece);
			m_Encoder.CopyBufferToBuffer(upload.Chunk->Buffer, upload.Offset, native->Get(), offset, size);
			left -= size;
		}
		MarkForReadback(buffer);
	}

	void WebGPUCommandList::CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes)
	{
		if (!OutsidePasses("a buffer copy"))
		{
			return;
		}
		m_Encoder.CopyBufferToBuffer(static_cast<WebGPUBuffer*>(src)->Get(), srcOffsetBytes, static_cast<WebGPUBuffer*>(dest)->Get(), destOffsetBytes, (dataSizeBytes + 3) & ~3ull);
		MarkForReadback(dest);
	}

	// ---- Render passes

	void WebGPUCommandList::BeginRenderPass(const RenderPassDesc& desc)
	{
		if (!OutsidePasses("a render pass"))
		{
			return;
		}
		auto load = [](LoadOp op) { return op == LoadOp::Load ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear; };
		auto store = [](StoreOp op) { return op == StoreOp::Store ? wgpu::StoreOp::Store : wgpu::StoreOp::Discard; };
		auto view = [this](const FramebufferAttachment& attachment)
		{
			WebGPUTexture* texture = static_cast<WebGPUTexture*>(attachment.Texture);
			const TextureSubresourceRange range = texture->Resolve(attachment.Subresources);
			m_PassWidth = texture->GetMipWidth(range.BaseMipLevel);
			m_PassHeight = texture->GetMipHeight(range.BaseMipLevel);
			return texture->GetView(wgpu::TextureViewDimension::e2D, attachment.Format, TextureSubresourceRange(range.BaseMipLevel, 1, range.BaseArraySlice, 1), false);
		};
		std::vector<wgpu::RenderPassColorAttachment> colors;
		for (const RenderPassDesc::ColorTarget& target : desc.ColorTargets)
		{
			wgpu::RenderPassColorAttachment attachment = {};
			if (target.Attachment.Valid())
			{
				if (target.Resolve.Valid())
				{
					attachment.resolveTarget = view(target.Resolve);
				}
				attachment.view = view(target.Attachment);
				attachment.loadOp = load(target.Load);
				attachment.storeOp = store(target.Store);
				attachment.clearValue = { target.ClearColor.R, target.ClearColor.G, target.ClearColor.B, target.ClearColor.A };
			}
			colors.push_back(attachment);
		}
		wgpu::RenderPassDepthStencilAttachment depth = {};
		wgpu::RenderPassDescriptor pass = {};
		pass.label = desc.DebugName.c_str();
		pass.colorAttachmentCount = colors.size();
		pass.colorAttachments = colors.data();
		if (desc.Depth.Attachment.Valid())
		{
			depth.view = view(desc.Depth.Attachment);
			const bool stencil = HasStencil(desc.Depth.Attachment.Texture->GetDesc().Format);
			depth.depthClearValue = desc.Depth.ClearDepth;
			depth.stencilClearValue = desc.Depth.ClearStencil;
			if (desc.Depth.Attachment.IsReadOnly)
			{
				depth.depthReadOnly = true;
				depth.stencilReadOnly = stencil;
			}
			else
			{
				depth.depthLoadOp = load(desc.Depth.DepthLoad);
				depth.depthStoreOp = store(desc.Depth.DepthStore);
				if (stencil)
				{
					depth.stencilLoadOp = load(desc.Depth.StencilLoad);
					depth.stencilStoreOp = store(desc.Depth.StencilStore);
				}
			}
			pass.depthStencilAttachment = &depth;
		}
		m_RenderPass = m_Encoder.BeginRenderPass(&pass);
		ClearState();
	}

	void WebGPUCommandList::EndRenderPass()
	{
		if (m_RenderPass)
		{
			m_RenderPass.End();
			m_RenderPass = nullptr;
		}
		ClearState();
	}

	// ---- States

	void WebGPUCommandList::ClearState()
	{
		m_Graphics = {};
		m_Compute = {};
		m_BoundPipeline = nullptr;
		m_BoundGroups = {};
		m_ViewportBound = m_ScissorBound = false;
		m_BoundBlend = {};      // (a pass begins with them zero)
		m_BoundStencil = 0;
	}

	void WebGPUCommandList::SetDrawConstants(const void* data, size_t byteSize)
	{
		if (byteSize > MaxDrawConstantsSize)
		{
			Log::GetLogger()->error("RHI WebGPU: {0} bytes of draw constants (at most {1})", byteSize, MaxDrawConstantsSize);
			return;
		}
		memcpy(m_Constants, data, byteSize);
		m_ConstantsChanged = true;
	}

	void WebGPUCommandList::SetConstants()
	{
		if (m_ConstantsChanged || !m_ConstantsPlace.Chunk)
		{
			m_ConstantsPlace = Allocate(MaxDrawConstantsSize);
			memcpy(m_ConstantsPlace.Data, m_Constants, MaxDrawConstantsSize);
			m_ConstantsChanged = false;
		}
	}

	template<typename Pass>
	void WebGPUCommandList::BindSets(const Pass& pass, const PipelineGroups& groups)
	{
		const std::vector<BindingSet*>& sets = m_RenderPass ? m_Graphics.Bindings : m_Compute.Bindings;
		for (uint32_t index = 0; index < MaxBindingLayouts; index++)
		{
			const GroupLayout* layout = groups.Groups[index];
			if (!layout)
			{
				continue;
			}
			if (layout->HasDrawConstants)
			{
				SetConstants();
			}
			WebGPUBindingSet* set = nullptr;
			for (BindingSet* candidate : sets)
			{
				if (candidate && candidate->GetLayout()->GetDesc()->RegisterSpace == index)
				{
					set = static_cast<WebGPUBindingSet*>(candidate);
				}
			}
			const wgpu::BindGroup* group = nullptr;
			if (layout->HasDrawConstants && layout->Entries.size() == 1)
			{
				group = &m_Device.GetConstantsGroup(*layout, *m_ConstantsPlace.Chunk);
			}
			else if (set)
			{
				group = &set->GetBindGroup(m_Device, *layout, layout->HasDrawConstants ? m_ConstantsPlace.Chunk->Buffer : wgpu::Buffer(), layout->HasDrawConstants ? m_ConstantsPlace.Chunk->Id : 0);
			}
			if (!group || !*group)
			{
				Log::GetLogger()->error("RHI WebGPU: a draw or dispatch without its binding set {0} ('{1}')", index, m_Params.DebugName);
				continue;
			}
			const uint32_t offset = layout->HasDrawConstants ? (uint32_t)m_ConstantsPlace.Offset : 0;
			const std::pair<const void*, uint32_t> wanted(group->Get(), offset);
			if (m_BoundGroups[index] != wanted)
			{
				m_BoundGroups[index] = wanted;
				pass.SetBindGroup(index, *group, layout->HasDrawConstants ? 1 : 0, &offset);
			}
		}
	}

	void WebGPUCommandList::SetGraphicsState(const GraphicsState& state)
	{
		if (!m_RenderPass || !state.Pipeline)
		{
			Log::GetLogger()->error("RHI WebGPU: SetGraphicsState outside a render pass or without a pipeline ('{0}')", m_Params.DebugName);
			return;
		}
		WebGPUGraphicsPipeline* pipeline = static_cast<WebGPUGraphicsPipeline*>(state.Pipeline);

		bool flipped = false;
		if (!state.Viewport.Viewports.empty())
		{
			const Viewport& v = state.Viewport.Viewports[0];
			flipped = v.MinY > v.MaxY;
			const std::array<float, 6> wanted = { v.MinX, std::min(v.MinY, v.MaxY), v.MaxX - v.MinX, std::abs(v.MaxY - v.MinY), v.MinZ, v.MaxZ };
			if (!m_ViewportBound || m_BoundViewport != wanted)
			{
				m_ViewportBound = true;
				m_BoundViewport = wanted;
				m_RenderPass.SetViewport(wanted[0], wanted[1], wanted[2], wanted[3], wanted[4], wanted[5]);
			}
		}
		std::array<uint32_t, 4> scissor = { 0, 0, m_PassWidth, m_PassHeight };
		if (pipeline->GetDesc().RenderState.RasterState.ScissorEnable && !state.Viewport.ScissorRects.empty())
		{
			const Rect& r = state.Viewport.ScissorRects[0];
			const uint32_t x = std::clamp(r.MinX, 0, (int32_t)m_PassWidth), y = std::clamp(r.MinY, 0, (int32_t)m_PassHeight);
			const uint32_t right = std::clamp(r.MaxX, (int32_t)x, (int32_t)m_PassWidth), bottom = std::clamp(r.MaxY, (int32_t)y, (int32_t)m_PassHeight);
			scissor = { x, y, right - x, bottom - y };
		}
		if (!m_ScissorBound || m_BoundScissor != scissor)
		{
			m_ScissorBound = true;
			m_BoundScissor = scissor;
			m_RenderPass.SetScissorRect(scissor[0], scissor[1], scissor[2], scissor[3]);
		}

		const wgpu::RenderPipeline& native = pipeline->Get(m_Device, flipped);
		if (!native)
		{
			m_Graphics.Pipeline = nullptr;   // (its error is logged; the draws are left out)
			return;
		}
		if (m_BoundPipeline != native.Get())
		{
			m_BoundPipeline = native.Get();
			m_RenderPass.SetPipeline(native);
		}
		for (size_t i = 0; i < state.VertexBuffers.size(); i++)
		{
			const VertexBufferBinding& binding = state.VertexBuffers[i];
			const bool same = i < m_Graphics.VertexBuffers.size() && m_Graphics.VertexBuffers[i].Buffer == binding.Buffer &&
				m_Graphics.VertexBuffers[i].Slot == binding.Slot && m_Graphics.VertexBuffers[i].Offset == binding.Offset;
			if (!same && binding.Buffer)
			{
				m_RenderPass.SetVertexBuffer(binding.Slot, static_cast<WebGPUBuffer*>(binding.Buffer)->Get(), binding.Offset);
			}
		}
		const IndexBufferBinding& index = state.IndexBuffer;
		if (index.Buffer && (m_Graphics.IndexBuffer.Buffer != index.Buffer || m_Graphics.IndexBuffer.Offset != index.Offset || m_Graphics.IndexBuffer.Format != index.Format))
		{
			m_RenderPass.SetIndexBuffer(static_cast<WebGPUBuffer*>(index.Buffer)->Get(), index.Format == Format::R16_UINT ? wgpu::IndexFormat::Uint16 : wgpu::IndexFormat::Uint32, index.Offset);
		}
		const std::array<float, 4> blend = { state.BlendConstantColor.R, state.BlendConstantColor.G, state.BlendConstantColor.B, state.BlendConstantColor.A };
		if (m_BoundBlend != blend)
		{
			m_BoundBlend = blend;
			const wgpu::Color color = { blend[0], blend[1], blend[2], blend[3] };
			m_RenderPass.SetBlendConstant(&color);
		}
		const DepthStencilState& depth = pipeline->GetDesc().RenderState.DepthStencilState;
		if (depth.StencilEnable)
		{
			const uint32_t reference = depth.DynamicStencilRef ? state.DynamicStencilRefValue : depth.StencilRefValue;
			if (m_BoundStencil != reference)
			{
				m_BoundStencil = reference;
				m_RenderPass.SetStencilReference(reference);
			}
		}
		// Copied last: until here it is the state before, which this one is compared with
		m_Graphics = state;
	}

	void WebGPUCommandList::Draw(const DrawArguments& args)
	{
		if (m_RenderPass && m_Graphics.Pipeline)
		{
			BindSets(m_RenderPass, static_cast<WebGPUGraphicsPipeline*>(m_Graphics.Pipeline)->GetGroups());
			m_RenderPass.Draw(args.VertexCount, args.InstanceCount, args.StartVertexLocation, args.StartInstanceLocation);
		}
	}

	void WebGPUCommandList::DrawIndexed(const DrawArguments& args)
	{
		if (m_RenderPass && m_Graphics.Pipeline)
		{
			BindSets(m_RenderPass, static_cast<WebGPUGraphicsPipeline*>(m_Graphics.Pipeline)->GetGroups());
			m_RenderPass.DrawIndexed(args.VertexCount, args.InstanceCount, args.StartIndexLocation, (int32_t)args.StartVertexLocation, args.StartInstanceLocation);
		}
	}

	void WebGPUCommandList::DrawIndirect(uint32_t offsetBytes, uint32_t drawCount)
	{
		if (m_RenderPass && m_Graphics.Pipeline && m_Graphics.IndirectParams)
		{
			BindSets(m_RenderPass, static_cast<WebGPUGraphicsPipeline*>(m_Graphics.Pipeline)->GetGroups());
			for (uint32_t i = 0; i < drawCount; i++)   // (no multi-draw in WebGPU)
			{
				m_RenderPass.DrawIndirect(static_cast<WebGPUBuffer*>(m_Graphics.IndirectParams)->Get(), offsetBytes + i * sizeof(DrawIndirectArguments));
			}
		}
	}

	void WebGPUCommandList::DrawIndexedIndirect(uint32_t offsetBytes, uint32_t drawCount)
	{
		if (m_RenderPass && m_Graphics.Pipeline && m_Graphics.IndirectParams)
		{
			BindSets(m_RenderPass, static_cast<WebGPUGraphicsPipeline*>(m_Graphics.Pipeline)->GetGroups());
			for (uint32_t i = 0; i < drawCount; i++)
			{
				m_RenderPass.DrawIndexedIndirect(static_cast<WebGPUBuffer*>(m_Graphics.IndirectParams)->Get(), offsetBytes + i * sizeof(DrawIndexedIndirectArguments));
			}
		}
	}

	void WebGPUCommandList::SetComputeState(const ComputeState& state)
	{
		if (m_RenderPass || !state.Pipeline)
		{
			Log::GetLogger()->error("RHI WebGPU: SetComputeState inside a render pass or without a pipeline ('{0}')", m_Params.DebugName);
			return;
		}
		if (!m_ComputePass)
		{
			m_ComputePass = m_Encoder.BeginComputePass();
			ClearState();
		}
		m_Compute = state;
		const wgpu::ComputePipeline& native = static_cast<WebGPUComputePipeline*>(state.Pipeline)->Get();
		if (m_BoundPipeline != native.Get())
		{
			m_BoundPipeline = native.Get();
			m_ComputePass.SetPipeline(native);
		}
		for (BindingSet* set : state.Bindings)
		{
			for (const BindingSetItem& item : set ? set->GetDesc()->Bindings : std::vector<BindingSetItem>())
			{
				if (item.Type == ResourceType::StorageBuffer && item.ResourceHandle)
				{
					MarkForReadback(static_cast<Buffer*>(item.ResourceHandle));
				}
			}
		}
	}

	void WebGPUCommandList::Dispatch(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ)
	{
		if (m_ComputePass && m_Compute.Pipeline)
		{
			BindSets(m_ComputePass, static_cast<WebGPUComputePipeline*>(m_Compute.Pipeline)->GetGroups());
			m_ComputePass.DispatchWorkgroups(groupsX, groupsY, groupsZ);
		}
	}

	void WebGPUCommandList::DispatchIndirect(uint32_t offsetBytes)
	{
		if (m_ComputePass && m_Compute.Pipeline && m_Compute.IndirectParams)
		{
			BindSets(m_ComputePass, static_cast<WebGPUComputePipeline*>(m_Compute.Pipeline)->GetGroups());
			m_ComputePass.DispatchWorkgroupsIndirect(static_cast<WebGPUBuffer*>(m_Compute.IndirectParams)->Get(), offsetBytes);
		}
	}

	// ---- Queries and markers

	void WebGPUCommandList::WriteTimestamp(const wgpu::QuerySet& queries, uint32_t index)
	{
		wgpu::PassTimestampWrites writes = {};
		writes.querySet = queries;
		(index == 0 ? writes.beginningOfPassWriteIndex : writes.endOfPassWriteIndex) = index;
		wgpu::ComputePassDescriptor desc = {};
		desc.label = "timestamp";
		desc.timestampWrites = &writes;
		m_Encoder.BeginComputePass(&desc).End();
	}

	void WebGPUCommandList::BeginTimerQuery(TimerQuery* query)
	{
		WebGPUTimerQuery* timer = static_cast<WebGPUTimerQuery*>(query);
		timer->Ended = false;
		timer->Begun = !m_RenderPass;   // (no timestamps inside a render pass: no time then)
		if (timer->Begun)
		{
			EndComputePass();
			WriteTimestamp(timer->Queries, 0);
		}
	}

	void WebGPUCommandList::EndTimerQuery(TimerQuery* query)
	{
		WebGPUTimerQuery* timer = static_cast<WebGPUTimerQuery*>(query);
		if (timer->Begun && !m_RenderPass)
		{
			EndComputePass();
			WriteTimestamp(timer->Queries, 1);
			m_Encoder.ResolveQuerySet(timer->Queries, 0, 2, static_cast<WebGPUBuffer*>(timer->Result.Get())->Get(), 0);
			MarkForReadback(timer->Result.Get());
			timer->Ended = true;
		}
	}

	void WebGPUCommandList::BeginMarker(const char* name)
	{
		if (m_RenderPass) m_RenderPass.PushDebugGroup(name);
		else { EndComputePass(); m_Encoder.PushDebugGroup(name); }
	}

	void WebGPUCommandList::EndMarker()
	{
		if (m_RenderPass) m_RenderPass.PopDebugGroup();
		else { EndComputePass(); m_Encoder.PopDebugGroup(); }
	}
}
