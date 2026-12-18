#pragma once

#include "RHIObject.h"
#include "RHITypes.h"

#include <cstddef>


/**
 * The RHI's resources (DRAFT, phase R0; see RHIObject.h): buffers, textures, their views, samplers, timestamp queries
 * and ray tracing's acceleration structures. Made by the Device from a description; immutable after (a texture's size
 * changes by making a new one, as a window's resize does now).
 */
namespace RHI
{
	// ---- Buffers

	// Where a buffer lives: GPU only (filled by copies), or where the CPU writes it (each frame's constants) or reads it
	enum class MemoryUsage : uint8_t
	{
		GpuOnly,
		Upload,   // CPU writes, GPU reads (Vulkan: host visible, coherent; WebGPU: written by Queue::WriteBuffer)
		Readback, // GPU writes, CPU reads (Vulkan: host cached; WebGPU: MapRead, mapped asynchronously)
	};

	struct BufferDesc
	{
		uint64_t Size = 0;
		BufferUsage Usage = BufferUsage::None;
		MemoryUsage Memory = MemoryUsage::GpuOnly;
		const char* DebugName = "";
	};

	class Buffer : public Object
	{
	public:
		virtual const BufferDesc& GetDesc() const = 0;
		// Upload and Readback buffers: the CPU's pointer to it, mapped as long as it lives (null for GpuOnly ones and on
		// WebGPU, which maps a buffer only for a while: write it with Queue::WriteBuffer there)
		virtual void* GetMappedData() = 0;
	};

	// ---- Textures

	struct TextureDesc
	{
		TextureDimension Dimension = TextureDimension::Texture2D;
		RHI::Format Format = Format::RGBA8Unorm;
		Extent3D Size;               // DepthOrLayers: a 3D texture's depth, or the layers (6 for a cube)
		uint32_t MipLevels = 1;
		uint32_t SampleCount = 1;
		TextureUsage Usage = TextureUsage::Sampled;
		bool CubeCompatible = false; // seen as a cube (Vulkan needs to know when it is made; WebGPU and D3D12 don't)
		ClearColor OptimizedClear;   // (DirectX 12 clears faster to the value it was made for)
		const char* DebugName = "";
	};

	struct TextureViewDesc
	{
		RHI::Format Format = Format::Undefined; // Undefined: the texture's own (another one only where the backend allows it: sRGB)
		TextureViewDimension Dimension = TextureViewDimension::Texture2D;
		TextureAspect Aspect = TextureAspect::All;
		uint32_t BaseMip = 0;
		uint32_t MipCount = ~0u;   // ~0u: the rest
		uint32_t BaseLayer = 0;
		uint32_t LayerCount = ~0u;
	};

	class TextureView;

	class Texture : public Object
	{
	public:
		virtual const TextureDesc& GetDesc() const = 0;
		// The view of all of it, as its dimension and layers say (a cube's: a cube view)
		virtual TextureView* GetDefaultView() = 0;
		virtual Ref<TextureView> CreateView(const TextureViewDesc& desc) = 0;
	};

	class TextureView : public Object
	{
	public:
		virtual const TextureViewDesc& GetDesc() const = 0;
		virtual Texture* GetTexture() const = 0;
	};

	// ---- Samplers

	struct SamplerDesc
	{
		FilterMode MinFilter = FilterMode::Linear;
		FilterMode MagFilter = FilterMode::Linear;
		FilterMode MipFilter = FilterMode::Linear;
		AddressMode AddressU = AddressMode::Repeat;
		AddressMode AddressV = AddressMode::Repeat;
		AddressMode AddressW = AddressMode::Repeat;
		float MinLod = 0.0f;
		float MaxLod = 1000.0f;
		float LodBias = 0.0f;      // (WebGPU has none: 0 there)
		uint16_t MaxAnisotropy = 1;
		bool Compare = false;      // a comparison sampler (the shadow maps)
		RHI::CompareFunction CompareFunction = CompareFunction::LessEqual;
		const char* DebugName = "";
	};

	class Sampler : public Object
	{
	public:
		virtual const SamplerDesc& GetDesc() const = 0;
	};

	// ---- Queries: GPU timestamps (Capabilities::TimestampQueries), for the Renderer Stats panel's pass times

	struct QuerySetDesc
	{
		uint32_t Count = 0;
		const char* DebugName = "";
	};

	class QuerySet : public Object
	{
	public:
		virtual uint32_t GetCount() const = 0;
		// The timestamps of a frame that is done (frames in flight ago), in nanoseconds. False: not yet available
		virtual bool GetResults(uint32_t first, uint32_t count, uint64_t* nanoseconds) = 0;
	};

	// ---- Ray tracing (Capabilities::RayQuery: Vulkan's acceleration structures, DirectX 12's DXR; not WebGPU)

	enum class AccelerationStructureType : uint8_t
	{
		BottomLevel, // a mesh's triangles
		TopLevel,    // the scene's instances of meshes
	};

	struct AccelerationStructureTriangles
	{
		Buffer* Vertices = nullptr;
		uint64_t VertexOffset = 0;
		uint32_t VertexCount = 0;
		uint32_t VertexStride = 0;
		RHI::VertexFormat VertexFormat = VertexFormat::Float32x3;
		Buffer* Indices = nullptr;
		uint64_t IndexOffset = 0;
		uint32_t IndexCount = 0;
		RHI::IndexFormat IndexFormat = IndexFormat::Uint32;
		bool Opaque = true;
	};

	class AccelerationStructure;

	struct AccelerationStructureInstance
	{
		float Transform[3][4] = {};      // row-major 3x4, as both Vulkan and DXR take it
		uint32_t CustomIndex = 0;        // 24 bits: the shaders' instance index (the material table's entry)
		uint8_t Mask = 0xFF;
		bool Opaque = true;
		AccelerationStructure* BottomLevel = nullptr;
	};

	struct AccelerationStructureDesc
	{
		AccelerationStructureType Type = AccelerationStructureType::BottomLevel;
		uint32_t MaxCount = 0;           // triangles of a bottom level one; instances of a top level one
		bool AllowUpdate = false;        // refitted each frame (the skinned meshes, the moving instances)
		const char* DebugName = "";
	};

	class AccelerationStructure : public Object
	{
	public:
		virtual const AccelerationStructureDesc& GetDesc() const = 0;
	};
}
