#pragma once

#include "RHI/Vulkan/VulkanAccelStruct.h"
#include "RHI/Vulkan/VulkanBackend.h"
#include "RHI/Vulkan/VulkanPipeline.h"
#include "RHI/Vulkan/VulkanSwapchain.h"

#include "Platform/Vulkan/VulkanDevice.h"
#include "Platform/Vulkan/VulkanFrameSync.h"

#include <atomic>
#include <deque>
#include <mutex>
#include <vector>


namespace RHI::Vulkan
{
	class VulkanDevice final : public Device
	{
	public:
		VulkanDevice(const DeviceDesc& desc, ::Ref<::VulkanDevice> contextDevice);
		~VulkanDevice() override;

		GraphicsAPI GetGraphicsAPI() const override { return GraphicsAPI::VULKAN; }
		const DeviceInfo& GetDeviceInfo() const override { return m_DeviceInfo; }
		const Limits& GetLimits() const override { return m_Limits; }
		bool HasFeature(Feature feature) const override;
		FormatSupport GetFormatSupport(Format format) const override;
		NativeObject GetNativeObject(ObjectType type) override;

		Swapchain* GetSwapchain() override { return m_Swapchain.Get(); }

		uint32_t GetFramesInFlight() const override { return ::VulkanFrameSync::GetFramesInFlight(); }
		uint32_t GetFrameIndex() const override { return (uint32_t)(m_FrameNumber % GetFramesInFlight()); }
		uint64_t GetFrameNumber() const override { return m_FrameNumber; }

		void RunGarbageCollection() override;
		double WaitForFrameSlot() override;
		// A resource's last reference went (from any thread): freed by a later RunGarbageCollection
		void Release(Resource* resource);

		TextureHandle CreateTexture(const TextureDesc& desc) override;
		StagingTextureHandle CreateStagingTexture(const TextureDesc& desc, CpuAccess cpuAccess) override;
		void* MapStagingTexture(StagingTexture* texture, const TextureRegion& region, CpuAccess cpuAccess, size_t* outRowPitch) override;
		void UnmapStagingTexture(StagingTexture*) override {} // (mapped as long as it lives)

		BufferHandle CreateBuffer(const BufferDesc& desc) override;
		void* MapBuffer(Buffer* buffer, CpuAccess cpuAccess) override;
		void UnmapBuffer(Buffer*) override {} // (mapped as long as it lives)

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
		void ResizeBindlessTable(BindlessTable* table, uint32_t newSize, bool keepContents) override; // (made for its layout's MaxCapacity already)
		bool WriteBindlessTable(BindlessTable* table, const BindingSetItem& item) override;

		rt::AccelStructHandle CreateAccelStruct(const rt::AccelStructDesc& desc) override;

		CommandListHandle CreateCommandList(const CommandListParameters& params) override;
		uint64_t ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue executionQueue) override;
		void WaitForIdle() override;
		void LoseForTest() override;
		static void ReportIfLost(VkResult result, const char* what);

		// ---- For the command lists
		// A command buffer of the device's pool, begun
		VkCommandBuffer AllocateCommandBuffer();
		// A recording that was never executed: it runs now (submitted as ExecuteCommandLists would)
		void Run(HeldResources held) { Submit(std::move(held)); }
		VulkanRenderPasses& GetRenderPasses() { return m_RenderPasses; }
		// Attachments that aren't stored, nor count as written (VK_EXT_load_store_op_none)
		bool HasStoreOpNone() const { return m_StoreOpNone; }
		// The structures to compact once their builds are done (VulkanAccelStruct.h)
		VulkanCompactions& GetCompactions() { return m_Compactions; }
		uint64_t GetScratchAlignment() const { return m_ScratchAlignment; }

		// ---- The window's swapchain (CreateDevice, with DeviceDesc::WindowHandle)
		bool CreateSwapchain(void* window, const SwapchainDesc& desc);

		// ---- For the swapchain
		VkDevice GetVkDevice() const { return m_Device; }
		VkPhysicalDevice GetVkPhysicalDevice() const { return m_PhysicalDevice; }
		VkQueue GetQueue() const { return m_Queue; }
		uint32_t GetGraphicsQueueFamily() const;
		uint32_t GetQueueFamily() const;
		// The frame's end: signal (a binary semaphore: its presentation waits for it) after everything submitted so far; the
		// next frame in the next slot
		void SubmitFrameEnd(VkSemaphore signal);

	private:
		// Freed once the GPU has finished the submission (Submission: the last one when the garbage collection after its
		// release ran; the frame that may have used it was submitted by then)
		struct Released
		{
			Resource* Object;
			uint64_t Submission;
		};
		static constexpr uint64_t Unassigned = ~0ull;
		// A submission the GPU may still be running: what it used, freed once the timeline semaphore has its number
		struct Submission
		{
			uint64_t Number = 0;
			HeldResources Held;
		};

		// The work to the graphics queue, signaling the timeline semaphore with the submission's number (no waiting)
		uint64_t Submit(HeldResources held);
		// Frees what the submissions the GPU has finished used (waitForOldest: the oldest is waited for first)
		void RetireSubmissions(bool waitForOldest = false);
		uint64_t GetCompletedSubmission() const;
		void FreeHeld(HeldResources& held);

		// The Vulkan objects of a released resource, and the resource (each kind the garbage collection gets)
		static void Free(Resource* resource);

		DeviceDesc m_Desc;
		::Ref<::VulkanDevice> m_ContextDevice;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkPhysicalDevice m_PhysicalDevice = VK_NULL_HANDLE;
		VkQueue m_Queue = VK_NULL_HANDLE;
		DeviceInfo m_DeviceInfo;
		Limits m_Limits;
		float m_TimestampPeriod = 1.0f;  // nanoseconds a timestamp tick
		uint64_t m_TimestampMask = ~0ull;
		bool m_RayTracing = false;
		bool m_TimerQueries = false;
		bool m_DepthClamp = false;
		bool m_Wireframe = false;
		bool m_WideLines = false;
		bool m_MultiDrawIndirect = false;
		bool m_CubeArrays = false;
		bool m_PipelineStatistics = false;
		bool m_CompressionBC = false;
		bool m_CompressionASTC = false;
		bool m_StoreOpNone = false;
		uint64_t m_ScratchAlignment = 1;  // of an acceleration structure build's working memory

		VulkanRenderPasses m_RenderPasses;
		VulkanPipelineCache m_PipelineCache;
		VulkanCompactions m_Compactions;
		VkDescriptorSetLayout m_EmptySetLayout = VK_NULL_HANDLE;  // a pipeline's register space no binding layout has

		std::mutex m_CommandPoolMutex;
		VkCommandPool m_CommandPool = VK_NULL_HANDLE;
		VkSemaphore m_Timeline = VK_NULL_HANDLE;   // its value: the last submission the GPU has finished
		std::recursive_mutex m_SubmitMutex;
		uint64_t m_LastSubmission = 0;
		std::deque<Submission> m_Submissions;
		uint64_t m_PendingStagingBytes = 0;
		RefCountPtr<VulkanSwapchain> m_Swapchain;

		std::atomic<uint64_t> m_FrameNumber{ 0 };
		uint64_t m_SlotSubmissions[MaxFramesInFlight] = {}; // the last submission of the frame that used the slot last
		std::mutex m_ReleasedMutex;
		std::vector<Released> m_Released;
	};
}
