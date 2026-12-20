#pragma once

#include "RHI/RHIDevice.h"

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>


/**
 * What the renderer's passes drawn through the RHI share (docs/rendering/RHI_Plan.html, R2.1 on):
 * - their shaders, from the shader library's SPIR-V (compiled, cached and packed as before: VulkanShaderH2M);
 * - the shared samplers of Include/Samplers.glslh (set 0, bindings 18 to 21), as RHI samplers made once;
 * - the fullscreen quad (the renderer's buffers) and its vertex input layout;
 * - render passes into an H2M framebuffer's RHI textures (a color target, and a depth target when asked for).
 */
namespace EnvMapVulkanRHI
{
	// Include/Samplers.glslh's samplers, by their bindings
	enum class SharedSampler : uint32_t
	{
		LinearRepeat = 18,
		LinearClamp = 19,
		NearestClamp = 20,
		ShadowCompare = 21,
	};

	// The quad the fullscreen passes draw (EnvMapVulkanRenderer's: a position and a texture coordinate a vertex)
	void Init(RHI::Buffer* quadVertices, RHI::Buffer* quadIndices, uint32_t quadIndexCount);
	void Shutdown();

	RHI::Sampler* GetSampler(SharedSampler sampler);
	// The samplers' items, in a binding layout and in a binding set
	void AddSamplers(RHI::BindingLayoutDesc& desc, std::initializer_list<SharedSampler> samplers);
	void AddSamplers(RHI::BindingSetDesc& desc, std::initializer_list<SharedSampler> samplers);

	// A stage of a shader of the library (by its name, as RendererH2M's library has it). Null: no such stage (logged)
	RHI::ShaderHandle LoadShader(const std::string& name, RHI::ShaderType stage);

	RHI::VertexInputLayout* GetQuadInputLayout();
	// A render state for a quad over the target: no culling, no depth test (blending as given)
	RHI::RenderState QuadRenderState();

	// The quad drawn with the pipeline and the bindings over width x height (flipped: Y down, as the window's image is)
	void DrawQuad(RHI::CommandList* commandList, RHI::GraphicsPipeline* pipeline, const std::vector<RHI::BindingSet*>& bindings,
		uint32_t width, uint32_t height, const void* constants = nullptr, size_t constantsSize = 0, bool flipped = false);

	// A render pass into a color texture (and a depth texture when given): cleared, or what it holds kept (LoadOp::Load)
	void BeginRenderPass(RHI::CommandList* commandList, RHI::Texture* color, RHI::LoadOp load, const RHI::Color& clearColor = RHI::Color(),
		RHI::Texture* depth = nullptr, const char* name = "");
}

// A pass's shaders, binding layouts (by register space) and graphics pipelines (one per target's formats, made the first
// time they are asked for)
class EnvMapVulkanRHIPass
{
public:
	// shaderName: the library's; stages: its vertex and fragment stages
	bool Create(const std::string& shaderName, const std::vector<RHI::BindingLayoutDesc>& layouts, const RHI::RenderState& state,
		RHI::VertexInputLayout* vertexInput = nullptr);
	void Destroy();
	bool IsValid() const { return m_VertexShader && m_FragmentShader && !m_Layouts.empty(); }

	RHI::GraphicsPipeline* GetPipeline(RHI::Format colorFormat, RHI::Format depthFormat = RHI::Format::UNKNOWN);
	RHI::BindingLayout* GetLayout(size_t index = 0) const { return index < m_Layouts.size() ? m_Layouts[index].Get() : nullptr; }
	RHI::BindingSetHandle CreateBindingSet(const RHI::BindingSetDesc& desc, size_t layout = 0) const;

private:
	std::string m_Name;
	RHI::ShaderHandle m_VertexShader, m_FragmentShader;
	std::vector<RHI::BindingLayoutHandle> m_Layouts;
	RHI::RenderState m_State;
	RHI::VertexInputLayoutHandle m_VertexInput;
	std::vector<std::pair<std::pair<RHI::Format, RHI::Format>, RHI::GraphicsPipelineHandle>> m_Pipelines;
};
