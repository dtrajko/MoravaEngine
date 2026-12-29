#pragma once

#include "RHI/D3D12/D3D12Common.h"

#include <array>
#include <memory>


/**
 * Shaders, binding layouts and sets, and pipelines on DirectX 12.
 *
 * A shader is DXIL, whose registers follow from the GLSL (Assets/ShaderCompile, CompileDXIL): a binding set is a register space,
 * 0 to 3, and a binding keeps its number, as t (read), u (written), b (constants) or s (samplers). A combined sampler has its
 * texture's number. In space 4 is what DirectX 12 lacks and the backend gives: b0 the draw's first vertex and instance, b1 the
 * clip space's y direction, b2 the draw constants, b3 a dispatch's thread groups. In space 5, for the pipelines with a bindless
 * table, all of the heap as raw buffers: what a Buffer::GetShaderAddress leads to.
 *
 * A pipeline's root signature is made from its binding layouts, one for all pipelines with the same ones: a table of resources
 * and one of samplers for each set, and space 4's constants. A binding set is a range of the heap the shaders see, written once.
 */
namespace RHI::D3D12
{
	class D3D12Buffer;

	constexpr uint32_t DrawSpace = 4;
	constexpr uint32_t BufferSpace = 5;
	// The sampler of a combined one may also be bound at its texture's slot plus this (as on WebGPU)
	constexpr uint32_t CombinedSamplerOffset = 128;

	class D3D12Shader final : public Shader
	{
	public:
		D3D12Shader(const ShaderDesc& desc, const void* dxil, size_t size)
			: m_Desc(desc), m_Bytes(static_cast<const uint8_t*>(dxil), static_cast<const uint8_t*>(dxil) + size) {}
		const ShaderDesc& GetDesc() const override { return m_Desc; }
		D3D12_SHADER_BYTECODE Get() const { return { m_Bytes.data(), m_Bytes.size() }; }

	private:
		ShaderDesc m_Desc;
		std::vector<uint8_t> m_Bytes;
	};

	class D3D12BindingLayout final : public BindingLayout
	{
	public:
		explicit D3D12BindingLayout(const BindingLayoutDesc& desc);
		explicit D3D12BindingLayout(const BindlessLayoutDesc& desc);   // one entry: the table
		const BindingLayoutDesc* GetDesc() const override { return m_IsBindless ? nullptr : &m_Desc; }
		bool IsBindless() const { return m_IsBindless; }
		uint32_t GetRegisterSpace() const { return m_Desc.RegisterSpace; }
		ShaderType GetVisibility() const { return m_Desc.Visibility; }

		struct Entry
		{
			uint32_t Slot = 0;
			ResourceType Type = ResourceType::None;
			uint32_t Size = 1;
			uint32_t Offset = 0;       // in the set's table (of resources or of samplers)
		};
		// A storage buffer has two descriptors for each element, to read and to write: a shader that declares it readonly reads it by
		// a t register, one that doesn't by a u register, and the layout doesn't say which. The reading ones are at Offset, the writing ones after them
		std::vector<Entry> Resources, Samplers;
		uint32_t ResourceCount = 0;    // descriptors
		uint32_t SamplerCount = 0;
		uint32_t DrawConstantsSize = 0;

	private:
		BindingLayoutDesc m_Desc;
		bool m_IsBindless = false;
	};

	class D3D12BindingSet final : public BindingSet
	{
	public:
		D3D12BindingSet(const BindingSetDesc& desc, D3D12BindingLayout* layout) : m_Desc(desc), m_Layout(layout) {}
		~D3D12BindingSet() override;
		bool Create(D3D12Device& device);

		const BindingSetDesc* GetDesc() const override { return &m_Desc; }
		BindingLayout* GetLayout() const override { return m_Layout.Get(); }
		uint32_t GetRegisterSpace() const { return m_Layout->GetDesc()->RegisterSpace; }

		uint32_t GetResources() const { return m_Resources; }  // DescriptorHeap::None: none
		uint32_t GetSamplers() const { return m_Samplers; }
		// Those of its buffers the CPU writes (D3D12Buffer::LastUse)
		const std::vector<D3D12Buffer*>& GetWrittenBuffers() const { return m_WrittenBuffers; }

	private:
		BindingSetDesc m_Desc;
		RefCountPtr<BindingLayout> m_Layout;
		std::vector<ResourceHandle> m_Kept;
		std::vector<D3D12Buffer*> m_WrittenBuffers;
		uint32_t m_Resources = DescriptorHeap::None, m_ResourceCount = 0;
		uint32_t m_Samplers = DescriptorHeap::None;
	};

	// A range of the shaders' heap as long as its layout's MaxCapacity, written one element at a time
	class D3D12BindlessTable final : public BindlessTable
	{
	public:
		explicit D3D12BindlessTable(D3D12BindingLayout* layout) : m_Layout(layout) {}
		~D3D12BindlessTable() override;
		bool Create(D3D12Device& device);
		bool Write(D3D12Device& device, const BindingSetItem& item);

		const BindingSetDesc* GetDesc() const override { return nullptr; }
		BindingLayout* GetLayout() const override { return m_Layout.Get(); }
		uint32_t GetCapacity() const override { return static_cast<D3D12BindingLayout*>(m_Layout.Get())->ResourceCount; }
		uint32_t GetRegisterSpace() const { return static_cast<D3D12BindingLayout*>(m_Layout.Get())->GetRegisterSpace(); }
		uint32_t GetResources() const { return m_Resources; }

	private:
		RefCountPtr<BindingLayout> m_Layout;
		uint32_t m_Resources = DescriptorHeap::None;
		ComPtr<ID3D12Resource> m_Black;   // one black pixel: what the elements not written yet show
	};

	// A root signature and where its parameters are (-1: it has none)
	struct RootLayout
	{
		ComPtr<ID3D12RootSignature> Signature;
		std::array<int, MaxBindingLayouts> Resources = { -1, -1, -1, -1 };
		std::array<int, MaxBindingLayouts> Samplers = { -1, -1, -1, -1 };
		int FirstVertex = -1;
		int ClipY = -1;
		int DrawConstants = -1;
		int ThreadGroups = -1;
		int Buffers = -1;          // (with a bindless table) all of the heap as buffers: the same for every pipeline
		uint32_t DrawConstantsSize = 0;
	};

	// The root signatures made so far
	class RootLayouts
	{
	public:
		const RootLayout* Get(D3D12Device& device, const std::vector<BindingLayoutHandle>& layouts, bool compute, const std::string& name); // null: not made
		void Clear() { m_Layouts.clear(); }

	private:
		std::mutex m_Mutex;
		std::map<std::string, std::unique_ptr<RootLayout>> m_Layouts; // by the signature as it is serialized
	};

	class D3D12VertexInputLayout final : public VertexInputLayout
	{
	public:
		D3D12VertexInputLayout(const VertexAttributeDesc* attributes, uint32_t count);
		uint32_t GetNumAttributes() const override { return (uint32_t)m_Attributes.size(); }
		const VertexAttributeDesc* GetAttributeDesc(uint32_t index) const override { return index < m_Attributes.size() ? &m_Attributes[index] : nullptr; }
		const std::vector<D3D12_INPUT_ELEMENT_DESC>& GetElements() const { return m_Elements; }
		uint32_t GetStride(uint32_t slot) const { return slot < m_Strides.size() ? m_Strides[slot] : 0; }

	private:
		std::vector<VertexAttributeDesc> m_Attributes;
		std::vector<D3D12_INPUT_ELEMENT_DESC> m_Elements;
		std::vector<uint32_t> m_Strides; // by vertex buffer slot
	};

	class D3D12GraphicsPipeline final : public GraphicsPipeline
	{
	public:
		D3D12GraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& info) : m_Desc(desc), m_FramebufferInfo(info) {}
		bool Create(D3D12Device& device);

		const GraphicsPipelineDesc& GetDesc() const override { return m_Desc; }
		const FramebufferInfo& GetFramebufferInfo() const override { return m_FramebufferInfo; }
		ID3D12PipelineState* Get() const { return m_Pipeline.Get(); }
		const RootLayout& GetLayout() const { return *m_Layout; }
		D3D_PRIMITIVE_TOPOLOGY GetTopology() const { return m_Topology; }
		uint32_t GetVertexStride(uint32_t slot) const;
		bool HasBlendConstants() const { return m_HasBlendConstants; }

	private:
		GraphicsPipelineDesc m_Desc;
		FramebufferInfo m_FramebufferInfo;
		const RootLayout* m_Layout = nullptr;
		ComPtr<ID3D12PipelineState> m_Pipeline;
		D3D_PRIMITIVE_TOPOLOGY m_Topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
		bool m_HasBlendConstants = false;
	};

	class D3D12ComputePipeline final : public ComputePipeline
	{
	public:
		explicit D3D12ComputePipeline(const ComputePipelineDesc& desc) : m_Desc(desc) {}
		bool Create(D3D12Device& device);

		const ComputePipelineDesc& GetDesc() const override { return m_Desc; }
		ID3D12PipelineState* Get() const { return m_Pipeline.Get(); }
		const RootLayout& GetLayout() const { return *m_Layout; }

	private:
		ComputePipelineDesc m_Desc;
		const RootLayout* m_Layout = nullptr;
		ComPtr<ID3D12PipelineState> m_Pipeline;
	};
}
