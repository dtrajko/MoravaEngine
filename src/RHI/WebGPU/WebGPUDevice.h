#pragma once

#include "RHI/WebGPU/WebGPUPipeline.h"
#include "RHI/WebGPU/WebGPUPipelineCache.h"
#include "RHI/WebGPU/WebGPURHI.h"
#include "RHI/WebGPU/WebGPUSwapchain.h"

#include <set>


namespace RHI::WebGPU
{
	// Memory for uploads and draw constants. The CPU fills Data while command lists are recorded; when they are executed it
	// goes into Buffer by the queue, whose writes and submissions run in order: so a chunk is free again right after the
	// submission that uses it, without waiting for the GPU. A chunk for one large upload (a texture's level) is its Buffer's
	// own memory instead, mapped: nothing is copied twice, and it is used once
	struct UploadChunk
	{
		uint32_t Id = 0;                // (1 and up: the draw constants' bind groups are kept by it)
		wgpu::Buffer Buffer;
		std::vector<uint8_t> Data;      // (empty when Mapped)
		uint8_t* Mapped = nullptr;      // a large upload's: the Buffer's memory, until the submission
		uint64_t Size = 0;
		uint64_t Used = 0;

		uint8_t* GetData() { return Mapped ? Mapped : Data.data(); }
	};
	using UploadChunkPtr = std::unique_ptr<UploadChunk>;

	// The way back: a GPU buffer copied into a mappable one at a command list's end, mapped once the GPU is done
	struct Readback
	{
		BufferHandle Dest;
		wgpu::Buffer Staging;
		uint64_t Size = 0;
	};

	class WebGPUDevice final : public Device
	{
	public:
		bool Init(const DeviceDesc& desc);
		~WebGPUDevice() override;

		GraphicsAPI GetGraphicsAPI() const override { return GraphicsAPI::WEBGPU; }
		const DeviceInfo& GetDeviceInfo() const override { return m_Info; }
		bool HasFeature(Feature feature) const override;
		const Limits& GetLimits() const override { return m_Limits; }
		FormatSupport GetFormatSupport(Format format) const override;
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
		void UnmapStagingTexture(StagingTexture* texture) override;
		BufferHandle CreateBuffer(const BufferDesc& desc) override;
		void* MapBuffer(Buffer* buffer, CpuAccess cpuAccess) override;
		void UnmapBuffer(Buffer* buffer) override;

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
		PipelineStatisticsQueryHandle CreatePipelineStatisticsQuery() override { return nullptr; }
		bool PollPipelineStatisticsQuery(PipelineStatisticsQuery*, PipelineStatistics&) override { return false; }
		void ResetPipelineStatisticsQuery(PipelineStatisticsQuery*) override {}

		GraphicsPipelineHandle CreateGraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& framebufferInfo) override;
		ComputePipelineHandle CreateComputePipeline(const ComputePipelineDesc& desc) override;
		BindingLayoutHandle CreateBindingLayout(const BindingLayoutDesc& desc) override;
		BindingLayoutHandle CreateBindlessLayout(const BindlessLayoutDesc& desc) override;
		BindingSetHandle CreateBindingSet(const BindingSetDesc& desc, BindingLayout* layout) override;
		BindlessTableHandle CreateBindlessTable(BindingLayout*) override { return nullptr; }
		void ResizeBindlessTable(BindlessTable*, uint32_t, bool) override {}
		bool WriteBindlessTable(BindlessTable*, const BindingSetItem&) override { return false; }
		rt::AccelStructHandle CreateAccelStruct(const rt::AccelStructDesc&) override { return nullptr; }

		CommandListHandle CreateCommandList(const CommandListParameters& params) override;
		uint64_t ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue executionQueue) override;
		void WaitForIdle() override;
		void LoseForTest() override;

		// ---- For the backend
		const wgpu::Device& Get() const { return m_Device; }
		// Runs what makes a WebGPU object. False if WebGPU reported an error (logged): it gives an object even then, one that
		// does nothing
		template<typename F>
		bool Checked(F&& make)
		{
			const uint64_t errors = m_ErrorCount;
			make();
			Poll();
			return m_ErrorCount == errors;
		}
		uint64_t GetErrorCount() { Poll(); return m_ErrorCount; }
		void AddError() { m_ErrorCount++; }
		void Poll() { m_Instance.ProcessEvents(); }

		UploadChunkPtr AcquireChunk(uint64_t size);
		void ReleaseChunk(UploadChunkPtr chunk);
		wgpu::Buffer AcquireStaging(uint64_t size);

		const GroupLayout* GetGroupLayout(const std::vector<wgpu::BindGroupLayoutEntry>& entries);
		// The bind group of a layout that has only the draw constants
		const wgpu::BindGroup& GetConstantsGroup(const GroupLayout& layout, const UploadChunk& chunk);
		// A pass that draws one mip into the next (CommandList::GenerateMips)
		const wgpu::RenderPipeline& GetMipPipeline(wgpu::TextureFormat format);
		const wgpu::Sampler& GetLinearSampler() const { return m_LinearSampler; }

	private:
		void SendMapped(WebGPUBuffer& buffer);
		bool Has(wgpu::FeatureName feature) const { return m_Device.HasFeature(feature); }
		void Wait(wgpu::Future future);

		std::unique_ptr<PipelineCache> m_PipelineCache; // (null: none; the device calls it until it is destroyed)
		wgpu::Instance m_Instance;
		wgpu::Adapter m_Adapter;
		wgpu::Device m_Device;
		wgpu::Queue m_Queue;
		std::unique_ptr<WebGPUSwapchain> m_Swapchain;   // (null: no window)
		DeviceInfo m_Info;
		Limits m_Limits;
		uint64_t m_ErrorCount = 0;

		uint32_t m_FramesInFlight = 2;
		uint64_t m_FrameNumber = 0;
		wgpu::Future m_FrameDone[MaxFramesInFlight] = {};
		uint64_t m_Submissions = 0;
		std::multiset<uint64_t> m_ReadbacksOnTheirWay;   // by submission

		std::shared_ptr<MappedBuffers> m_Mapped = std::make_shared<MappedBuffers>();   // for writing

		std::vector<UploadChunkPtr> m_FreeChunks;
		uint32_t m_NextChunkId = 1;
		std::vector<std::pair<uint64_t, wgpu::Buffer>> m_FreeStaging;

		std::vector<std::unique_ptr<GroupLayout>> m_GroupLayouts;
		std::map<std::pair<uint32_t, uint32_t>, wgpu::BindGroup> m_ConstantsGroups;
		std::map<wgpu::TextureFormat, wgpu::RenderPipeline> m_MipPipelines;
		wgpu::ShaderModule m_MipShader;
		wgpu::Sampler m_LinearSampler;
	};
}
