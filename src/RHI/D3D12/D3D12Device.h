#pragma once

#include "RHI/D3D12/D3D12AccelStruct.h"
#include "RHI/D3D12/D3D12Pipeline.h"
#include "RHI/D3D12/D3D12Resources.h"
#include "RHI/D3D12/D3D12Swapchain.h"
#include "RHI/D3D12/D3D12RHI.h"

#include <deque>


namespace RHI::D3D12
{
	class D3D12CommandList;

	// A piece of memory the CPU writes and the GPU copies from
	struct UploadChunk
	{
		ComPtr<D3D12MA::Allocation> Allocation;
		ComPtr<ID3D12Resource> Resource;
		uint8_t* Mapped = nullptr;
		uint64_t Size = 0;
		uint64_t Used = 0;
	};
	using UploadChunkPtr = std::unique_ptr<UploadChunk>;

	// What commands are recorded into; used again when the GPU has run them
	struct Recording
	{
		ComPtr<ID3D12CommandAllocator> Allocator;
		ComPtr<ID3D12GraphicsCommandList4> List;
	};
	using RecordingPtr = std::unique_ptr<Recording>;

	// What the GPU still uses of a command list
	struct HeldResources
	{
		std::vector<RecordingPtr> Recordings;
		std::vector<ResourceHandle> References;
		std::vector<UploadChunkPtr> Chunks;
		std::vector<uint32_t> ShaderDescriptors;   // used once (the clears' and the mip chains')
		std::vector<uint32_t> ViewDescriptors;
	};

	class D3D12Device final : public Device
	{
	public:
		~D3D12Device() override;
		bool Init(const DeviceDesc& desc);

		RHI::GraphicsAPI GetGraphicsAPI() const override { return RHI::GraphicsAPI::D3D12; }
		const DeviceInfo& GetDeviceInfo() const override { return m_Info; }
		bool HasFeature(Feature feature) const override;
		const RHI::Limits& GetLimits() const override { return m_Limits; }
		FormatSupport GetFormatSupport(Format format) const override { return m_FormatSupport[(size_t)format < m_FormatSupport.size() ? (size_t)format : 0]; }
		NativeObject GetNativeObject(ObjectType) override { return NativeObject(); }
		Swapchain* GetSwapchain() override { return m_Swapchain.get(); }

		uint32_t GetFramesInFlight() const override { return m_FramesInFlight; }
		uint32_t GetFrameIndex() const override { return (uint32_t)(m_FrameNumber % m_FramesInFlight); }
		uint64_t GetFrameNumber() const override { return m_FrameNumber; }
		void RunGarbageCollection() override;
		double WaitForFrameSlot() override;

		TextureHandle CreateTexture(const TextureDesc& desc) override;
		StagingTextureHandle CreateStagingTexture(const TextureDesc& desc, CpuAccess cpuAccess) override;
		void* MapStagingTexture(StagingTexture* texture, const TextureRegion& region, CpuAccess cpuAccess, size_t* outRowPitch) override;
		void UnmapStagingTexture(StagingTexture*) override {}   // (mapped as long as it lives)
		BufferHandle CreateBuffer(const BufferDesc& desc) override;
		void* MapBuffer(Buffer* buffer, CpuAccess cpuAccess) override;
		void UnmapBuffer(Buffer*) override {}
		ShaderHandle CreateShader(const ShaderDesc& desc, const void* binary, size_t binarySize) override;
		SamplerHandle CreateSampler(const SamplerDesc& desc) override;
		VertexInputLayoutHandle CreateVertexInputLayout(const VertexAttributeDesc* attributes, uint32_t attributeCount, Shader* vertexShader) override;

		EventQueryHandle CreateEventQuery() override;
		void SetEventQuery(EventQuery* query, CommandQueue queue) override;
		bool PollEventQuery(EventQuery* query) override;
		void WaitEventQuery(EventQuery* query) override;
		void ResetEventQuery(EventQuery* query) override;
		TimerQueryHandle CreateTimerQuery() override;
		bool PollTimerQuery(TimerQuery* query) override;
		float GetTimerQueryTime(TimerQuery* query) override;
		void ResetTimerQuery(TimerQuery* query) override;
		PipelineStatisticsQueryHandle CreatePipelineStatisticsQuery() override;
		bool PollPipelineStatisticsQuery(PipelineStatisticsQuery* query, PipelineStatistics& statistics) override;
		void ResetPipelineStatisticsQuery(PipelineStatisticsQuery* query) override;

		GraphicsPipelineHandle CreateGraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& framebufferInfo) override;
		ComputePipelineHandle CreateComputePipeline(const ComputePipelineDesc& desc) override;
		BindingLayoutHandle CreateBindingLayout(const BindingLayoutDesc& desc) override;
		BindingLayoutHandle CreateBindlessLayout(const BindlessLayoutDesc& desc) override;
		BindingSetHandle CreateBindingSet(const BindingSetDesc& desc, BindingLayout* layout) override;
		BindlessTableHandle CreateBindlessTable(BindingLayout* layout) override;
		void ResizeBindlessTable(BindlessTable* table, uint32_t newSize, bool keepContents) override;
		bool WriteBindlessTable(BindlessTable* table, const BindingSetItem& item) override;
		rt::AccelStructHandle CreateAccelStruct(const rt::AccelStructDesc& desc) override;

		CommandListHandle CreateCommandList(const CommandListParameters& params) override;
		uint64_t ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue executionQueue) override;
		void WaitForIdle() override;
		void LoseForTest() override;

		// ---- For the backend's own files
		ID3D12Device5* GetDevice() const { return m_Device.Get(); }
		ID3D12CommandQueue* GetQueue() const { return m_Queue.Get(); }
		D3D12MA::Allocator* GetAllocator() const { return m_Allocator.Get(); }
		DescriptorHeap& GetShaderHeap() { return m_ShaderHeap; }     // what shaders see: every binding set's resources
		DescriptorHeap& GetViewHeap() { return m_ViewHeap; }         // (the views a clear needs a second time, outside the shaders' heap)
		DescriptorHeap& GetTargets() { return m_Targets; }
		DescriptorHeap& GetDepthTargets() { return m_DepthTargets; }
		SamplerTables& GetSamplerTables() { return m_SamplerTables; }
		RootLayouts& GetRootLayouts() { return m_RootLayouts; }
		QueryPool& GetTimers() { return m_Timers; }
		QueryPool& GetStatistics() { return m_Statistics; }
		AccelStructHeap& GetAccelStructHeap() { return m_AccelStructHeap; }
		AccelStructCompactions& GetCompactions() { return m_Compactions; }

		RecordingPtr AcquireRecording();
		UploadChunkPtr AcquireChunk(uint64_t size, uint64_t preferred); // null: no memory (logged)
		// The command list's recorded work to the queue, with the barriers it needs before it. Its submission's number
		uint64_t Execute(D3D12CommandList& commandList);

		uint64_t GetCompletedSubmission();
		void WaitForSubmission(uint64_t submission);
		// A present counts as a submission: waiting for the GPU waits for it too (the back buffers can go then)
		void SignalPresent();
		// False: failed (logged, once if the device is lost)
		bool CheckResult(HRESULT result, const char* what);
		void LogLostWork();

		// The pipeline that makes a mip level of a texture of this format, and its root signature: one table with the level before it
		ID3D12PipelineState* GetMipPipeline(DXGI_FORMAT target);
		ID3D12RootSignature* GetMipRootSignature() const { return m_MipRootSignature.Get(); }
		// A newer Windows wants a render pass to say that it only reads its depth; an older one doesn't know the flags
		bool HasReadOnlyPassFlags() const { return m_HasReadOnlyPassFlags; }
		enum class IndirectKind { Draw, DrawIndexed, Dispatch };
		ID3D12CommandSignature* GetIndirectSignature(IndirectKind kind);

		bool HasDebugLayer() const { return m_Messages != nullptr; }
		// The debug layer's messages so far, logged
		void PollMessages();
		uint64_t GetErrorCount() { PollMessages(); return m_Errors; }

	private:
		bool CreateNative(IDXGIAdapter1* adapter, bool validation);
		void FillFormatSupport();
		void Retire();
		// (With m_SubmitMutex) A list's writes into memory the GPU reads, before it is submitted; what can wait is left in m_PendingWrites
		void MakeWrites(D3D12CommandList& list);
		// Waits for the submission, then makes the pending writes into buffers the GPU no longer reads
		void MakePendingWrites(uint64_t submission);

		struct PendingWrite
		{
			BufferHandle Buffer;
			uint64_t Offset = 0;
			std::vector<uint8_t> Bytes;
		};
		struct Submission
		{
			uint64_t Number = 0;
			HeldResources Held;
		};

		ComPtr<ID3D12Device5> m_Device;
		ComPtr<ID3D12InfoQueue> m_Messages;
		ComPtr<ID3D12CommandQueue> m_Queue;
		ComPtr<ID3D12Fence> m_Fence;
		ComPtr<D3D12MA::Allocator> m_Allocator;
		DescriptorHeap m_ShaderHeap, m_ViewHeap, m_Targets, m_DepthTargets;
		SamplerTables m_SamplerTables;
		RootLayouts m_RootLayouts;
		QueryPool m_Timers, m_Statistics;
		AccelStructHeap m_AccelStructHeap;
		AccelStructCompactions m_Compactions;
		uint64_t m_TimestampFrequency = 1;
		std::unique_ptr<D3D12Swapchain> m_Swapchain; // null without a window

		DeviceInfo m_Info;
		RHI::Limits m_Limits;
		std::vector<FormatSupport> m_FormatSupport;
		uint32_t m_FramesInFlight = 1;
		uint64_t m_FrameNumber = 0;
		uint64_t m_SlotSubmissions[MaxFramesInFlight] = {};
		bool m_IsLost = false;
		bool m_HasReadOnlyPassFlags = false;
		bool m_RayTracing = false;                  // the GPU has it, and it isn't switched off (--without ray-tracing)

		std::recursive_mutex m_SubmitMutex;
		uint64_t m_LastSubmission = 0;
		std::deque<Submission> m_Submissions;       // the GPU may still run
		std::vector<PendingWrite> m_PendingWrites;  // the GPU still reads their buffers, no list submitted since does
		std::mutex m_PoolMutex;
		std::vector<RecordingPtr> m_FreeRecordings;
		std::vector<UploadChunkPtr> m_FreeChunks;
		uint64_t m_FreeChunkBytes = 0;
		uint64_t m_PendingChunkBytes = 0;           // (with m_SubmitMutex)

		std::mutex m_BuiltinMutex;
		ComPtr<ID3D12RootSignature> m_MipRootSignature;
		std::map<DXGI_FORMAT, ComPtr<ID3D12PipelineState>> m_MipPipelines;
		std::map<IndirectKind, ComPtr<ID3D12CommandSignature>> m_IndirectSignatures;

		std::mutex m_MessagesMutex;
		uint64_t m_Errors = 0;
	};
}
