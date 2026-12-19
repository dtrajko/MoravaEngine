#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include "H2M/Platform/Vulkan/VulkanDeviceH2M.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"

#include <atomic>
#include <mutex>
#include <vector>


namespace RHI::Vulkan
{
	class VulkanDevice final : public Device
	{
	public:
		VulkanDevice(const DeviceDesc& desc, H2M::RefH2M<H2M::VulkanDeviceH2M> contextDevice);
		~VulkanDevice() override;

		GraphicsAPI GetGraphicsAPI() const override { return GraphicsAPI::VULKAN; }
		const DeviceInfo& GetDeviceInfo() const override { return m_DeviceInfo; }
		const Limits& GetLimits() const override { return m_Limits; }
		bool QueryFeatureSupport(Feature feature) const override;
		FormatSupport QueryFormatSupport(Format format) const override;
		NativeObject GetNativeObject(ObjectType type) override;

		Swapchain* GetSwapchain() override { return nullptr; }          // (R2: the window's swapchain moves behind the RHI)
		ImGuiRenderer* GetImGuiRenderer() override { return nullptr; }  // (R2)

		uint32_t GetFramesInFlight() const override { return H2M::VulkanFrameSync::GetFramesInFlight(); }
		uint32_t GetFrameIndex() const override { return (uint32_t)(m_FrameNumber % GetFramesInFlight()); }
		uint64_t GetFrameNumber() const override { return m_FrameNumber; }

		void RunGarbageCollection() override;
		// A resource's last reference went (from any thread): freed by a later RunGarbageCollection
		void Release(Resource* resource);

		TextureHandle CreateTexture(const TextureDesc& desc) override;
		StagingTextureHandle CreateStagingTexture(const TextureDesc&, CpuAccess) override { NotYet("Device::CreateStagingTexture", "when a texture is read back"); return nullptr; }
		void* MapStagingTexture(StagingTexture*, const TextureRegion&, CpuAccess, size_t*) override { NotYet("Device::MapStagingTexture", "when a texture is read back"); return nullptr; }
		void UnmapStagingTexture(StagingTexture*) override {}

		BufferHandle CreateBuffer(const BufferDesc& desc) override;
		void* MapBuffer(Buffer* buffer, CpuAccess cpuAccess) override;
		void UnmapBuffer(Buffer*) override {} // (mapped as long as it lives)

		ShaderHandle CreateShader(const ShaderDesc&, const void*, size_t) override { NotYet("Device::CreateShader", "R2"); return nullptr; }
		SamplerHandle CreateSampler(const SamplerDesc& desc) override;
		VertexInputLayoutHandle CreateVertexInputLayout(const VertexAttributeDesc*, uint32_t, Shader*) override { NotYet("Device::CreateVertexInputLayout", "R2"); return nullptr; }

		EventQueryHandle CreateEventQuery() override { NotYet("Device::CreateEventQuery", "R2"); return nullptr; }
		void SetEventQuery(EventQuery*, CommandQueue) override {}
		bool PollEventQuery(EventQuery*) override { return true; }
		void WaitEventQuery(EventQuery*) override {}
		void ResetEventQuery(EventQuery*) override {}
		TimerQueryHandle CreateTimerQuery() override { NotYet("Device::CreateTimerQuery", "R2"); return nullptr; }
		bool PollTimerQuery(TimerQuery*) override { return false; }
		float GetTimerQueryTime(TimerQuery*) override { return 0.0f; }
		void ResetTimerQuery(TimerQuery*) override {}

		GraphicsPipelineHandle CreateGraphicsPipeline(const GraphicsPipelineDesc&, const FramebufferInfo&) override { NotYet("Device::CreateGraphicsPipeline", "R2"); return nullptr; }
		ComputePipelineHandle CreateComputePipeline(const ComputePipelineDesc&) override { NotYet("Device::CreateComputePipeline", "R2"); return nullptr; }
		BindingLayoutHandle CreateBindingLayout(const BindingLayoutDesc&) override { NotYet("Device::CreateBindingLayout", "R2"); return nullptr; }
		BindingLayoutHandle CreateBindlessLayout(const BindlessLayoutDesc&) override { NotYet("Device::CreateBindlessLayout", "R3"); return nullptr; }
		BindingSetHandle CreateBindingSet(const BindingSetDesc&, BindingLayout*) override { NotYet("Device::CreateBindingSet", "R2"); return nullptr; }
		BindlessTableHandle CreateBindlessTable(BindingLayout*) override { NotYet("Device::CreateBindlessTable", "R3"); return nullptr; }
		void ResizeBindlessTable(BindlessTable*, uint32_t, bool) override {}
		bool WriteBindlessTable(BindlessTable*, const BindingSetItem&) override { return false; }

		rt::AccelStructHandle CreateAccelStruct(const rt::AccelStructDesc&) override { NotYet("Device::CreateAccelStruct", "R4"); return nullptr; }

		CommandListHandle CreateCommandList(const CommandListParameters& params) override;
		uint64_t ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue executionQueue) override;
		void WaitForIdle() override { vkDeviceWaitIdle(m_Device); }

		// For the command lists
		VkCommandBuffer BeginCommandBuffer() { return m_H2MDevice->GetCommandBuffer(true); }
		// The stages a shader reads or writes a texture in (ray tracing is ray queries, in these stages: no ray tracing
		// pipelines)
		VkPipelineStageFlags GetShaderStages() const
		{
			return VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
		}
		void FreeCommandBuffer(VkCommandBuffer commandBuffer)
		{
			// A list closed and never executed: its recording ended (FlushCommandBuffer frees the executed ones)
			m_H2MDevice->FlushCommandBuffer(commandBuffer);
		}

	private:
		struct Released
		{
			Resource* Object;
			uint64_t FrameNumber;
		};

		// The Vulkan objects of a released resource, and the resource (each kind the garbage collection gets)
		static void Free(Resource* resource);

		DeviceDesc m_Desc;
		H2M::RefH2M<H2M::VulkanDeviceH2M> m_H2MDevice;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkPhysicalDevice m_PhysicalDevice = VK_NULL_HANDLE;
		DeviceInfo m_DeviceInfo;
		Limits m_Limits;
		bool m_RayTracing = false;
		bool m_TimerQueries = false;
		bool m_DepthClamp = false;
		bool m_Wireframe = false;
		bool m_MultiDrawIndirect = false;
		bool m_CompressionBC = false;

		std::atomic<uint64_t> m_FrameNumber{ 0 };
		uint64_t m_SubmissionNumber = 0;
		std::mutex m_ReleasedMutex;
		std::vector<Released> m_Released;
	};
}
