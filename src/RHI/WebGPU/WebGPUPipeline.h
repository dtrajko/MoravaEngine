#pragma once

#include "RHI/WebGPU/WebGPUResources.h"

#include <array>
#include <string_view>


/**
 * Shaders, binding layouts and sets, and pipelines on WebGPU.
 *
 * A shader is WGSL text. WebGPU's bind group layouts say more than the RHI's binding layouts (a texture's dimension and
 * type, a storage image's format and access), and the shader's declarations say all of it: the backend reads them from the
 * text. So a pipeline's bind group layouts are made from its shaders and hold only what those use (which also keeps a pass
 * under the limit of sampled textures), and a binding set makes its bind groups when a pipeline first needs them, one for
 * each layout (usually one).
 *
 * The draw constants are a constant buffer at a place of their own, whatever set the binding layout has them in: group 3,
 * binding 127 (DrawConstantsGroup, DrawConstantsBinding), at a dynamic offset in the command list's upload memory.
 *
 * Up and down: Vulkan's clip space points down, WebGPU's up, and the engine draws both with Vulkan's plain viewports and with
 * flipped ones, which WebGPU doesn't have. A vertex shader declares "@id(1000) override" (GLSL: constant_id = 1000) and
 * multiplies its position's y by it; a pipeline is made for each of the two values when it is first drawn with.
 */
namespace RHI::WebGPU
{
	constexpr uint32_t DrawConstantsGroup = 3;
	constexpr uint32_t DrawConstantsBinding = 127;
	// WGSL has no combined samplers: the texture keeps the binding, its sampler is at the binding plus this. A binding layout and
	// a binding set have the two at the one slot, a Texture and a Sampler, or the sampler at its own (slot + 128)
	constexpr uint32_t CombinedSamplerOffset = 128;

	// One "@group(g) @binding(b) var" of a shader
	struct ShaderBinding
	{
		uint32_t Group = 0;
		wgpu::BindGroupLayoutEntry Entry = {};   // (its visibility: the shader's stage)
	};

	class WebGPUShader final : public Shader
	{
	public:
		explicit WebGPUShader(const ShaderDesc& desc) : m_Desc(desc) {}
		bool Create(WebGPUDevice& device, std::string_view wgsl);

		const ShaderDesc& GetDesc() const override { return m_Desc; }
		const wgpu::ShaderModule& Get() const { return m_Module; }
		const std::vector<ShaderBinding>& GetBindings() const { return m_Bindings; }
		bool HasClipY() const { return m_HasClipY; }

	private:
		ShaderDesc m_Desc;
		wgpu::ShaderModule m_Module;
		std::vector<ShaderBinding> m_Bindings;
		bool m_HasClipY = false;
	};

	class WebGPUBindingLayout final : public BindingLayout
	{
	public:
		explicit WebGPUBindingLayout(const BindingLayoutDesc& desc) : m_Desc(desc) {}
		const BindingLayoutDesc* GetDesc() const override { return &m_Desc; }

	private:
		BindingLayoutDesc m_Desc;
	};

	// A bind group layout, shared by the pipelines with the same entries (WebGPUDevice::GetGroupLayout)
	struct GroupLayout
	{
		uint32_t Id = 0;
		std::vector<wgpu::BindGroupLayoutEntry> Entries;
		wgpu::BindGroupLayout Layout;
		bool HasDrawConstants = false;
	};

	class WebGPUBindingSet final : public BindingSet
	{
	public:
		WebGPUBindingSet(const BindingSetDesc& desc, BindingLayout* layout);
		const BindingSetDesc* GetDesc() const override { return &m_Desc; }
		BindingLayout* GetLayout() const override { return m_Layout.Get(); }

		// constants: the buffer the draw constants are in now (its id: chunkId)
		const wgpu::BindGroup& GetBindGroup(WebGPUDevice& device, const GroupLayout& layout, const wgpu::Buffer& constants, uint32_t chunkId);

	private:
		BindingSetDesc m_Desc;
		BindingLayoutHandle m_Layout;
		std::vector<ResourceHandle> m_Resources;    // (kept as long as the set)
		std::map<std::pair<uint32_t, uint32_t>, wgpu::BindGroup> m_Groups;   // by layout and constants' chunk (0: none)
	};

	// The bind group layouts of a pipeline, by group (null: nothing used in it)
	struct PipelineGroups
	{
		std::array<const GroupLayout*, MaxBindingLayouts> Groups = {};
		wgpu::PipelineLayout Layout;
		bool Create(WebGPUDevice& device, const std::vector<BindingLayoutHandle>& layouts, std::initializer_list<const WebGPUShader*> shaders, const std::string& name);
	};

	class WebGPUGraphicsPipeline final : public GraphicsPipeline
	{
	public:
		WebGPUGraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& info) : m_Desc(desc), m_FramebufferInfo(info) {}
		bool Create(WebGPUDevice& device);

		const GraphicsPipelineDesc& GetDesc() const override { return m_Desc; }
		const FramebufferInfo& GetFramebufferInfo() const override { return m_FramebufferInfo; }
		const PipelineGroups& GetGroups() const { return m_Groups; }
		// flippedViewport: drawn with Vulkan's flipped viewport (its y up: WebGPU's own direction)
		const wgpu::RenderPipeline& Get(WebGPUDevice& device, bool flippedViewport);

	private:
		wgpu::RenderPipeline Make(WebGPUDevice& device, double clipY);

		GraphicsPipelineDesc m_Desc;
		FramebufferInfo m_FramebufferInfo;
		PipelineGroups m_Groups;
		wgpu::RenderPipeline m_Pipelines[2];
	};

	class WebGPUComputePipeline final : public ComputePipeline
	{
	public:
		explicit WebGPUComputePipeline(const ComputePipelineDesc& desc) : m_Desc(desc) {}
		bool Create(WebGPUDevice& device);
		const ComputePipelineDesc& GetDesc() const override { return m_Desc; }
		const PipelineGroups& GetGroups() const { return m_Groups; }
		const wgpu::ComputePipeline& Get() const { return m_Pipeline; }

	private:
		ComputePipelineDesc m_Desc;
		PipelineGroups m_Groups;
		wgpu::ComputePipeline m_Pipeline;
	};

	class WebGPUVertexInputLayout final : public VertexInputLayout
	{
	public:
		WebGPUVertexInputLayout(const VertexAttributeDesc* attributes, uint32_t count) : m_Attributes(attributes, attributes + count) {}
		uint32_t GetNumAttributes() const override { return (uint32_t)m_Attributes.size(); }
		const VertexAttributeDesc* GetAttributeDesc(uint32_t index) const override { return index < m_Attributes.size() ? &m_Attributes[index] : nullptr; }

	private:
		std::vector<VertexAttributeDesc> m_Attributes;
	};
}
