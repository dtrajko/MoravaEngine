#pragma once

#include "RHIPipeline.h"


/**
 * Recording the GPU's work (DRAFT, phase R0; plan section 3.3). One CommandList records a frame's work (or a part of it,
 * for recording on several threads later), then the Queue submits it.
 *
 * Its shape is WebGPU's, which the other two fit: work is recorded in passes. Draws only between BeginRenderPass and
 * EndRenderPass, dispatches only between BeginComputePass and EndComputePass, and copies, barriers and acceleration
 * structure builds only outside both. The render pass says its attachments when it begins.
 *
 * Barriers are explicit (Barrier): Vulkan and DirectX 12 need them, and the renderer knows best when a texture changes
 * from a render target to sampled; the WebGPU backend ignores them (it tracks the uses itself). A debug build checks each
 * use against the state its resource was last put in.
 */
namespace RHI
{
	// ---- Render passes

	struct ColorAttachment
	{
		TextureView* View = nullptr;
		TextureView* ResolveTarget = nullptr; // (multisampled: resolved into this at the end)
		LoadOp Load = LoadOp::Clear;
		StoreOp Store = StoreOp::Store;
		ClearColor Clear;
	};

	struct DepthStencilAttachment
	{
		TextureView* View = nullptr;
		LoadOp DepthLoad = LoadOp::Clear;
		StoreOp DepthStore = StoreOp::Store;
		float DepthClear = 1.0f;
		bool DepthReadOnly = false;  // tested, not written, and sampled in the same pass (ResourceState::DepthRead)
		LoadOp StencilLoad = LoadOp::DontCare;
		StoreOp StencilStore = StoreOp::Discard;
		uint8_t StencilClear = 0;
		bool StencilReadOnly = false;
	};

	struct RenderPassDesc
	{
		ColorAttachment Colors[MaxColorTargets];
		uint32_t ColorCount = 0;
		DepthStencilAttachment DepthStencil;  // View null: none
		QuerySet* Timestamps = nullptr;       // when set: a timestamp at its beginning (index) and end (index + 1)
		uint32_t TimestampIndex = 0;
		const char* DebugName = "";
	};

	struct ComputePassDesc
	{
		QuerySet* Timestamps = nullptr;
		uint32_t TimestampIndex = 0;
		const char* DebugName = "";
	};

	// ---- Barriers

	// A texture (its mips and layers, or all of it) or a buffer going from one state to the next. Before is the state it
	// is in (Undefined: its contents can go), so the backend needs no tracking of its own
	struct TextureBarrier
	{
		RHI::Texture* Texture = nullptr;
		ResourceState Before = ResourceState::Undefined;
		ResourceState After = ResourceState::ShaderRead;
		uint32_t BaseMip = 0;
		uint32_t MipCount = ~0u;
		uint32_t BaseLayer = 0;
		uint32_t LayerCount = ~0u;
	};

	struct BufferBarrier
	{
		RHI::Buffer* Buffer = nullptr;
		ResourceState Before = ResourceState::Common;
		ResourceState After = ResourceState::ShaderRead;
	};

	// ---- Copies

	struct TextureCopyLocation
	{
		RHI::Texture* Texture = nullptr;
		uint32_t Mip = 0;
		Origin3D Origin;
		TextureAspect Aspect = TextureAspect::All;
	};

	struct BufferTextureLayout
	{
		RHI::Buffer* Buffer = nullptr;
		uint64_t Offset = 0;
		uint32_t BytesPerRow = 0;  // (WebGPU: a multiple of 256 for copies between a buffer and a texture)
		uint32_t RowsPerImage = 0;
	};

	// ---- Indirect drawing (the GPU-culled instances, later)

	struct DrawIndexedIndirectArguments
	{
		uint32_t IndexCount;
		uint32_t InstanceCount;
		uint32_t FirstIndex;
		int32_t BaseVertex;
		uint32_t FirstInstance;
	};

	class CommandList : public Object
	{
	public:
		// ---- Outside the passes
		virtual void Barrier(const TextureBarrier* textures, uint32_t textureCount, const BufferBarrier* buffers = nullptr, uint32_t bufferCount = 0) = 0;
		void Barrier(const TextureBarrier& texture) { Barrier(&texture, 1); }
		void Barrier(const BufferBarrier& buffer) { Barrier(nullptr, 0, &buffer, 1); }

		virtual void CopyBufferToBuffer(Buffer* source, uint64_t sourceOffset, Buffer* destination, uint64_t destinationOffset, uint64_t size) = 0;
		virtual void CopyBufferToTexture(const BufferTextureLayout& source, const TextureCopyLocation& destination, const Extent3D& size) = 0;
		virtual void CopyTextureToBuffer(const TextureCopyLocation& source, const BufferTextureLayout& destination, const Extent3D& size) = 0;
		virtual void CopyTextureToTexture(const TextureCopyLocation& source, const TextureCopyLocation& destination, const Extent3D& size) = 0;
		virtual void ClearBuffer(Buffer* buffer, uint64_t offset = 0, uint64_t size = ~0ull) = 0;  // to zero
		// The mip chain made from mip 0 (Vulkan: blits; WebGPU and DirectX 12 have no blit: a compute pass the backend
		// brings). The texture ends in ShaderRead
		virtual void GenerateMips(Texture* texture, ResourceState before) = 0;

		// Capabilities::RayQuery. Inputs in AccelerationStructureInput buffers; scratch from the backend
		virtual void BuildBottomLevel(AccelerationStructure* structure, const AccelerationStructureTriangles* geometries, uint32_t count, bool update) = 0;
		virtual void BuildTopLevel(AccelerationStructure* structure, const AccelerationStructureInstance* instances, uint32_t count, bool update) = 0;

		// ---- Render passes
		virtual void BeginRenderPass(const RenderPassDesc& desc) = 0;
		virtual void EndRenderPass() = 0;

		virtual void SetRenderPipeline(RenderPipeline* pipeline) = 0;
		virtual void SetViewport(const Viewport& viewport) = 0;
		virtual void SetScissor(const ScissorRect& scissor) = 0;
		virtual void SetStencilReference(uint32_t reference) = 0;
		virtual void SetBlendConstant(const ClearColor& color) = 0;
		virtual void SetVertexBuffer(uint32_t slot, Buffer* buffer, uint64_t offset = 0) = 0;
		virtual void SetIndexBuffer(Buffer* buffer, IndexFormat format, uint64_t offset = 0) = 0;

		virtual void Draw(uint32_t vertexCount, uint32_t instanceCount = 1, uint32_t firstVertex = 0, uint32_t firstInstance = 0) = 0;
		virtual void DrawIndexed(uint32_t indexCount, uint32_t instanceCount = 1, uint32_t firstIndex = 0, int32_t baseVertex = 0, uint32_t firstInstance = 0) = 0;
		virtual void DrawIndexedIndirect(Buffer* arguments, uint64_t offset) = 0;

		// ---- Compute passes
		virtual void BeginComputePass(const ComputePassDesc& desc = ComputePassDesc()) = 0;
		virtual void EndComputePass() = 0;

		virtual void SetComputePipeline(ComputePipeline* pipeline) = 0;
		virtual void Dispatch(uint32_t groupsX, uint32_t groupsY = 1, uint32_t groupsZ = 1) = 0;
		virtual void DispatchIndirect(Buffer* arguments, uint64_t offset) = 0;

		// ---- In either kind of pass, after its pipeline is set
		// The group at index, its dynamic offsets in the order of its layout's entries that have them
		virtual void SetBindGroup(uint32_t index, BindGroup* group, const uint32_t* dynamicOffsets = nullptr, uint32_t dynamicOffsetCount = 0) = 0;
		// The draw constants (PipelineLayoutDesc::DrawConstantsSize; plan section 3.2), for the draws or dispatches after
		virtual void SetDrawConstants(const void* data, uint32_t size, uint32_t offset = 0) = 0;
		template<typename T>
		void SetDrawConstants(const T& constants)
		{
			static_assert(sizeof(T) <= MaxDrawConstantsSize, "draw constants are at most 128 bytes");
			SetDrawConstants(&constants, sizeof(T));
		}

		// ---- Anywhere
		// Labels for RenderDoc, PIX and the validation messages
		virtual void PushDebugGroup(const char* name) = 0;
		virtual void PopDebugGroup() = 0;
		// A timestamp outside a pass (Capabilities::TimestampQueries; WebGPU takes them only at passes' ends: there it is
		// written at the next pass's beginning)
		virtual void WriteTimestamp(QuerySet* set, uint32_t index) = 0;
		virtual void ResolveTimestamps(QuerySet* set, uint32_t first, uint32_t count) = 0;
	};
}
