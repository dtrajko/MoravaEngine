#pragma once

#include "RHIPipeline.h"


/**
 * Recording the GPU's work (NVRHI's names; plan section 3.3). A CommandList is opened, records (copies, uploads, render
 * passes, dispatches, barriers), is closed and executed by the Device (ExecuteCommandList).
 *
 * Render passes are explicit (BeginRenderPass, EndRenderPass, with what each render target loads and stores: the GPU's
 * tile memory, and WebGPU's passes): draws only inside one; copies, clears, barriers and dispatches only outside. Inside,
 * the state for the draws is set as a whole (SetGraphicsState: the pipeline, binding sets, vertex and index buffers,
 * viewport) and the backend sends only what changed.
 *
 * Barriers: the command list knows the state each resource is in (BeginTrackingTextureState, or the state it was made
 * in); SetTextureState and SetBufferState say the next one, CommitBarriers records the barriers for the changes (Vulkan
 * and DirectX 12; WebGPU tracks the uses itself). For dispatches a command list can ask for automatic barriers
 * (SetEnableAutomaticBarriers, as the renderer's lists do): SetComputeState then puts its binding sets' resources into the
 * states the sets need. Draws have none: a render pass takes no barriers, so what its shaders read is put into its state
 * before the pass begins.
 */
namespace RHI
{
	enum class CommandQueue : uint8_t
	{
		Graphics,
		Compute,
		Copy,
	};

	struct CommandListParameters
	{
		CommandQueue QueueType = CommandQueue::Graphics;
		uint64_t UploadChunkSize = 64 * 1024;   // the pieces of the upload memory (WriteBuffer, WriteTexture)
		std::string DebugName;
	};

	// ---- Render passes

	// A texture (a mip and array slices of it) as a render target
	struct FramebufferAttachment
	{
		RHI::Texture* Texture = nullptr;
		TextureSubresourceRange Subresources = TextureSubresourceRange(0, 1, 0, 1);
		RHI::Format Format = Format::UNKNOWN;  // UNKNOWN: the texture's own
		bool IsReadOnly = false;               // a depth target tested, not written, and sampled in the same pass

		bool Valid() const { return Texture != nullptr; }
	};

	struct RenderPassDesc
	{
		struct ColorTarget
		{
			FramebufferAttachment Attachment;
			LoadOp Load = LoadOp::Clear;
			StoreOp Store = StoreOp::Store;
			Color ClearColor;
			FramebufferAttachment Resolve;     // (a multisampled target: resolved into this at the end)
		};

		struct DepthTarget
		{
			FramebufferAttachment Attachment;  // Texture null: none
			LoadOp DepthLoad = LoadOp::Clear;
			StoreOp DepthStore = StoreOp::Store;
			float ClearDepth = 1.0f;
			LoadOp StencilLoad = LoadOp::DontCare;
			StoreOp StencilStore = StoreOp::DontCare;
			uint8_t ClearStencil = 0;
		};

		std::vector<ColorTarget> ColorTargets;   // at most MaxRenderTargets
		DepthTarget Depth;
		std::string DebugName;
	};

	// ---- The state of draws and dispatches

	struct VertexBufferBinding
	{
		RHI::Buffer* Buffer = nullptr;
		uint32_t Slot = 0;
		uint64_t Offset = 0;
	};

	struct IndexBufferBinding
	{
		RHI::Buffer* Buffer = nullptr;
		RHI::Format Format = Format::R32_UINT;  // R16_UINT or R32_UINT
		uint32_t Offset = 0;
	};

	struct ViewportState
	{
		std::vector<Viewport> Viewports;
		std::vector<Rect> ScissorRects;          // (RasterState::ScissorEnable)
	};

	struct GraphicsState
	{
		GraphicsPipeline* Pipeline = nullptr;
		std::vector<BindingSet*> Bindings;        // by register space, as the pipeline's binding layouts
		std::vector<VertexBufferBinding> VertexBuffers;
		IndexBufferBinding IndexBuffer;
		ViewportState Viewport;
		Color BlendConstantColor;
		uint8_t DynamicStencilRefValue = 0;
		float LineWidth = 1.0f;                   // pixels, of a pipeline that draws lines (a line list or strip, a wireframe): clamped to Limits::MaxLineWidth
		RHI::Buffer* IndirectParams = nullptr;    // DrawIndirect's and DrawIndexedIndirect's arguments
	};

	struct ComputeState
	{
		ComputePipeline* Pipeline = nullptr;
		std::vector<BindingSet*> Bindings;
		RHI::Buffer* IndirectParams = nullptr;    // DispatchIndirect's arguments
	};

	struct DrawArguments
	{
		uint32_t VertexCount = 0;                 // vertices, or indices (DrawIndexed)
		uint32_t InstanceCount = 1;
		uint32_t StartIndexLocation = 0;
		uint32_t StartVertexLocation = 0;
		uint32_t StartInstanceLocation = 0;
	};

	// The indirect arguments, as the GPU reads them from a buffer (the GPU-culled instances, later)
	struct DrawIndirectArguments
	{
		uint32_t VertexCount = 0;
		uint32_t InstanceCount = 1;
		uint32_t StartVertexLocation = 0;
		uint32_t StartInstanceLocation = 0;
	};

	struct DrawIndexedIndirectArguments
	{
		uint32_t IndexCount = 0;
		uint32_t InstanceCount = 1;
		uint32_t StartIndexLocation = 0;
		int32_t BaseVertexLocation = 0;
		uint32_t StartInstanceLocation = 0;
	};

	struct DispatchIndirectArguments
	{
		uint32_t GroupsX = 1;
		uint32_t GroupsY = 1;
		uint32_t GroupsZ = 1;
	};

	class CommandList : public Resource
	{
	public:
		virtual void Open() = 0;
		virtual void Close() = 0;
		virtual const CommandListParameters& GetDesc() const = 0;

		// ---- Outside render passes: clears, copies, uploads
		virtual void ClearTextureFloat(Texture* texture, TextureSubresourceRange subresources, const Color& clearColor) = 0;
		virtual void ClearDepthStencilTexture(Texture* texture, TextureSubresourceRange subresources, bool clearDepth, float depth, bool clearStencil, uint8_t stencil) = 0;
		virtual void ClearTextureUInt(Texture* texture, TextureSubresourceRange subresources, uint32_t clearColor) = 0;

		virtual void CopyTexture(Texture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion) = 0;
		virtual void CopyTexture(StagingTexture* dest, const TextureRegion& destRegion, Texture* src, const TextureRegion& srcRegion) = 0;
		virtual void CopyTexture(Texture* dest, const TextureRegion& destRegion, StagingTexture* src, const TextureRegion& srcRegion) = 0;
		// Texel data into a mip of an array slice, through the backend's upload memory
		virtual void WriteTexture(Texture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch = 0) = 0;
		virtual void ResolveTexture(Texture* dest, const TextureSubresourceRange& destSubresources, Texture* src, const TextureSubresourceRange& srcSubresources) = 0;
		// The mip chain made from mip 0 (Vulkan: blits; WebGPU and DirectX 12 have no blit: a compute pass the backend
		// brings). Not in NVRHI
		virtual void GenerateMips(Texture* texture) = 0;

		// Data into a buffer: by the GPU before the work recorded after it (a GPU-only buffer: through upload memory); a
		// CpuAccess::Write buffer is written once no frame in flight reads it any more (frames in flight)
		virtual void WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes = 0) = 0;
		// (range: not in NVRHI; its offset and size are multiples of 4)
		virtual void ClearBufferUInt(Buffer* buffer, uint32_t clearValue, BufferRange range = EntireBuffer) = 0;
		virtual void CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes) = 0;

		// Feature::RayTracingAccelStruct. Inputs in IsAccelStructBuildInput buffers (the caller puts one a shader wrote into
		// AccelStructBuildInput); scratch from the backend. A structure is in AccelStructRead between command lists: a build
		// puts it in AccelStructWrite; a top level build puts its instances' structures back in AccelStructRead, and so does
		// the binding set of a dispatch that traces against it (automatic barriers).
		// Many at once, which the GPU may build side by side (not in NVRHI, where a call builds one)
		virtual void BuildBottomLevelAccelStructs(const rt::BottomLevelBuildDesc* builds, size_t numBuilds) = 0;
		// The AllowCompaction structures whose builds the GPU has finished: each copied into memory of the size it needs. Once
		// a frame, before the frame's top level build (their addresses change; no waiting)
		virtual void CompactBottomLevelAccelStructs() = 0;
		// (The instances are copied; one without a BottomLevelAS is never hit)
		virtual void BuildTopLevelAccelStruct(rt::AccelStruct* as, const rt::InstanceDesc* instances, size_t numInstances,
			rt::AccelStructBuildFlags buildFlags = rt::AccelStructBuildFlags::None) = 0;

		// ---- Render passes and draws
		virtual void BeginRenderPass(const RenderPassDesc& desc) = 0;
		virtual void EndRenderPass() = 0;

		virtual void SetGraphicsState(const GraphicsState& state) = 0;
		virtual void Draw(const DrawArguments& args) = 0;
		virtual void DrawIndexed(const DrawArguments& args) = 0;
		virtual void DrawIndirect(uint32_t offsetBytes, uint32_t drawCount = 1) = 0;
		virtual void DrawIndexedIndirect(uint32_t offsetBytes, uint32_t drawCount = 1) = 0;

		// ---- Dispatches (outside render passes)
		virtual void SetComputeState(const ComputeState& state) = 0;
		virtual void Dispatch(uint32_t groupsX, uint32_t groupsY = 1, uint32_t groupsZ = 1) = 0;
		virtual void DispatchIndirect(uint32_t offsetBytes) = 0;

		// ---- The draw constants (the pipeline's DrawConstants item; plan section 3.2), for the draws or dispatches after
		virtual void SetDrawConstants(const void* data, size_t byteSize) = 0;
		template<typename T>
		void SetDrawConstants(const T& constants)
		{
			static_assert(sizeof(T) <= MaxDrawConstantsSize, "draw constants are at most 128 bytes");
			SetDrawConstants(&constants, sizeof(T));
		}

		// ---- Barriers (outside render passes)
		virtual void SetEnableAutomaticBarriers(bool enable) = 0;
		// The resource's state now, for one the command list hasn't seen
		virtual void BeginTrackingTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates stateBits) = 0;
		virtual void BeginTrackingBufferState(Buffer* buffer, ResourceStates stateBits) = 0;
		// The state for its next use
		virtual void SetTextureState(Texture* texture, TextureSubresourceRange subresources, ResourceStates stateBits) = 0;
		virtual void SetBufferState(Buffer* buffer, ResourceStates stateBits) = 0;
		virtual void SetAccelStructState(rt::AccelStruct* as, ResourceStates stateBits) = 0;
		// The states the binding set's resources need (its textures readable, its storage writable)
		virtual void SetResourceStatesForBindingSet(BindingSet* bindingSet) = 0;
		// The state it stays in from now on (a texture loaded once and only read after)
		virtual void SetPermanentTextureState(Texture* texture, ResourceStates stateBits) = 0;
		virtual void SetPermanentBufferState(Buffer* buffer, ResourceStates stateBits) = 0;
		virtual void CommitBarriers() = 0;
		virtual ResourceStates GetTextureSubresourceState(Texture* texture, uint32_t arraySlice, uint32_t mipLevel) = 0;
		virtual ResourceStates GetBufferState(Buffer* buffer) = 0;

		// ---- Anywhere
		// Forgets the state set (pipeline, binding sets, vertex and index buffers): the next SetGraphicsState or
		// SetComputeState sets all of it. After commands recorded around the RHI (the escape hatch, VulkanRHI.h)
		virtual void ClearState() = 0;
		virtual void BeginTimerQuery(TimerQuery* query) = 0;
		virtual void EndTimerQuery(TimerQuery* query) = 0;
		// (Not in NVRHI) Begun and ended in the same command list, both outside render passes or both in the same one
		virtual void BeginPipelineStatisticsQuery(PipelineStatisticsQuery* query) = 0;
		virtual void EndPipelineStatisticsQuery(PipelineStatisticsQuery* query) = 0;
		// Labels for RenderDoc, PIX, Nsight and the validation messages
		virtual void BeginMarker(const char* name) = 0;
		virtual void EndMarker() = 0;
	};
	using CommandListHandle = RefCountPtr<CommandList>;
}
