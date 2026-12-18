#pragma once

#include "RHIBinding.h"


/**
 * Render and compute pipelines (DRAFT, phase R0): everything about a draw but its resources and its constants, fixed when
 * it is made (Vulkan: a VkPipeline; WebGPU: a render or compute pipeline; DirectX 12: a pipeline state object). The
 * render pipeline says the formats of the pass it draws in, not a render pass object (as WebGPU and Vulkan's dynamic
 * rendering do): the Vulkan backend finds a compatible VkRenderPass for it.
 */
namespace RHI
{
	constexpr uint32_t MaxColorTargets = 8;
	constexpr uint32_t MaxVertexBuffers = 8;
	constexpr uint32_t MaxVertexAttributes = 16;

	struct VertexAttribute
	{
		uint32_t Location = 0;
		VertexFormat Format = VertexFormat::Float32x3;
		uint32_t Offset = 0;
	};

	struct VertexBufferLayout
	{
		uint32_t Stride = 0;
		VertexStepMode StepMode = VertexStepMode::Vertex;
		std::vector<VertexAttribute> Attributes;
	};

	struct BlendComponent
	{
		BlendFactor Source = BlendFactor::One;
		BlendFactor Destination = BlendFactor::Zero;
		BlendOperation Operation = BlendOperation::Add;
	};

	struct ColorTargetState
	{
		RHI::Format Format = Format::Undefined;
		bool BlendEnabled = false;
		BlendComponent Color;
		BlendComponent Alpha;
		ColorWrite WriteMask = ColorWrite::All;
	};

	struct StencilFaceState
	{
		CompareFunction Compare = CompareFunction::Always;
		// (the renderer's stencil use is the selection outline: replace on pass, test not equal; more ops when needed)
		bool ReplaceOnPass = false;
	};

	struct DepthStencilState
	{
		RHI::Format Format = Format::Undefined;  // Undefined: no depth or stencil attachment
		bool DepthWrite = true;
		CompareFunction DepthCompare = CompareFunction::LessEqual;
		bool StencilEnabled = false;
		StencilFaceState StencilFront;
		StencilFaceState StencilBack;
		uint8_t StencilReadMask = 0xFF;
		uint8_t StencilWriteMask = 0xFF;
		// Depth bias (the shadow maps)
		int32_t DepthBias = 0;
		float DepthBiasSlopeScale = 0.0f;
		float DepthBiasClamp = 0.0f;
	};

	struct RasterState
	{
		PrimitiveTopology Topology = PrimitiveTopology::TriangleList;
		CullMode Cull = CullMode::Back;
		FrontFace Front = FrontFace::CounterClockwise;
		PolygonMode Polygon = PolygonMode::Fill;
		bool DepthClamp = false;            // (the shadow cascades: casters behind the near plane; WebGPU: unclippedDepth feature)
		float LineWidth = 1.0f;             // (1 only on WebGPU and DirectX 12)
	};

	struct RenderPipelineDesc
	{
		PipelineLayout* Layout = nullptr;
		ShaderModule* VertexShader = nullptr;
		ShaderModule* FragmentShader = nullptr; // null: depth only (the shadow maps, the prepass)
		std::vector<VertexBufferLayout> VertexBuffers;
		RasterState Raster;
		DepthStencilState DepthStencil;
		std::vector<ColorTargetState> ColorTargets;
		uint32_t SampleCount = 1;
		bool AlphaToCoverage = false;
		const char* DebugName = "";
	};

	class RenderPipeline : public Object
	{
	public:
		virtual PipelineLayout* GetLayout() const = 0;
	};

	struct ComputePipelineDesc
	{
		PipelineLayout* Layout = nullptr;
		ShaderModule* ComputeShader = nullptr;
		const char* DebugName = "";
	};

	class ComputePipeline : public Object
	{
	public:
		virtual PipelineLayout* GetLayout() const = 0;
	};
}
