#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include "VulkanMemoryAllocator/vk_mem_alloc.h"

#include <utility>
#include <vector>


namespace RHI::Vulkan
{
	class VulkanDevice;

	class VulkanCommandList final : public CommandList
	{
	public:
		VulkanCommandList(VulkanDevice& device, const CommandListParameters& params) : m_Device(device), m_Params(params) {}
		~VulkanCommandList() override;

		void Open() override;
		void Close() override;
		const CommandListParameters& GetDesc() const override { return m_Params; }

		// The recorded work: Device::ExecuteCommandLists. After it has run, the staging buffers it read go at once
		VkCommandBuffer TakeCommandBuffer() { return std::exchange(m_CommandBuffer, VK_NULL_HANDLE); }
		void ReleaseStaging();

		void WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes) override;
		void ClearBufferUInt(Buffer* buffer, uint32_t clearValue) override;
		void CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes) override;

		void ClearTextureFloat(Texture*, TextureSubresourceRange, const Color&) override { NotYet("CommandList::ClearTextureFloat", "R2"); }
		void ClearDepthStencilTexture(Texture*, TextureSubresourceRange, bool, float, bool, uint8_t) override { NotYet("CommandList::ClearDepthStencilTexture", "R2"); }
		void ClearTextureUInt(Texture*, TextureSubresourceRange, uint32_t) override { NotYet("CommandList::ClearTextureUInt", "R2"); }
		void CopyTexture(Texture*, const TextureRegion&, Texture*, const TextureRegion&) override { NotYet("CommandList::CopyTexture", "R2"); }
		void CopyTexture(StagingTexture*, const TextureRegion&, Texture*, const TextureRegion&) override { NotYet("CommandList::CopyTexture (staging)", "when a texture is read back"); }
		void CopyTexture(Texture*, const TextureRegion&, StagingTexture*, const TextureRegion&) override { NotYet("CommandList::CopyTexture (staging)", "when a texture is read back"); }
		void WriteTexture(Texture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch) override;
		void ResolveTexture(Texture*, const TextureSubresourceRange&, Texture*, const TextureSubresourceRange&) override { NotYet("CommandList::ResolveTexture", "R2"); }
		void GenerateMips(Texture* texture) override;

		void BuildBottomLevelAccelStruct(rt::AccelStruct*, const rt::GeometryDesc*, size_t, rt::AccelStructBuildFlags) override { NotYet("CommandList::BuildBottomLevelAccelStruct", "R4"); }
		void BuildTopLevelAccelStruct(rt::AccelStruct*, const rt::InstanceDesc*, size_t, rt::AccelStructBuildFlags) override { NotYet("CommandList::BuildTopLevelAccelStruct", "R4"); }

		void BeginRenderPass(const RenderPassDesc&) override { NotYet("CommandList::BeginRenderPass", "R2"); }
		void EndRenderPass() override { NotYet("CommandList::EndRenderPass", "R2"); }
		void SetGraphicsState(const GraphicsState&) override { NotYet("CommandList::SetGraphicsState", "R2"); }
		void Draw(const DrawArguments&) override { NotYet("CommandList::Draw", "R2"); }
		void DrawIndexed(const DrawArguments&) override { NotYet("CommandList::DrawIndexed", "R2"); }
		void DrawIndirect(uint32_t, uint32_t) override { NotYet("CommandList::DrawIndirect", "R2"); }
		void DrawIndexedIndirect(uint32_t, uint32_t) override { NotYet("CommandList::DrawIndexedIndirect", "R2"); }
		void SetComputeState(const ComputeState&) override { NotYet("CommandList::SetComputeState", "R2"); }
		void Dispatch(uint32_t, uint32_t, uint32_t) override { NotYet("CommandList::Dispatch", "R2"); }
		void DispatchIndirect(uint32_t) override { NotYet("CommandList::DispatchIndirect", "R2"); }
		void SetDrawConstants(const void*, size_t) override { NotYet("CommandList::SetDrawConstants", "R2"); }

		void SetEnableAutomaticBarriers(bool enable) override { m_AutomaticBarriers = enable; }
		void BeginTrackingTextureState(Texture*, TextureSubresourceRange, ResourceStates) override { NotYet("CommandList::BeginTrackingTextureState", "R2"); }
		void BeginTrackingBufferState(Buffer*, ResourceStates) override { NotYet("CommandList::BeginTrackingBufferState", "R2"); }
		void SetTextureState(Texture*, TextureSubresourceRange, ResourceStates) override { NotYet("CommandList::SetTextureState", "R2"); }
		void SetBufferState(Buffer*, ResourceStates) override { NotYet("CommandList::SetBufferState", "R2"); }
		void SetAccelStructState(rt::AccelStruct*, ResourceStates) override { NotYet("CommandList::SetAccelStructState", "R4"); }
		void SetResourceStatesForBindingSet(BindingSet*) override { NotYet("CommandList::SetResourceStatesForBindingSet", "R2"); }
		void SetPermanentTextureState(Texture*, ResourceStates) override { NotYet("CommandList::SetPermanentTextureState", "R2"); }
		void SetPermanentBufferState(Buffer*, ResourceStates) override { NotYet("CommandList::SetPermanentBufferState", "R2"); }
		void CommitBarriers() override;
		ResourceStates GetTextureSubresourceState(Texture* texture, uint32_t arraySlice, uint32_t mipLevel) override;
		ResourceStates GetBufferState(Buffer*) override { return ResourceStates::Unknown; }

		void BeginTimerQuery(TimerQuery*) override { NotYet("CommandList::BeginTimerQuery", "R2"); }
		void EndTimerQuery(TimerQuery*) override { NotYet("CommandList::EndTimerQuery", "R2"); }
		void BeginMarker(const char*) override {}
		void EndMarker() override {}

	private:
		// The command buffer, begun at the first command that needs one (a list of writes into CPU visible buffers has none)
		VkCommandBuffer GetCommandBuffer();

		// An upload's staging buffer: written by the CPU, read by a copy in this list; destroyed once the list has run
		// (executing waits for the GPU now; R2's submits with the frame will hand them to the garbage collection)
		struct Staging
		{
			VkBuffer Buffer = VK_NULL_HANDLE;
			VmaAllocation Allocation = nullptr;
		};
		VkBuffer CreateStaging(size_t byteSize, void** mapped);

		// The states of the textures this list uses, a state per subresource (mip level, array slice). A texture the list
		// hasn't used yet starts in its initial state (KeepInitialState; R2 brings BeginTrackingTextureState), and goes back
		// to it at Close
		struct TrackedTexture
		{
			TextureHandle Texture;
			std::vector<ResourceStates> States; // [mip level * array slices + array slice]
		};
		TrackedTexture* Track(Texture* texture);
		void RequireTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates state);

		VulkanDevice& m_Device;
		CommandListParameters m_Params;
		VkCommandBuffer m_CommandBuffer = VK_NULL_HANDLE;
		std::vector<Staging> m_Staging;        // the uploads' staging buffers, until the list has executed
		std::vector<TrackedTexture> m_Textures;
		std::vector<VkImageMemoryBarrier> m_Barriers; // waiting for CommitBarriers
		VkPipelineStageFlags m_BarrierSrcStages = 0;
		VkPipelineStageFlags m_BarrierDstStages = 0;
		bool m_Open = false;
		bool m_Copied = false;                 // copies recorded: a barrier at Close makes them visible to later work
		bool m_AutomaticBarriers = false;
	};
}
