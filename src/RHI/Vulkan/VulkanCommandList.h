#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>


namespace RHI::Vulkan
{
	class VulkanDevice;
	class VulkanGraphicsPipeline;
	class VulkanStagingTexture;
	class VulkanComputePipeline;

	class VulkanCommandList final : public CommandList
	{
	public:
		VulkanCommandList(VulkanDevice& device, const CommandListParameters& params) : m_Device(device), m_Params(params) {}
		~VulkanCommandList() override;

		void Open() override;
		void Close() override;
		const CommandListParameters& GetDesc() const override { return m_Params; }

		// The command buffer it records into (begun now if it isn't yet): VulkanRHI.h's GetVkCommandBuffer, for the passes that
		// still record Vulkan commands themselves
		NativeObject GetNativeObject(ObjectType type) override;

		// Device::ExecuteCommandLists: the recorded work, ended, and what it used (kept until the GPU has run it)
		HeldResources TakeRecording();

		void WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes) override;
		void ClearBufferUInt(Buffer* buffer, uint32_t clearValue, BufferRange range = EntireBuffer) override;
		void CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes) override;

		void ClearTextureFloat(Texture* texture, TextureSubresourceRange subresources, const Color& clearColor) override;
		void ClearDepthStencilTexture(Texture* texture, TextureSubresourceRange subresources, bool clearDepth, float depth, bool clearStencil, uint8_t stencil) override;
		void ClearTextureUInt(Texture* texture, TextureSubresourceRange subresources, uint32_t clearColor) override;
		void CopyTexture(Texture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion) override;
		void CopyTexture(StagingTexture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion) override;
		void CopyTexture(Texture* dest, const TextureRegion& destRegion, StagingTexture* src, const TextureRegion& srcRegion) override;
		void WriteTexture(Texture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch) override;
		void ResolveTexture(Texture* dest, const TextureSubresourceRange& destSubresources, Texture* src, const TextureSubresourceRange& srcSubresources) override;
		void GenerateMips(Texture* texture) override;

		// (VulkanAccelStruct.cpp)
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
		void SetPermanentTextureState(Texture* texture, ResourceStates stateBits) override;
		void SetPermanentBufferState(Buffer* buffer, ResourceStates stateBits) override;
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
		// The command buffer, begun at the first command that needs one (a list of writes into CPU visible buffers has none)
		VkCommandBuffer GetCommandBuffer();
		// A reference kept until the GPU has run this list
		void Keep(Resource* resource);

		VkBuffer CreateStaging(size_t byteSize, void** mapped, VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT);

		// The states of the textures and buffers this list uses, a texture's per subresource (mip level, array slice). One
		// the list hasn't seen starts in its initial state (KeepInitialState), its permanent state, or the state
		// BeginTracking*State gives; a KeepInitialState one goes back to its initial state at Close
		struct TrackedTexture
		{
			TextureHandle Texture;
			std::vector<ResourceStates> States; // [mip level * array slices + array slice]
		};
		struct TrackedBuffer
		{
			BufferHandle Buffer;
			ResourceStates State = ResourceStates::Unknown;
		};
		TrackedTexture* Track(Texture* texture);
		TrackedBuffer* Track(Buffer* buffer, bool create = true);
		// discard: its contents don't matter (a render target cleared): from UNDEFINED, after the work before it is done
		void RequireTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates state, bool discard = false);
		void RequireBufferState(Buffer* buffer, ResourceStates state);
		// A structure's state: AccelStructRead when the list hasn't seen it. The barrier is a memory barrier (its memory may be
		// another one after a compaction)
		void RequireAccelStructState(rt::AccelStruct* as, ResourceStates state);
		// Working memory for a build, aligned as builds need it; not used again by this recording. 0: not made
		VkDeviceAddress GetScratch(uint64_t byteSize);
		// A copy into or out of a buffer: its state when it is tracked; else the copies are made visible at Close
		void PrepareBufferCopy(Buffer* buffer, ResourceStates state);
		// A copy between a texture's region and a staging texture's (toTexture: into the texture)
		void CopyStaging(VulkanStagingTexture* staging, const TextureRegion& stagingRegion, Texture* texture, const TextureRegion& textureRegion, bool toTexture);

		void BindDescriptorSets(VkPipelineBindPoint bindPoint, VkPipelineLayout layout, const std::vector<BindingSet*>& bindings);
		bool CheckOutsideRenderPass(const char* what);

		VulkanDevice& m_Device;
		CommandListParameters m_Params;
		VkCommandBuffer m_CommandBuffer = VK_NULL_HANDLE;
		HeldResources m_Held;                  // what this recording used
		std::unordered_set<Resource*> m_Kept;  // (m_Held.References' resources, once each)
		std::vector<TrackedTexture> m_Textures;
		std::vector<TrackedBuffer> m_Buffers;
		std::unordered_map<rt::AccelStruct*, ResourceStates> m_AccelStructs; // (kept by m_Held)
		BufferHandle m_Scratch;                // kept from one recording to the next: a list begins with a barrier after all before it
		uint64_t m_ScratchUsed = 0;            // by this recording
		std::vector<VkImageMemoryBarrier> m_ImageBarriers; // waiting for CommitBarriers
		std::vector<VkBufferMemoryBarrier> m_BufferBarriers;
		VkAccessFlags m_MemorySrcAccess = 0;   // the acceleration structures' (both 0: none)
		VkAccessFlags m_MemoryDstAccess = 0;
		VkPipelineStageFlags m_BarrierSrcStages = 0;
		VkPipelineStageFlags m_BarrierDstStages = 0;
		bool m_Open = false;
		bool m_Copied = false;                 // copies into untracked buffers: a barrier at Close makes them visible to later work
		bool m_HostReads = false;              // copies into a CpuAccess::Read buffer: made visible to the CPU at Close
		bool m_AutomaticBarriers = false;
		bool m_InRenderPass = false;

		// The state set (ClearState forgets it)
		VulkanGraphicsPipeline* m_GraphicsPipeline = nullptr;
		VulkanComputePipeline* m_ComputePipeline = nullptr;
		VkPipelineLayout m_DrawConstantsLayout = VK_NULL_HANDLE; // the last pipeline set's: SetDrawConstants'
		VkShaderStageFlags m_DrawConstantsStages = 0;
		uint32_t m_DrawConstantsSize = 0;
		std::vector<BindingSet*> m_GraphicsBindings, m_ComputeBindings;
		std::vector<VertexBufferBinding> m_VertexBuffers;
		IndexBufferBinding m_IndexBuffer;
		ViewportState m_Viewport;           // as last set (m_ViewportSet: since the pipeline was bound)
		bool m_ViewportSet = false;
		Buffer* m_IndirectParams = nullptr;
		Buffer* m_ComputeIndirectParams = nullptr;
	};
}
