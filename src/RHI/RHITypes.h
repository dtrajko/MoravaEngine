#pragma once

#include <cstdint>


/**
 * The RHI's plain values: formats, usages, states and the small enums of pipelines and samplers (DRAFT, phase R0; see
 * RHIObject.h). Names follow WebGPU's where it has one, as the plan has it (section 3.1). Each enum lists only what the
 * renderer uses now, or will on WebGPU; more are added when a pass needs them.
 */
namespace RHI
{
	enum class Backend : uint8_t
	{
		Vulkan,
		WebGPU,
		D3D12, // (later: docs/rendering/RHI_Plan.html, phase D)
	};

	// Texture formats: the ones the renderer uses today (its Vulkan formats in brackets where the name differs). Each
	// backend says which it can sample, render to, store to, filter and blend (Device::GetFormatSupport): WebGPU has
	// no 3-channel formats, no D16S8 nor D24S8 as such, and only some storage formats
	enum class Format : uint16_t
	{
		Undefined,

		// 8 bits a channel
		R8Unorm,
		RG8Unorm,
		RGBA8Unorm,
		RGBA8UnormSrgb,
		BGRA8Unorm,     // the usual swapchain format
		BGRA8UnormSrgb,

		// 16 bits a channel
		R16Float,
		RG16Float,
		RGBA16Float,
		R16Uint,

		// 32 bits a channel
		R32Float,
		RG32Float,
		RGBA32Float,
		R32Uint,
		R32Sint,
		RG32Sint,
		RGBA32Sint,     // (the editor's entity picking)

		// Packed
		RGB10A2Unorm,
		RG11B10Ufloat,

		// Depth and stencil
		Depth16Unorm,
		Depth32Float,
		Depth24PlusStencil8, // Vulkan: D24S8, or D32S8 where the GPU has no D24S8 (AMD); WebGPU: depth24plus-stencil8
		Depth32FloatStencil8,

		// Block compressed (Capabilities::TextureCompressionBC)
		BC5RGUnorm,
		BC7RGBAUnorm,
		BC7RGBAUnormSrgb,

		Count
	};

	bool IsDepthFormat(Format format);
	bool HasStencil(Format format);
	bool IsCompressedFormat(Format format);
	uint32_t GetFormatBlockSize(Format format); // bytes a texel (a 4x4 block when compressed)

	// What the device can do with a format (Device::GetFormatSupport)
	enum class FormatSupport : uint32_t
	{
		None = 0,
		Sampled = 1 << 0,
		Filterable = 1 << 1,      // linear filtering (WebGPU: float32 formats only with the float32-filterable feature)
		RenderTarget = 1 << 2,
		Blendable = 1 << 3,
		DepthStencil = 1 << 4,
		StorageRead = 1 << 5,
		StorageWrite = 1 << 6,
		StorageReadWrite = 1 << 7,
		Multisample = 1 << 8,
	};

	// What a buffer is for: all of its uses, given when it is made (a backend picks its memory by them)
	enum class BufferUsage : uint32_t
	{
		None = 0,
		Vertex = 1 << 0,
		Index = 1 << 1,
		Uniform = 1 << 2,
		Storage = 1 << 3,
		Indirect = 1 << 4,
		CopySource = 1 << 5,
		CopyDestination = 1 << 6,
		MapRead = 1 << 7,             // read back by the CPU (timings, the entity picking)
		MapWrite = 1 << 8,            // written by the CPU each frame (an upload ring)
		AccelerationStructureInput = 1 << 9, // (Capabilities::RayQuery)
	};

	enum class TextureUsage : uint32_t
	{
		None = 0,
		Sampled = 1 << 0,
		Storage = 1 << 1,
		RenderTarget = 1 << 2,        // color, depth or stencil
		CopySource = 1 << 3,
		CopyDestination = 1 << 4,
	};

	enum class TextureDimension : uint8_t
	{
		Texture1D,
		Texture2D,
		Texture3D,
	};

	// How a view sees a texture (a cube is a 2D texture of 6 layers seen as a cube)
	enum class TextureViewDimension : uint8_t
	{
		Texture1D,
		Texture2D,
		Texture2DArray,
		TextureCube,
		TextureCubeArray,
		Texture3D,
	};

	enum class TextureAspect : uint8_t
	{
		All,
		DepthOnly,
		StencilOnly,
	};

	enum class ShaderStage : uint32_t
	{
		None = 0,
		Vertex = 1 << 0,
		Fragment = 1 << 1,
		Compute = 1 << 2,
		AllGraphics = Vertex | Fragment,
		All = Vertex | Fragment | Compute,
	};

	/**
	 * The state a texture or buffer is in for its next use (explicit barriers, plan section 3.3). Vulkan and DirectX 12
	 * turn a change of state into a barrier (Vulkan: the image layout, the stages and the accesses); WebGPU tracks the
	 * uses itself and ignores them. In debug builds the RHI checks each use against the state it was put in.
	 */
	enum class ResourceState : uint16_t
	{
		Undefined,           // its contents don't matter (a texture about to be cleared or overwritten)
		Common,
		VertexBuffer,
		IndexBuffer,
		UniformBuffer,
		IndirectArgument,
		ShaderRead,          // sampled, or a read-only storage buffer, in any stage
		ShaderReadFragment,  // the same, only in the fragment stage (a tighter barrier on Vulkan)
		ShaderReadCompute,
		StorageWrite,        // written (and read) by compute or fragment shaders
		RenderTarget,
		DepthWrite,
		DepthRead,           // a depth test without writing, and sampled at once (the decals, the water)
		CopySource,
		CopyDestination,
		Present,
		AccelerationStructureRead,  // (Capabilities::RayQuery)
		AccelerationStructureWrite,
	};

	enum class LoadOp : uint8_t
	{
		Load,
		Clear,
		DontCare,  // (WebGPU has no "don't care": the backend clears)
	};

	enum class StoreOp : uint8_t
	{
		Store,
		Discard,
	};

	enum class CompareFunction : uint8_t
	{
		Never,
		Less,
		Equal,
		LessEqual,
		Greater,
		NotEqual,
		GreaterEqual,
		Always,
	};

	enum class FilterMode : uint8_t
	{
		Nearest,
		Linear,
	};

	enum class AddressMode : uint8_t
	{
		Repeat,
		MirrorRepeat,
		ClampToEdge,
		ClampToBorder, // (WebGPU and some phones have no border colors: the backend clamps to the edge)
	};

	enum class PrimitiveTopology : uint8_t
	{
		PointList,
		LineList,
		LineStrip,
		TriangleList,
		TriangleStrip,
	};

	enum class IndexFormat : uint8_t
	{
		Uint16,
		Uint32,
	};

	enum class CullMode : uint8_t
	{
		None,
		Front,
		Back,
	};

	enum class FrontFace : uint8_t
	{
		CounterClockwise,
		Clockwise,
	};

	enum class PolygonMode : uint8_t
	{
		Fill,
		Line, // the wireframe views (Capabilities::WireframeFill; WebGPU has none: drawn as lines by their own pass)
	};

	enum class BlendFactor : uint8_t
	{
		Zero,
		One,
		SourceColor,
		OneMinusSourceColor,
		SourceAlpha,
		OneMinusSourceAlpha,
		DestinationColor,
		OneMinusDestinationColor,
		DestinationAlpha,
		OneMinusDestinationAlpha,
		Constant,
		OneMinusConstant,
	};

	enum class BlendOperation : uint8_t
	{
		Add,
		Subtract,
		ReverseSubtract,
		Min,
		Max,
	};

	enum class ColorWrite : uint8_t
	{
		None = 0,
		Red = 1 << 0,
		Green = 1 << 1,
		Blue = 1 << 2,
		Alpha = 1 << 3,
		All = Red | Green | Blue | Alpha,
	};

	enum class VertexFormat : uint8_t
	{
		Float32,
		Float32x2,
		Float32x3,
		Float32x4,
		Sint32,
		Sint32x2,
		Sint32x3,
		Sint32x4,
		Uint32,
		Uint32x4,
		Unorm8x4,
		Uint8x4,
		Uint16x4,
	};

	enum class VertexStepMode : uint8_t
	{
		Vertex,
		Instance,
	};

	struct Extent3D
	{
		uint32_t Width = 1;
		uint32_t Height = 1;
		uint32_t DepthOrLayers = 1;
	};

	struct Origin3D
	{
		uint32_t X = 0;
		uint32_t Y = 0;
		uint32_t Z = 0; // or the layer
	};

	struct ClearColor
	{
		float R = 0.0f, G = 0.0f, B = 0.0f, A = 0.0f;
	};

	struct Viewport
	{
		float X = 0.0f, Y = 0.0f, Width = 0.0f, Height = 0.0f;
		float MinDepth = 0.0f, MaxDepth = 1.0f;
	};

	struct ScissorRect
	{
		int32_t X = 0, Y = 0;
		uint32_t Width = 0, Height = 0;
	};

	// The flags' operators (BufferUsage::Vertex | BufferUsage::CopyDestination)
#define RHI_FLAGS(Type) \
	inline constexpr Type operator|(Type a, Type b) { return Type(uint32_t(a) | uint32_t(b)); } \
	inline constexpr Type operator&(Type a, Type b) { return Type(uint32_t(a) & uint32_t(b)); } \
	inline constexpr Type& operator|=(Type& a, Type b) { return a = a | b; } \
	inline constexpr bool Any(Type a) { return uint32_t(a) != 0; }

	RHI_FLAGS(FormatSupport)
	RHI_FLAGS(BufferUsage)
	RHI_FLAGS(TextureUsage)
	RHI_FLAGS(ShaderStage)
	RHI_FLAGS(ColorWrite)
#undef RHI_FLAGS
}
