/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Core/RefH2M.h"
#include "ShaderH2M.h"
#include "VertexBufferH2M.h"
#include "RenderPassH2M.h"


namespace H2M
{

	enum class PrimitiveTopologyH2M
	{
		None = 0,
		Points,
		Lines,
		Triangles,
		LineStrip,
		TriangleStrip,
		TriangleFan
	};

	class PipelineH2M;

	struct PipelineSpecificationH2M
	{
		RefH2M<ShaderH2M> Shader;
		VertexBufferLayoutH2M Layout;
		VertexBufferLayoutH2M InstanceLayout;
		// Vulkan: the first location of the per-instance attributes (binding 1); 0: right after the per-vertex ones. The
		// instanced mesh shaders read the instance's transform at 7 to 10 in every pass (Include/MeshInstance.glslh)
		uint32_t InstanceLocation = 0;
		RefH2M<RenderPassH2M> RenderPass;
		PrimitiveTopologyH2M Topology = PrimitiveTopologyH2M::Triangles;
		bool BackfaceCulling = true;
		bool DepthTest = true;
		bool DepthWrite = true;
		// Vulkan: the depth test passes for an equal depth only, e.g. a pass that shades what a depth prepass wrote (each pixel
		// once); otherwise less or equal
		bool DepthEqual = false;
		// Blending writes the source's alpha into the target (Vulkan); false keeps the target's alpha, e.g. UI drawn over an
		// opaque image that is shown with its alpha (the viewport composite in the Viewport panel)
		bool WriteAlpha = true;
		// false: the shader's output is written as it is, with its alpha (Vulkan), e.g. data in the alpha channel
		bool Blend = true;
		bool Wireframe = false;
		float LineWidth = 1.0f;
		// Depth bias (Vulkan units; both 0: off). Negative values pull the primitives toward the camera, e.g. a wireframe
		// drawn over the same surface
		float DepthBiasConstant = 0.0f;
		float DepthBiasSlope = 0.0f;
		// Vulkan: the depth is clamped to the depth range instead of the primitives being clipped by the near and far planes
		// (where the device has depthClamp; otherwise clipped as usual), e.g. the terrain whole under a map's cut
		bool DepthClamp = false;
		// Vulkan: the layout of this pipeline instead of one made from the shader, for a variant of it with another shader
		// that is drawn with the same descriptor sets and push constants (the shader must declare nothing the layout
		// lacks). It must outlive this pipeline.
		RefH2M<PipelineH2M> LayoutFrom;

		std::string DebugName;
	};

	struct PipelineStatisticsH2M
	{
		uint64_t InputAssemblyVertices = 0;
		uint64_t InputAssemblyPrimitives = 0;
		uint64_t VertexShaderInvocations = 0;
		uint64_t ClippingInvocations = 0;
		uint64_t ClippingPrimitives = 0;
		uint64_t FragmentShaderInvocations = 0;
		uint64_t ComputeShaderInvocations = 0;

		// TODO(Yan): tesselation shader stats when we have them
	};

	class PipelineH2M : public RefCountedH2M
	{
	public:
		virtual ~PipelineH2M() = default;

		virtual PipelineSpecificationH2M& GetSpecification() = 0;
		virtual const PipelineSpecificationH2M& GetSpecification() const = 0;

		virtual void Invalidate() = 0;

		// TEMP: remove this when render command buffers are a thing
		virtual void Bind() = 0;

		static RefH2M<PipelineH2M> Create(const PipelineSpecificationH2M& spec);

	};

}
