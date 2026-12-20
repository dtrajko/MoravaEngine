#pragma once

#include "RHIBinding.h"


/**
 * Graphics and compute pipelines (NVRHI's names): everything about a draw but its resources and its constants, fixed when
 * it is made (Vulkan: a VkPipeline; WebGPU: a render or compute pipeline; DirectX 12: a pipeline state object). A
 * graphics pipeline is made for the formats of the render targets it draws into (FramebufferInfo), not for a render pass
 * object: the Vulkan backend finds a compatible VkRenderPass for it.
 */
namespace RHI
{
	constexpr uint32_t MaxRenderTargets = 8;
	constexpr uint32_t MaxVertexAttributes = 16;

	// ---- Vertex input

	struct VertexAttributeDesc
	{
		std::string Name;            // (the shader's input, for the debuggers)
		RHI::Format Format = Format::UNKNOWN;
		uint32_t ArraySize = 1;      // consecutive locations (a mat4 per instance: 4)
		uint32_t BufferIndex = 0;    // the vertex buffer slot
		uint32_t Offset = 0;
		uint32_t ElementStride = 0;  // the vertex buffer's stride
		bool IsInstanced = false;    // one element per instance, not per vertex
		// The shader's location of its first element (Vulkan, WebGPU; DirectX 12 goes by Name). AutoLocation: the one after
		// the previous attribute's. Not in NVRHI: a pipeline that reads only some of a mesh vertex's attributes keeps them at
		// their places (the shadow passes)
		uint32_t Location = AutoLocation;

		static constexpr uint32_t AutoLocation = ~0u;
	};

	// The vertex attributes a pipeline reads, from which vertex buffers (Device::CreateVertexInputLayout)
	class VertexInputLayout : public Resource
	{
	public:
		virtual uint32_t GetNumAttributes() const = 0;
		virtual const VertexAttributeDesc* GetAttributeDesc(uint32_t index) const = 0;
	};
	using VertexInputLayoutHandle = RefCountPtr<VertexInputLayout>;

	// ---- Render state

	struct BlendState
	{
		struct RenderTarget
		{
			bool BlendEnable = false;
			BlendFactor SrcBlend = BlendFactor::One;
			BlendFactor DestBlend = BlendFactor::Zero;
			RHI::BlendOp BlendOp = RHI::BlendOp::Add;
			BlendFactor SrcBlendAlpha = BlendFactor::One;
			BlendFactor DestBlendAlpha = BlendFactor::Zero;
			RHI::BlendOp BlendOpAlpha = RHI::BlendOp::Add;
			ColorMask ColorWriteMask = ColorMask::All;
		};

		RenderTarget Targets[MaxRenderTargets];
		bool AlphaToCoverageEnable = false;
	};

	struct RasterState
	{
		RasterFillMode FillMode = RasterFillMode::Solid;
		RasterCullMode CullMode = RasterCullMode::Back;
		bool FrontCounterClockwise = true;
		bool DepthClipEnable = true;    // false: the shadow cascades' casters behind the near plane (Feature::DepthClamp)
		bool ScissorEnable = false;
		float DepthBias = 0.0f;         // (the shadow maps) Vulkan takes it as it is; DirectX 12 and WebGPU whole units (rounded). NVRHI: int
		float DepthBiasClamp = 0.0f;
		float SlopeScaledDepthBias = 0.0f;
	};

	struct DepthStencilState
	{
		struct StencilOpDesc
		{
			StencilOp FailOp = StencilOp::Keep;
			StencilOp DepthFailOp = StencilOp::Keep;
			StencilOp PassOp = StencilOp::Keep;
			ComparisonFunc StencilFunc = ComparisonFunc::Always;
		};

		bool DepthTestEnable = true;
		bool DepthWriteEnable = true;
		ComparisonFunc DepthFunc = ComparisonFunc::LessOrEqual;
		bool StencilEnable = false;
		uint8_t StencilReadMask = 0xFF;
		uint8_t StencilWriteMask = 0xFF;
		uint8_t StencilRefValue = 0;
		bool DynamicStencilRef = false;  // set by GraphicsState::DynamicStencilRefValue
		StencilOpDesc FrontFaceStencil;
		StencilOpDesc BackFaceStencil;
	};

	struct RenderState
	{
		RHI::BlendState BlendState;
		RHI::DepthStencilState DepthStencilState;
		RHI::RasterState RasterState;
	};

	// The formats of the render targets a graphics pipeline draws into
	struct FramebufferInfo
	{
		std::vector<Format> ColorFormats;
		RHI::Format DepthFormat = Format::UNKNOWN;   // UNKNOWN: no depth or stencil target
		uint32_t SampleCount = 1;
	};

	// ---- Pipelines

	struct GraphicsPipelineDesc
	{
		PrimitiveType PrimType = PrimitiveType::TriangleList;
		VertexInputLayoutHandle VertexInputLayout;
		ShaderHandle VS;
		ShaderHandle FS;                 // null: depth only (the shadow maps, the prepass). (NVRHI: PS)
		RHI::RenderState RenderState;
		std::vector<BindingLayoutHandle> BindingLayouts;   // at most MaxBindingLayouts, by register space
	};

	class GraphicsPipeline : public Resource
	{
	public:
		virtual const GraphicsPipelineDesc& GetDesc() const = 0;
		virtual const FramebufferInfo& GetFramebufferInfo() const = 0;
	};
	using GraphicsPipelineHandle = RefCountPtr<GraphicsPipeline>;

	struct ComputePipelineDesc
	{
		ShaderHandle CS;
		std::vector<BindingLayoutHandle> BindingLayouts;
	};

	class ComputePipeline : public Resource
	{
	public:
		virtual const ComputePipelineDesc& GetDesc() const = 0;
	};
	using ComputePipelineHandle = RefCountPtr<ComputePipeline>;
}
