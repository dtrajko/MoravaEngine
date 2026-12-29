#pragma once

#include "RHICommon.h"
#include "RHITypes.h"

#include <string>
#include <vector>


/**
 * The RHI's resources (NVRHI's names; see RHICommon.h): buffers, textures, staging textures, samplers, queries and ray
 * tracing's acceleration structures. Made by the Device from a description; immutable after (a texture's size changes by
 * making a new one, as a window's resize does now).
 *
 * No view objects: bindings and render targets name the part of a texture they use (TextureSubresourceRange, a format) and
 * the backend keeps the views (Vulkan's image views, DirectX 12's descriptors) for them.
 */
namespace RHI
{
	// ---- Textures

	struct TextureDesc
	{
		uint32_t Width = 1;
		uint32_t Height = 1;
		uint32_t Depth = 1;          // a 3D texture's
		uint32_t ArraySize = 1;      // layers (6 a cube)
		uint32_t MipLevels = 1;
		uint32_t SampleCount = 1;
		RHI::Format Format = Format::UNKNOWN;
		TextureDimension Dimension = TextureDimension::Texture2D;
		std::string DebugName;

		bool IsShaderResource = true;   // read by shaders (sampled or loaded)
		bool IsRenderTarget = false;    // a color, depth or stencil target
		bool IsStorage = false;         // read and written by shaders (NVRHI: isUAV)
		bool IsTypeless = false;        // seen in other formats of the same size (an sRGB view of a linear texture)

		Color ClearValue;               // (DirectX 12 clears faster to the value it was made for)
		bool UseClearValue = false;

		// The state it is in after it is made, kept between command lists (a texture the renderer doesn't track)
		ResourceStates InitialState = ResourceStates::Unknown;
		bool KeepInitialState = false;
	};

	// A part of a texture: mips and array layers
	struct TextureSubresourceRange
	{
		static constexpr uint32_t AllMipLevels = ~0u;
		static constexpr uint32_t AllArraySlices = ~0u;

		uint32_t BaseMipLevel = 0;
		uint32_t NumMipLevels = 1;
		uint32_t BaseArraySlice = 0;
		uint32_t NumArraySlices = 1;

		TextureSubresourceRange() = default;
		TextureSubresourceRange(uint32_t baseMip, uint32_t numMips, uint32_t baseSlice, uint32_t numSlices)
			: BaseMipLevel(baseMip), NumMipLevels(numMips), BaseArraySlice(baseSlice), NumArraySlices(numSlices) {}
	};

	// All of a texture
	static const TextureSubresourceRange AllSubresources(0, TextureSubresourceRange::AllMipLevels, 0, TextureSubresourceRange::AllArraySlices);

	// A box of texels in one mip of one array slice (copies). ~0u for Width, Height or Depth: to the mip's end
	struct TextureRegion
	{
		uint32_t X = 0, Y = 0, Z = 0;
		uint32_t Width = ~0u, Height = ~0u, Depth = ~0u;
		uint32_t MipLevel = 0;
		uint32_t ArraySlice = 0;
	};

	class Texture : public Resource
	{
	public:
		virtual const TextureDesc& GetDesc() const = 0;
	};
	using TextureHandle = RefCountPtr<Texture>;

	// A texture the CPU writes or reads (uploads of texture data, readbacks of images): copied to and from textures by
	// CommandList::CopyTexture, mapped by Device::MapStagingTexture
	class StagingTexture : public Resource
	{
	public:
		virtual const TextureDesc& GetDesc() const = 0;
	};
	using StagingTextureHandle = RefCountPtr<StagingTexture>;

	// ---- Buffers

	struct BufferDesc
	{
		uint64_t ByteSize = 0;
		uint32_t StructStride = 0;     // the element's size of an array of structures (0: none)
		std::string DebugName;

		bool IsVertexBuffer = false;
		bool IsIndexBuffer = false;
		bool IsConstantBuffer = false;
		bool IsVolatile = false;       // a constant buffer written each draw (from the backend's ring; WebGPU's draw constants)
		bool IsStorageBuffer = false;  // read (and written) by shaders as an array (NVRHI: canHaveUAVs and structured buffers)
		bool IsDrawIndirectArgs = false;
		bool IsAccelStructBuildInput = false; // (Feature::RayQuery: the vertices and indices of acceleration structures)
		bool IsAccelStructStorage = false;

		RHI::CpuAccess CpuAccess = RHI::CpuAccess::None;

		ResourceStates InitialState = ResourceStates::Common;
		bool KeepInitialState = false;
	};

	// A range of a buffer (bindings)
	struct BufferRange
	{
		uint64_t ByteOffset = 0;
		uint64_t ByteSize = 0; // 0: to the buffer's end

		BufferRange() = default;
		BufferRange(uint64_t offset, uint64_t size) : ByteOffset(offset), ByteSize(size) {}
	};

	static const BufferRange EntireBuffer(0, 0);

	class Buffer : public Resource
	{
	public:
		virtual const BufferDesc& GetDesc() const = 0;
		// Where the GPU has it (Feature::BufferDeviceAddress, an IsAccelStructBuildInput or IsAccelStructStorage buffer; else 0):
		// for the shaders that read buffers by their address (a ray hit's vertices and indices). It says nothing of the
		// buffer's life or state: both are its user's care
		virtual uint64_t GetGpuVirtualAddress() const = 0;
		// The same as the shaders take it (Include/RayTracing.glslh; an IsAccelStructBuildInput buffer): bytes can be added to it.
		// DirectX 12's shaders have no pointers: there it is the buffer's descriptor (the high 32 bits) and a place in the buffer
		virtual uint64_t GetShaderAddress() const { return GetGpuVirtualAddress(); }
	};
	using BufferHandle = RefCountPtr<Buffer>;

	// ---- Samplers

	struct SamplerDesc
	{
		Color BorderColor = Color(1.0f, 1.0f, 1.0f, 1.0f);
		float MaxAnisotropy = 1.0f;
		float MipBias = 0.0f;          // (WebGPU has none: 0 there)
		float MinLod = 0.0f;
		float MaxLod = 1000.0f;

		bool MinFilter = true;         // true: linear; false: nearest (point)
		bool MagFilter = true;
		bool MipFilter = true;
		SamplerAddressMode AddressU = SamplerAddressMode::Clamp;
		SamplerAddressMode AddressV = SamplerAddressMode::Clamp;
		SamplerAddressMode AddressW = SamplerAddressMode::Clamp;
		SamplerReductionType ReductionType = SamplerReductionType::Standard;
		RHI::ComparisonFunc ComparisonFunc = ComparisonFunc::LessOrEqual; // (SamplerReductionType::Comparison)
		std::string DebugName;
	};

	class Sampler : public Resource
	{
	public:
		virtual const SamplerDesc& GetDesc() const = 0;
	};
	using SamplerHandle = RefCountPtr<Sampler>;

	// ---- Queries

	// The GPU time between CommandList::BeginTimerQuery and EndTimerQuery (Feature::TimerQueries; the Renderer Stats
	// panel's pass times). Device::PollTimerQuery, then GetTimerQueryTime
	class TimerQuery : public Resource
	{
	};
	using TimerQueryHandle = RefCountPtr<TimerQuery>;

	// What the pipeline's stages did between CommandList::BeginPipelineStatisticsQuery and EndPipelineStatisticsQuery
	// (Feature::PipelineStatistics: Vulkan, DirectX 12; not WebGPU; not in NVRHI): the profiler's counts of a top level pass.
	// Device::PollPipelineStatisticsQuery reads them once the GPU is done
	struct PipelineStatistics
	{
		uint64_t InputVertices = 0;             // vertices read by the input assembler
		uint64_t InputPrimitives = 0;           // primitives (triangles, lines) assembled
		uint64_t VertexShaderInvocations = 0;
		uint64_t ClippingInvocations = 0;       // primitives that reached the clipping stage
		uint64_t ClippingPrimitives = 0;        // primitives that left it (after culling and clipping): what was rasterized
		uint64_t FragmentShaderInvocations = 0;
	};
	class PipelineStatisticsQuery : public Resource
	{
	};
	using PipelineStatisticsQueryHandle = RefCountPtr<PipelineStatisticsQuery>;

	// Whether the GPU has finished the work submitted before it (Device::SetEventQuery, PollEventQuery): readbacks
	class EventQuery : public Resource
	{
	};
	using EventQueryHandle = RefCountPtr<EventQuery>;

	// ---- Ray tracing (Feature::RayQuery: Vulkan's acceleration structures, DirectX 12's DXR; not WebGPU)
	namespace rt
	{
		enum class AccelStructBuildFlags : uint8_t
		{
			None = 0,
			AllowUpdate = 1 << 0,     // refitted each frame (the skinned meshes, the moving instances)
			AllowCompaction = 1 << 1, // a bottom level one built once: made as small as it gets (CommandList::CompactBottomLevelAccelStructs)
			PreferFastTrace = 1 << 2,
			PreferFastBuild = 1 << 3,
			PerformUpdate = 1 << 4,   // this build refits the last one (a build's flag, not a description's)
		};

		enum class GeometryFlags : uint8_t
		{
			None = 0,
			Opaque = 1 << 0,
		};

		struct GeometryTriangles
		{
			Buffer* IndexBuffer = nullptr;
			Buffer* VertexBuffer = nullptr;
			RHI::Format IndexFormat = Format::R32_UINT;
			RHI::Format VertexFormat = Format::RGB32_FLOAT;
			uint64_t IndexOffset = 0;
			uint64_t VertexOffset = 0;
			uint32_t IndexCount = 0;
			uint32_t VertexCount = 0;
			uint32_t VertexStride = 0;
		};

		struct GeometryDesc
		{
			GeometryTriangles Triangles;
			GeometryFlags Flags = GeometryFlags::Opaque;
		};

		class AccelStruct;

		enum class InstanceFlags : uint8_t
		{
			None = 0,
			TriangleCullDisable = 1 << 0,
			ForceOpaque = 1 << 1,
		};

		struct InstanceDesc
		{
			float Transform[12] = {};   // row-major 3x4, as Vulkan and DXR take it
			uint32_t InstanceID = 0;    // 24 bits: the shaders' instance index (the material table's entry)
			uint8_t InstanceMask = 0xFF;
			InstanceFlags Flags = InstanceFlags::None;
			AccelStruct* BottomLevelAS = nullptr;
		};

		struct AccelStructDesc
		{
			bool IsTopLevel = false;
			uint32_t TopLevelMaxInstances = 0;      // a top level one's
			std::vector<GeometryDesc> BottomLevelGeometries; // a bottom level one's: the counts, formats and strides its storage is made for (the buffers aren't kept)
			AccelStructBuildFlags BuildFlags = AccelStructBuildFlags::None; // of all its builds
			std::string DebugName;
		};

		class AccelStruct : public Resource
		{
		public:
			virtual const AccelStructDesc& GetDesc() const = 0;
			virtual bool IsCompacted() const = 0;
			// Its memory now (for statistics; not in NVRHI)
			virtual uint64_t GetByteSize() const = 0;
		};
		using AccelStructHandle = RefCountPtr<AccelStruct>;

		// One build of CommandList::BuildBottomLevelAccelStructs
		struct BottomLevelBuildDesc
		{
			AccelStruct* Structure = nullptr;
			GeometryDesc Geometry;
			AccelStructBuildFlags BuildFlags = AccelStructBuildFlags::None; // PerformUpdate: refit the last build
		};

		RHI_ENUM_FLAGS(AccelStructBuildFlags)
		RHI_ENUM_FLAGS(GeometryFlags)
		RHI_ENUM_FLAGS(InstanceFlags)
	}
}
