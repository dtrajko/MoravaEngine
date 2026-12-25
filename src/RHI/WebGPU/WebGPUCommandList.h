#pragma once

#include "RHI/WebGPU/WebGPUDevice.h"

#include <map>


namespace RHI::WebGPU
{
	class WebGPUCommandList final : public CommandList
	{
	public:
		WebGPUCommandList(WebGPUDevice& device, const CommandListParameters& params) : m_Device(device), m_Params(params) {}
		~WebGPUCommandList() override;

		void Open() override;
		void Close() override;
		const CommandListParameters& GetDesc() const override { return m_Params; }

		void ClearTextureFloat(Texture* texture, TextureSubresourceRange subresources, const Color& clearColor) override;
		void ClearDepthStencilTexture(Texture* texture, TextureSubresourceRange subresources, bool clearDepth, float depth, bool clearStencil, uint8_t stencil) override;
		void ClearTextureUInt(Texture* texture, TextureSubresourceRange subresources, uint32_t clearColor) override;
		void CopyTexture(Texture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion) override;
		void CopyTexture(StagingTexture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion) override;
		void CopyTexture(Texture* dest, const TextureRegion& destRegion, StagingTexture* src, const TextureRegion& srcRegion) override;
		void WriteTexture(Texture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch) override;
		void ResolveTexture(Texture* dest, const TextureSubresourceRange& destSubresources, Texture* src, const TextureSubresourceRange& srcSubresources) override;
		void GenerateMips(Texture* texture) override;
		void WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes) override;
		void ClearBufferUInt(Buffer* buffer, uint32_t clearValue, BufferRange range) override;
		void CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes) override;

		void BuildBottomLevelAccelStructs(const rt::BottomLevelBuildDesc*, size_t) override {}
		void CompactBottomLevelAccelStructs() override {}
		void BuildTopLevelAccelStruct(rt::AccelStruct*, const rt::InstanceDesc*, size_t, rt::AccelStructBuildFlags) override {}

		void BeginRenderPass(const RenderPassDesc& desc) override;
		void EndRenderPass() override;
		void SetGraphicsState(const GraphicsState& state) override;
		void Draw(const DrawArguments& args) override;
		void DrawIndexed(const DrawArguments& args) override;
		void DrawIndirect(uint32_t offsetBytes, uint32_t drawCount) override;
		void DrawIndexedIndirect(uint32_t offsetBytes, uint32_t drawCount) override;
		void SetComputeState(const ComputeState& state) override;
		void Dispatch(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) override;
		void DispatchIndirect(uint32_t offsetBytes) override;
		void SetDrawConstants(const void* data, size_t byteSize) override;

		// Barriers: WebGPU makes them itself. The states are only remembered, for who asks
		void SetEnableAutomaticBarriers(bool) override {}
		void BeginTrackingTextureState(Texture* texture, TextureSubresourceRange, ResourceStates stateBits) override { m_States[texture] = stateBits; }
		void BeginTrackingBufferState(Buffer* buffer, ResourceStates stateBits) override { m_States[buffer] = stateBits; }
		void SetTextureState(Texture* texture, TextureSubresourceRange, ResourceStates stateBits) override { m_States[texture] = stateBits; }
		void SetBufferState(Buffer* buffer, ResourceStates stateBits) override { m_States[buffer] = stateBits; }
		void SetAccelStructState(rt::AccelStruct*, ResourceStates) override {}
		void SetResourceStatesForBindingSet(BindingSet*) override {}
		void SetPermanentTextureState(Texture* texture, ResourceStates stateBits) override { m_States[texture] = stateBits; }
		void SetPermanentBufferState(Buffer* buffer, ResourceStates stateBits) override { m_States[buffer] = stateBits; }
		void CommitBarriers() override {}
		ResourceStates GetTextureSubresourceState(Texture* texture, uint32_t, uint32_t) override { return GetState(texture, texture->GetDesc().InitialState); }
		ResourceStates GetBufferState(Buffer* buffer) override { return GetState(buffer, buffer->GetDesc().InitialState); }

		void ClearState() override;
		void BeginTimerQuery(TimerQuery* query) override;
		void EndTimerQuery(TimerQuery* query) override;
		void BeginPipelineStatisticsQuery(PipelineStatisticsQuery*) override {}
		void EndPipelineStatisticsQuery(PipelineStatisticsQuery*) override {}
		void BeginMarker(const char* name) override;
		void EndMarker() override;

		// ---- For the device, when it executes the list
		wgpu::CommandBuffer Commands;
		std::vector<UploadChunkPtr> Chunks;
		std::vector<Readback> Readbacks;

	private:
		// Memory of an upload chunk: where it is, and where the CPU writes it
		struct Upload
		{
			UploadChunk* Chunk = nullptr;
			uint64_t Offset = 0;
			uint8_t* Data = nullptr;
		};
		Upload Allocate(uint64_t size);
		// Copies and clears: outside passes (false inside a render pass: logged). Ends the compute pass
		bool OutsidePasses(const char* what);
		void EndComputePass();
		void WriteTimestamp(const wgpu::QuerySet& queries, uint32_t index);
		void MarkForReadback(Buffer* buffer);
		void ClearColor(Texture* texture, TextureSubresourceRange subresources, const wgpu::Color& color);
		void SetConstants();
		template<typename Pass> void BindSets(const Pass& pass, const PipelineGroups& groups);
		ResourceStates GetState(Resource* resource, ResourceStates initial) const { auto it = m_States.find(resource); return it == m_States.end() ? initial : it->second; }

		WebGPUDevice& m_Device;
		CommandListParameters m_Params;
		wgpu::CommandEncoder m_Encoder;
		wgpu::RenderPassEncoder m_RenderPass;
		wgpu::ComputePassEncoder m_ComputePass;
		uint32_t m_PassWidth = 0, m_PassHeight = 0;

		GraphicsState m_Graphics;
		ComputeState m_Compute;
		// What the pass has now, to leave out what a draw doesn't change
		std::array<float, 6> m_BoundViewport = {};
		std::array<uint32_t, 4> m_BoundScissor = {};
		std::array<float, 4> m_BoundBlend = {};
		uint32_t m_BoundStencil = 0;
		bool m_ViewportBound = false, m_ScissorBound = false;
		const void* m_BoundPipeline = nullptr;            // (WebGPU's: what the pass has now)
		std::array<std::pair<const void*, uint32_t>, MaxBindingLayouts> m_BoundGroups = {};   // (and the draw constants' offset)
		uint8_t m_Constants[MaxDrawConstantsSize] = {};
		bool m_ConstantsChanged = true;
		Upload m_ConstantsPlace;

		std::map<Resource*, ResourceStates> m_States;
		std::map<Buffer*, BufferHandle> m_ToRead;
	};
}
