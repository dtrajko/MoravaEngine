#pragma once

#include "RHI/D3D12/D3D12Device.h"

#include <unordered_map>
#include <unordered_set>


namespace RHI::D3D12
{
	class D3D12CommandList final : public CommandList
	{
	public:
		D3D12CommandList(D3D12Device& device, const CommandListParameters& params) : m_Device(device), m_Params(params) {}
		~D3D12CommandList() override;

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

		void BuildBottomLevelAccelStructs(const rt::BottomLevelBuildDesc* builds, size_t numBuilds) override;
		void CompactBottomLevelAccelStructs() override;
		void BuildTopLevelAccelStruct(rt::AccelStruct* as, const rt::InstanceDesc* instances, size_t numInstances, rt::AccelStructBuildFlags buildFlags) override;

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

		void SetEnableAutomaticBarriers(bool enable) override { m_AutomaticBarriers = enable; }
		void BeginTrackingTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates stateBits) override;
		void BeginTrackingBufferState(Buffer* buffer, ResourceStates stateBits) override;
		void SetTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates stateBits) override;
		void SetBufferState(Buffer* buffer, ResourceStates stateBits) override;
		void SetAccelStructState(rt::AccelStruct* as, ResourceStates stateBits) override;
		void SetResourceStatesForBindingSet(BindingSet* bindingSet) override;
		void SetPermanentTextureState(Texture* texture, ResourceStates stateBits) override { SetTextureState(texture, AllSubresources, stateBits); } // (a texture keeps its state)
		void SetPermanentBufferState(Buffer* buffer, ResourceStates stateBits) override { SetBufferState(buffer, stateBits); }
		void CommitBarriers() override;
		ResourceStates GetTextureSubresourceState(Texture* texture, uint32_t arraySlice, uint32_t mipLevel) override;
		ResourceStates GetBufferState(Buffer* buffer) override;

		void ClearState() override;
		void BeginTimerQuery(TimerQuery* query) override;
		void EndTimerQuery(TimerQuery* query) override;
		void BeginPipelineStatisticsQuery(PipelineStatisticsQuery* query) override;
		void EndPipelineStatisticsQuery(PipelineStatisticsQuery* query) override;
		void BeginMarker(const char* name) override;
		void EndMarker() override;

	private:
		friend class D3D12Device; // Execute

		// A texture's subresources (by D3D12Texture::GetSubresource): the state this list first needs each in, and the state each is
		// in now. UnknownState: not used yet
		struct TrackedTexture
		{
			std::vector<D3D12_RESOURCE_STATES> First, Current;
			std::vector<ResourceStates> Named; // as the RHI names it
		};
		// A buffer begins in COMMON
		struct TrackedBuffer
		{
			D3D12_RESOURCE_STATES Current = D3D12_RESOURCE_STATE_COMMON;
			ResourceStates Named = ResourceStates::Unknown;
		};
		// Bytes for a CpuAccess::Write buffer: written when the GPU no longer reads it, before a list that does is submitted
		// (D3D12Device::MakeWrites)
		struct MappedWrite
		{
			D3D12Buffer* Buffer = nullptr; // (kept)
			uint64_t Offset = 0;
			size_t Start = 0, Size = 0;    // in m_WrittenBytes
		};
		struct PendingResolve
		{
			D3D12Texture* Source = nullptr;
			D3D12Texture* Dest = nullptr;
			TextureSubresourceRange SourceRange, DestRange;
		};
		struct Upload
		{
			ID3D12Resource* Resource = nullptr; // null: no memory
			uint64_t Offset = 0;
			uint8_t* Mapped = nullptr;
		};

		// The native list, begun at the first command that needs one
		ID3D12GraphicsCommandList4* List();
		bool HasWork() const { return m_Recording || !m_Writes.empty(); }
		void Keep(Resource* resource);
		void KeepRead(Buffer* buffer);              // (a vertex, index or arguments buffer: noted if the CPU writes it)
		void KeepSet(D3D12BindingSet* set);
		Upload AllocateUpload(uint64_t size, uint64_t alignment);
		bool CheckOutsideRenderPass(const char* what);

		TrackedTexture& Track(D3D12Texture* texture);
		void RequireTextureState(Texture* texture, const TextureSubresourceRange& subresources, ResourceStates state);
		void RequireBufferState(Buffer* buffer, ResourceStates state);
		// (D3D12AccelStruct.cpp)
		void RequireAccelStructState(rt::AccelStruct* as, ResourceStates state);
		void RequireBuildInput(Buffer* buffer);
		D3D12_GPU_VIRTUAL_ADDRESS GetScratch(uint64_t byteSize);    // 0: no memory
		void RequestCompactedSizes(const AccelStructSizesPtr& sizes, const std::vector<D3D12_GPU_VIRTUAL_ADDRESS>& structures);
		// A copy of a whole level, filled with one texel (textures that are neither targets nor storage)
		void FillLevels(D3D12Texture* texture, const TextureSubresourceRange& range, const uint8_t* texel, uint32_t texelSize);
		// Both descriptors a clear of storage needs; false: no room
		bool MakeClearViews(ID3D12Resource* resource, const D3D12_UNORDERED_ACCESS_VIEW_DESC& view, D3D12_GPU_DESCRIPTOR_HANDLE& shaders, D3D12_CPU_DESCRIPTOR_HANDLE& cpu);
		void CopyStaging(D3D12StagingTexture* staging, const TextureRegion& stagingRegion, Texture* texture, const TextureRegion& textureRegion, bool toTexture);
		void SetFirstVertex(uint32_t vertex, uint32_t instance);
		void SetBindings(const std::vector<BindingSet*>& bindings, const std::vector<BindingSet*>& before, const RootLayout& layout, bool compute);

		D3D12Device& m_Device;
		CommandListParameters m_Params;
		RecordingPtr m_Recording;
		HeldResources m_Held;
		std::unordered_set<Resource*> m_Kept;            // (m_Held.References, once each)
		std::unordered_set<D3D12Buffer*> m_WrittenBuffers; // the CpuAccess::Write ones this list reads
		std::vector<MappedWrite> m_Writes;
		std::vector<uint8_t> m_WrittenBytes;
		std::unordered_map<D3D12Texture*, TrackedTexture> m_Textures;
		std::unordered_map<D3D12Buffer*, TrackedBuffer> m_Buffers;
		std::unordered_map<rt::AccelStruct*, bool> m_AccelStructs; // built here (kept): written since the last barrier
		std::vector<D3D12_RESOURCE_BARRIER> m_Barriers;  // waiting for CommitBarriers
		bool m_AccelStructBarrier = false;               // one more, for all acceleration structures
		std::vector<PendingResolve> m_Resolves;          // at the render pass's end
		std::vector<QueryState*> m_Timers, m_Statistics; // ended in this list: resolved at Close, their submission set at the execution
		std::vector<AccelStructSizesPtr> m_CompactedSizes; // asked for in this list: their submission set at the execution
		BufferHandle m_Scratch;                          // the builds' working memory, kept from one recording to the next
		uint64_t m_ScratchUsed = 0;                      // by this recording
		bool m_Open = false;
		bool m_InRenderPass = false;
		bool m_AutomaticBarriers = false;

		// The state set (ClearState forgets it)
		D3D12GraphicsPipeline* m_GraphicsPipeline = nullptr;
		D3D12ComputePipeline* m_ComputePipeline = nullptr;
		const RootLayout* m_GraphicsLayout = nullptr;    // the root signatures set
		const RootLayout* m_ComputeLayout = nullptr;
		bool m_IsCompute = false;                        // the last state set: SetDrawConstants'
		std::vector<BindingSet*> m_GraphicsBindings, m_ComputeBindings;
		std::vector<VertexBufferBinding> m_VertexBuffers;
		IndexBufferBinding m_IndexBuffer;
		ViewportState m_Viewport;
		bool m_ViewportSet = false;
		float m_ClipY = 0.0f;                            // 0: not set
		uint32_t m_FirstVertex = ~0u, m_FirstInstance = ~0u;
		Buffer* m_IndirectParams = nullptr;
		Buffer* m_ComputeIndirectParams = nullptr;
	};
}
