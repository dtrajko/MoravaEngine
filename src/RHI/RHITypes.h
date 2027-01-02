#pragma once

#include <cstdint>


/**
 * The RHI's plain values: formats, states and the small enums of pipelines and samplers (NVRHI's names; see RHICommon.h).
 * Each enum lists only what the renderer uses now, or will on WebGPU; more are added when a pass needs them.
 */
namespace RHI
{
	enum class GraphicsAPI : uint8_t
	{
		VULKAN,
		WEBGPU,
		D3D12,
	};

	// Texture, buffer and vertex formats: the ones the renderer uses today. Each backend says what it can do with each
	// (Device::QueryFormatSupport): WebGPU has no 3-channel textures, no D24S8 as such, and only some storage formats
	enum class Format : uint8_t
	{
		UNKNOWN,

		R8_UNORM,
		RG8_UNORM,
		RGBA8_UINT,
		RGBA8_UNORM,
		SRGBA8_UNORM,
		BGRA8_UNORM,     // the usual swapchain format
		SBGRA8_UNORM,

		R16_UINT,
		R16_FLOAT,
		RG16_FLOAT,
		RGBA16_UINT,
		RGBA16_FLOAT,

		R32_UINT,
		R32_SINT,
		R32_FLOAT,
		RG32_SINT,
		RG32_FLOAT,
		RGB32_SINT,      // (vertex attributes only)
		RGB32_FLOAT,     // (vertex attributes only)
		RGBA32_UINT,
		RGBA32_SINT,     // (the editor's entity picking)
		RGBA32_FLOAT,

		R10G10B10A2_UNORM,
		R11G11B10_FLOAT,

		D16,
		D24S8,           // Vulkan: D24S8, or D32S8 where the GPU has no D24S8 (AMD); WebGPU: depth24plus-stencil8
		D32,
		D32S8,

		BC5_UNORM,       // (Feature::TextureCompressionBC)
		BC7_UNORM,
		BC7_UNORM_SRGB,
		ASTC_4x4_UNORM,  // (Feature::TextureCompressionASTC: the name has the block's size in texels, always 16 bytes)
		ASTC_6x6_UNORM,
		ASTC_6x6_UNORM_SRGB,

		COUNT
	};

	enum class FormatKind : uint8_t
	{
		Integer,
		Normalized,
		Float,
		DepthStencil,
	};

	struct FormatInfo
	{
		RHI::Format Format;
		const char* Name;
		uint8_t BytesPerBlock;
		uint8_t BlockSize;   // 1, or a compressed block's width and height in texels: 4 or 6
		FormatKind Kind;
		bool HasRed, HasGreen, HasBlue, HasAlpha;
		bool HasDepth, HasStencil;
		bool IsSigned, IsSRGB;
	};

	const FormatInfo& GetFormatInfo(Format format);

	// What the device can do with a format (Device::QueryFormatSupport)
	enum class FormatSupport : uint32_t
	{
		None = 0,
		Buffer = 1 << 0,
		IndexBuffer = 1 << 1,
		VertexBuffer = 1 << 2,
		Texture = 1 << 3,
		DepthStencil = 1 << 4,
		RenderTarget = 1 << 5,
		Blendable = 1 << 6,
		ShaderLoad = 1 << 7,          // read without a sampler
		ShaderSample = 1 << 8,        // sampled with linear filtering (WebGPU: 32-bit floats only with float32-filterable)
		ShaderStorageLoad = 1 << 9,   // (NVRHI: ShaderUavLoad)
		ShaderStorageStore = 1 << 10, // (NVRHI: ShaderUavStore)
		ShaderAtomic = 1 << 11,
	};

	// Who reads or writes a buffer's memory besides the GPU (Vulkan: host visible memory; WebGPU: mappable)
	enum class CpuAccess : uint8_t
	{
		None,  // the GPU only: filled by copies (CommandList::WriteBuffer)
		Read,  // the GPU writes, the CPU reads (timings, the entity picking, readbacks)
		Write, // the CPU writes, the GPU reads (each frame's instances, the UI's vertices)
	};

	enum class TextureDimension : uint8_t
	{
		Unknown,
		Texture1D,
		Texture2D,
		Texture2DArray,
		TextureCube,       // a 2D texture of 6 layers seen as a cube
		TextureCubeArray,
		Texture2DMS,
		Texture3D,
	};

	enum class ShaderType : uint16_t
	{
		None = 0,
		Vertex = 1 << 0,
		Fragment = 1 << 1,  // (NVRHI: Pixel)
		Compute = 1 << 2,
		AllGraphics = Vertex | Fragment,
		All = Vertex | Fragment | Compute,
	};

	/**
	 * The state a texture or buffer is in for its next use (flags: a depth buffer tested and sampled at once is
	 * DepthRead | ShaderResource). Vulkan and DirectX 12 turn a change of state into a barrier (Vulkan: the image layout,
	 * the stages and the accesses); WebGPU tracks the uses itself and ignores them.
	 */
	enum class ResourceStates : uint32_t
	{
		Unknown = 0,          // its contents don't matter (a texture about to be cleared or overwritten)
		Common = 1 << 0,
		ConstantBuffer = 1 << 1,
		VertexBuffer = 1 << 2,
		IndexBuffer = 1 << 3,
		IndirectArgument = 1 << 4,
		FragmentShaderResource = 1 << 5,     // read by the fragment stage (a tighter barrier on Vulkan; NVRHI: PixelShaderResource)
		NonFragmentShaderResource = 1 << 6,  // read by the vertex or compute stage (a texture that passes draw into: by the compute stage only)
		ShaderResource = FragmentShaderResource | NonFragmentShaderResource,
		Storage = 1 << 7,                    // read and written by shaders (NVRHI: UnorderedAccess)
		RenderTarget = 1 << 8,
		DepthWrite = 1 << 9,
		DepthRead = 1 << 10,
		CopyDest = 1 << 11,
		CopySource = 1 << 12,
		ResolveDest = 1 << 13,
		ResolveSource = 1 << 14,
		Present = 1 << 15,
		AccelStructRead = 1 << 16,           // (Feature::RayQuery)
		AccelStructWrite = 1 << 17,
		AccelStructBuildInput = 1 << 18,
	};

	// What a render pass does with a render target's contents at its beginning and end: what the GPU's on-chip tile
	// memory loads and stores (the passes: RHICommandList.h)
	enum class LoadOp : uint8_t
	{
		Load,
		Clear,
		DontCare,  // (WebGPU has no "don't care": the backend clears)
	};

	enum class StoreOp : uint8_t
	{
		Store,
		DontCare,
	};

	enum class ComparisonFunc : uint8_t
	{
		Never,
		Less,
		Equal,
		LessOrEqual,
		Greater,
		NotEqual,
		GreaterOrEqual,
		Always,
	};

	enum class SamplerAddressMode : uint8_t
	{
		Clamp,
		Wrap,
		Border,  // (WebGPU and some phones have no border colors: the backend clamps; shaders: SHADOW_LOOKUP in FrameSet.glslh)
		Mirror,
		MirrorOnce,
	};

	enum class SamplerReductionType : uint8_t
	{
		Standard,
		Comparison, // the shadow maps' samplers (with SamplerDesc::ComparisonFunc)
		Minimum,
		Maximum,
	};

	enum class PrimitiveType : uint8_t
	{
		PointList,
		LineList,
		LineStrip,
		TriangleList,
		TriangleStrip,
	};

	enum class RasterCullMode : uint8_t
	{
		Back,
		Front,
		None,
	};

	enum class RasterFillMode : uint8_t
	{
		Solid,
		Wireframe, // the wireframe views (Feature::WireframeFill; WebGPU has none: the edges as a line list, IndexBuffer::CreateEdges)
	};

	enum class StencilOp : uint8_t
	{
		Keep,
		Zero,
		Replace,
		IncrementAndClamp,
		DecrementAndClamp,
		Invert,
		IncrementAndWrap,
		DecrementAndWrap,
	};

	enum class BlendFactor : uint8_t
	{
		Zero,
		One,
		SrcColor,
		InvSrcColor,
		SrcAlpha,
		InvSrcAlpha,
		DstAlpha,
		InvDstAlpha,
		DstColor,
		InvDstColor,
		SrcAlphaSaturate,
		ConstantColor,
		InvConstantColor,
	};

	enum class BlendOp : uint8_t
	{
		Add,
		Subtract,
		ReverseSubtract,
		Min,
		Max,
	};

	enum class ColorMask : uint8_t
	{
		None = 0,
		Red = 1 << 0,
		Green = 1 << 1,
		Blue = 1 << 2,
		Alpha = 1 << 3,
		All = Red | Green | Blue | Alpha,
	};

	struct Color
	{
		float R = 0.0f, G = 0.0f, B = 0.0f, A = 0.0f;
		Color() = default;
		Color(float r, float g, float b, float a) : R(r), G(g), B(b), A(a) {}
	};

	struct Viewport
	{
		float MinX = 0.0f, MaxX = 0.0f;
		float MinY = 0.0f, MaxY = 0.0f;
		float MinZ = 0.0f, MaxZ = 1.0f;
	};

	struct Rect
	{
		int32_t MinX = 0, MaxX = 0;
		int32_t MinY = 0, MaxY = 0;
	};

	// The flags' operators (ResourceStates::DepthRead | ResourceStates::ShaderResource); RHI_ENUM_FLAGS stays defined for
	// the flags of the other headers
#define RHI_ENUM_FLAGS(Type) \
	inline constexpr Type operator|(Type a, Type b) { return Type(uint32_t(a) | uint32_t(b)); } \
	inline constexpr Type operator&(Type a, Type b) { return Type(uint32_t(a) & uint32_t(b)); } \
	inline constexpr Type& operator|=(Type& a, Type b) { return a = a | b; } \
	inline constexpr bool Any(Type a) { return uint32_t(a) != 0; }

	RHI_ENUM_FLAGS(FormatSupport)
	RHI_ENUM_FLAGS(ShaderType)
	RHI_ENUM_FLAGS(ResourceStates)
	RHI_ENUM_FLAGS(ColorMask)
}
