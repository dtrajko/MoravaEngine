#include "PassHelpers.h"
#include "Bindings.h"
#include "Profiler.h"
#include "Upload.h"

#include "Renderer/Resources/RenderServices.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>


namespace PassHelpers
{
	namespace
	{
		RHI::BufferHandle s_QuadVertices, s_QuadIndices;
		uint32_t s_QuadIndexCount = 0;
		RHI::VertexInputLayoutHandle s_QuadInput;
		RHI::SamplerHandle s_Samplers[4];
	}

	void Init(RHI::Buffer* quadVertices, RHI::Buffer* quadIndices, uint32_t quadIndexCount)
	{
		RHI::Device* device = RHI::GetDevice();
		s_QuadVertices = quadVertices;
		s_QuadIndices = quadIndices;
		s_QuadIndexCount = quadIndexCount;

		RHI::VertexAttributeDesc attributes[2];
		attributes[0].Name = "a_Position";
		attributes[0].Format = RHI::Format::RGB32_FLOAT;
		attributes[0].ElementStride = 5 * sizeof(float);
		attributes[1].Name = "a_TexCoord";
		attributes[1].Format = RHI::Format::RG32_FLOAT;
		attributes[1].Offset = 3 * sizeof(float);
		attributes[1].ElementStride = 5 * sizeof(float);
		s_QuadInput = device->CreateVertexInputLayout(attributes, 2, nullptr);

	}

	// The shaders' own (Include/Samplers.glslh)
	static void CreateSamplers()
	{
		RHI::Device* device = RHI::GetDevice();
		RHI::SamplerDesc desc;
		desc.MaxLod = 1000.0f;
		desc.AddressU = desc.AddressV = desc.AddressW = RHI::SamplerAddressMode::Wrap;
		desc.DebugName = "s_LinearRepeat";
		s_Samplers[0] = device->CreateSampler(desc);
		desc.AddressU = desc.AddressV = desc.AddressW = RHI::SamplerAddressMode::Clamp;
		desc.DebugName = "s_LinearClamp";
		s_Samplers[1] = device->CreateSampler(desc);
		desc.MinFilter = desc.MagFilter = desc.MipFilter = false;
		desc.DebugName = "s_NearestClamp";
		s_Samplers[2] = device->CreateSampler(desc);
		desc = RHI::SamplerDesc();
		desc.MipFilter = false;
		desc.AddressU = desc.AddressV = desc.AddressW = RHI::SamplerAddressMode::Border;
		desc.BorderColor = RHI::Color(1.0f, 1.0f, 1.0f, 1.0f);
		desc.ReductionType = RHI::SamplerReductionType::Comparison;
		desc.ComparisonFunc = RHI::ComparisonFunc::LessOrEqual;
		desc.MaxLod = 0.0f;
		desc.DebugName = "s_ShadowCompare";
		s_Samplers[3] = device->CreateSampler(desc);
	}

	void Shutdown()
	{
		s_QuadVertices = s_QuadIndices = nullptr;
		s_QuadInput = nullptr;
		for (RHI::SamplerHandle& sampler : s_Samplers)
		{
			sampler = nullptr;
		}
	}

	RHI::Sampler* GetSampler(SharedSampler sampler)
	{
		if (!s_Samplers[0])
		{
			CreateSamplers(); // (the first pass that needs one may be made before Init)
		}
		return s_Samplers[(uint32_t)sampler - (uint32_t)SharedSampler::LinearRepeat].Get();
	}

	void AddSamplers(RHI::BindingLayoutDesc& desc, std::initializer_list<SharedSampler> samplers)
	{
		for (SharedSampler sampler : samplers)
		{
			desc.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::Sampler, (uint32_t)sampler));
		}
	}

	void AddSamplers(RHI::BindingSetDesc& desc, std::initializer_list<SharedSampler> samplers)
	{
		for (SharedSampler sampler : samplers)
		{
			desc.Bindings.push_back(RHI::BindingSetItem::Sampler((uint32_t)sampler, GetSampler(sampler)));
		}
	}

	RHI::ShaderHandle LoadShader(const std::string& name, RHI::ShaderType stage)
	{
		Ref<Shader> shader = RenderServices::GetShaderLibrary()->Get(name);
		const ShaderBinary binary = shader ? shader->GetBinary(stage) : ShaderBinary();
		if (!binary)
		{
			Log::GetLogger()->error("{0}: no binary of that stage for the RHI's shader", name);
			return nullptr;
		}
		RHI::ShaderDesc desc;
		desc.ShaderType = stage;
		desc.DebugName = name;
		return RHI::GetDevice()->CreateShader(desc, binary.Data, binary.Size);
	}

	RHI::VertexInputLayout* GetQuadInputLayout()
	{
		return s_QuadInput.Get();
	}

	RHI::Buffer* GetQuadVertices()
	{
		return s_QuadVertices.Get();
	}

	RHI::Buffer* GetQuadIndices()
	{
		return s_QuadIndices.Get();
	}

	uint32_t GetQuadIndexCount()
	{
		return s_QuadIndexCount;
	}

	RHI::RenderState QuadRenderState()
	{
		RHI::RenderState state;
		state.RasterState.CullMode = RHI::RasterCullMode::None;
		state.DepthStencilState.DepthTestEnable = false;
		state.DepthStencilState.DepthWriteEnable = false;
		return state;
	}

	glm::vec2 PictureTarget::GetTurn() const
	{
		static constexpr float cosines[4] = { 1.0f, 0.0f, -1.0f, 0.0f };
		return glm::vec2(cosines[Turns % 4], cosines[(Turns + 3) % 4]);
	}

	void DrawQuad(RHI::CommandList* commandList, RHI::GraphicsPipeline* pipeline, const std::vector<RHI::BindingSet*>& bindings, uint32_t width,
		uint32_t height, const void* constants, size_t constantsSize, bool flipped)
	{
		if (!pipeline)
		{
			return;
		}
		RHI::GraphicsState state;
		state.Pipeline = pipeline;
		state.Bindings = bindings;
		state.VertexBuffers = { { s_QuadVertices.Get(), 0, 0 } };
		state.IndexBuffer = { s_QuadIndices.Get(), RHI::Format::R32_UINT, 0 };
		RHI::Viewport viewport;
		viewport.MaxX = (float)width;
		viewport.MinY = flipped ? (float)height : 0.0f;
		viewport.MaxY = flipped ? 0.0f : (float)height;
		state.Viewport.Viewports = { viewport };
		commandList->SetGraphicsState(state);
		if (constants && constantsSize > 0)
		{
			commandList->SetDrawConstants(constants, constantsSize);
		}
		RHI::DrawArguments draw;
		draw.VertexCount = s_QuadIndexCount;
		commandList->DrawIndexed(draw);
	}

	void BeginRenderPass(RHI::CommandList* commandList, RHI::Texture* color, RHI::LoadOp load, const RHI::Color& clearColor, RHI::Texture* depth,
		const char* name)
	{
		RHI::RenderPassDesc desc;
		RHI::RenderPassDesc::ColorTarget target;
		target.Attachment.Texture = color;
		target.Load = load;
		target.ClearColor = clearColor;
		desc.ColorTargets.push_back(target);
		if (depth)
		{
			desc.Depth.Attachment.Texture = depth;
			desc.Depth.DepthStore = RHI::StoreOp::DontCare;
		}
		desc.DebugName = name;
		commandList->BeginRenderPass(desc);
		commandList->ClearState(); // (nothing kept from the pass before)
	}

	void BeginAfterScenePass(RHI::CommandList* commandList, RHI::Texture* color, RHI::Texture* depth, const char* name)
	{
		RHI::RenderPassDesc desc;
		RHI::RenderPassDesc::ColorTarget target;
		target.Attachment.Texture = color;
		target.Load = RHI::LoadOp::Load;
		desc.ColorTargets.push_back(target);
		desc.Depth.Attachment.Texture = depth;
		desc.Depth.Attachment.IsReadOnly = true;
		desc.Depth.DepthLoad = RHI::LoadOp::Load;
		desc.Depth.StencilLoad = RHI::LoadOp::Load;
		desc.Depth.StencilStore = RHI::StoreOp::Store;
		desc.DebugName = name;
		commandList->BeginRenderPass(desc);
		commandList->ClearState(); // (nothing kept from the pass before)
	}

	void EndAfterScenePass(RHI::CommandList* commandList, RHI::Texture* color)
	{
		commandList->EndRenderPass();
		commandList->SetTextureState(color, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
		commandList->CommitBarriers();
	}

	bool LoadShaders(const std::string& name, RHI::GraphicsPipelineDesc& desc)
	{
		desc.VS = LoadShader(name, RHI::ShaderType::Vertex);
		desc.FS = LoadShader(name, RHI::ShaderType::Fragment);
		return desc.VS && desc.FS;
	}

	RHI::GraphicsPipelineHandle CreatePipeline(const RHI::GraphicsPipelineDesc& desc, const RHI::FramebufferInfo& target, const std::string& name)
	{
		RHI::GraphicsPipelineHandle pipeline = desc.VS ? RHI::GetDevice()->CreateGraphicsPipeline(desc, target) : nullptr;
		if (!pipeline)
		{
			Log::GetLogger()->error("{0}: no RHI pipeline", name);
		}
		return pipeline;
	}

	MappedConstantBuffer MappedConstantBuffer::Create(uint32_t size, const char* name)
	{
		MappedConstantBuffer result;
		RHI::BufferDesc desc;
		desc.ByteSize = size;
		desc.IsConstantBuffer = true;
		desc.CpuAccess = RHI::CpuAccess::Write;
		desc.DebugName = name;
		result.Handle = size > 0 ? RHI::GetDevice()->CreateBuffer(desc) : nullptr;
		result.Mapped = result.Handle ? RHI::GetDevice()->MapBuffer(result.Handle.Get(), RHI::CpuAccess::Write) : nullptr;
		result.Size = result.Mapped ? size : 0;
		if (result.Mapped)
		{
			std::memset(result.Mapped, 0, size);
		}
		return result;
	}

	void MappedConstantBuffer::WriteMapped(const void* data, uint32_t size) const
	{
		if (Mapped && data)
		{
			std::memcpy(Mapped, data, std::min(size, Size));
		}
	}

	RHI::ComputePipelineHandle CreateComputePipeline(const std::string& shaderName, std::vector<RHI::BindingLayoutHandle> layouts)
	{
		RHI::ComputePipelineDesc desc;
		desc.CS = LoadShader(shaderName, RHI::ShaderType::Compute);
		desc.BindingLayouts = std::move(layouts);
		const bool drawSpaceTaken = std::any_of(desc.BindingLayouts.begin(), desc.BindingLayouts.end(), [](const RHI::BindingLayoutHandle& layout)
		{
			return layout && layout->GetDesc() && layout->GetDesc()->RegisterSpace == Bindings::DrawSetIndex;
		});
		if (!drawSpaceTaken)
		{
			desc.BindingLayouts.push_back(Bindings::GetDrawLayout());
		}
		RHI::ComputePipelineHandle pipeline = desc.CS ? RHI::GetDevice()->CreateComputePipeline(desc) : nullptr;
		if (!pipeline)
		{
			Log::GetLogger()->error("{0}: no RHI compute pipeline", shaderName);
		}
		return pipeline;
	}

	RHI::TextureHandle CreateComputeTexture(RHI::Format format, uint32_t width, uint32_t height, const char* name, uint32_t mipLevels, float clearValue)
	{
		RHI::TextureDesc desc;
		desc.Width = width;
		desc.Height = height;
		desc.MipLevels = mipLevels;
		desc.Format = format;
		desc.IsStorage = true;
		desc.InitialState = RHI::ResourceStates::ShaderResource;
		desc.KeepInitialState = true;
		desc.DebugName = name;
		const RHI::TextureHandle texture = RHI::GetDevice()->CreateTexture(desc);
		Upload::ClearTextures({ texture.Get() }, clearValue);
		return texture;
	}

	ComputeLayout ComputeLayout::Create(uint32_t registerSpace, uint32_t textures, uint32_t storageTextures, std::initializer_list<SharedSampler> samplers)
	{
		ComputeLayout result;
		result.TextureCount = textures;
		result.Samplers = samplers;
		RHI::BindingLayoutDesc desc;
		desc.Visibility = RHI::ShaderType::Compute;
		desc.RegisterSpace = registerSpace;
		for (uint32_t slot = 0; slot < textures + storageTextures; slot++)
		{
			desc.Bindings.push_back(RHI::BindingLayoutItem::Make(slot < textures ? RHI::ResourceType::Texture : RHI::ResourceType::StorageTexture, slot));
		}
		AddSamplers(desc, samplers);
		result.Layout = RHI::GetDevice()->CreateBindingLayout(desc);
		return result;
	}

	RHI::BindingSetHandle ComputeLayout::CreateSet(const std::vector<ComputeTexture>& textures, const std::vector<ComputeTexture>& storageTextures) const
	{
		RHI::BindingSetDesc desc;
		uint32_t slot = 0;
		for (const ComputeTexture& texture : textures)
		{
			desc.Bindings.push_back(RHI::BindingSetItem::Texture(slot++, texture.Texture, texture.Mip == ComputeTexture::AllMips ? RHI::AllSubresources :
				RHI::TextureSubresourceRange(texture.Mip, 1, 0, 1)));
		}
		for (const ComputeTexture& texture : storageTextures)
		{
			desc.Bindings.push_back(RHI::BindingSetItem::StorageTexture(slot++, texture.Texture,
				RHI::TextureSubresourceRange(texture.Mip == ComputeTexture::AllMips ? 0 : texture.Mip, 1, 0, 1)));
		}
		for (SharedSampler sampler : Samplers)
		{
			AddSamplers(desc, { sampler });
		}
		return RHI::GetDevice()->CreateBindingSet(desc, Layout.Get());
	}

	void DispatchOver(RHI::CommandList* commandList, RHI::ComputePipeline* pipeline, const std::vector<RHI::BindingSet*>& bindings,
		const void* constants, size_t constantsSize, uint32_t width, uint32_t height)
	{
		if (!pipeline)
		{
			return;
		}
		RHI::ComputeState state;
		state.Pipeline = pipeline;
		state.Bindings = bindings;
		commandList->SetComputeState(state);
		commandList->SetDrawConstants(constants, constantsSize);
		commandList->Dispatch((width + 7) / 8, (height + 7) / 8);
	}

	RHI::RenderState BlendedRenderState()
	{
		RHI::RenderState state;
		state.RasterState.CullMode = RHI::RasterCullMode::None;
		state.RasterState.FrontCounterClockwise = true;
		state.DepthStencilState.DepthTestEnable = true;
		state.DepthStencilState.DepthWriteEnable = true;
		state.DepthStencilState.DepthFunc = RHI::ComparisonFunc::LessOrEqual;
		RHI::BlendState::RenderTarget& target = state.BlendState.Targets[0];
		target.BlendEnable = true;
		target.SrcBlend = RHI::BlendFactor::SrcAlpha;
		target.DestBlend = RHI::BlendFactor::InvSrcAlpha;
		target.SrcBlendAlpha = RHI::BlendFactor::One;
		target.DestBlendAlpha = RHI::BlendFactor::Zero;
		return state;
	}

	// ---- Meshes

	namespace
	{
		struct MeshAttribute
		{
			const char* Name;
			RHI::Format Format;
			uint32_t Offset;
		};
		constexpr MeshAttribute MeshAttributes[] = {
			{ "a_Position",    RHI::Format::RGB32_FLOAT,  0 },
			{ "a_Normal",      RHI::Format::RGB32_FLOAT,  12 },
			{ "a_Tangent",     RHI::Format::RGB32_FLOAT,  24 },
			{ "a_Binormal",    RHI::Format::RGB32_FLOAT,  36 },
			{ "a_TexCoord",    RHI::Format::RG32_FLOAT,   48 },
			{ "a_BoneIndices", RHI::Format::RGBA32_SINT,  56 }, // (skinned only)
			{ "a_BoneWeights", RHI::Format::RGBA32_FLOAT, 72 },
		};
		constexpr uint32_t StaticAttributeCount = 5, SkinnedAttributeCount = 7;
		constexpr uint32_t StaticVertexStride = 56, SkinnedVertexStride = 88;
	}

	RHI::VertexInputLayoutHandle CreateMeshInputLayout(MeshVertex vertex, const std::vector<uint32_t>& usedLocations, bool instanceTransform,
		RHI::Shader* vertexShader)
	{
		const bool skinned = vertex == MeshVertex::Skinned;
		const uint32_t count = skinned ? SkinnedAttributeCount : StaticAttributeCount;
		std::vector<uint32_t> locations = usedLocations;
		if (locations.empty())
		{
			for (uint32_t location = 0; location < count; location++)
			{
				locations.push_back(location);
			}
		}
		std::vector<RHI::VertexAttributeDesc> attributes;
		for (uint32_t location : locations)
		{
			if (location >= count)
			{
				Log::GetLogger()->error("Mesh vertex input: location {0} isn't in the {1} vertex", location, skinned ? "skinned" : "static");
				continue;
			}
			RHI::VertexAttributeDesc attribute;
			attribute.Name = MeshAttributes[location].Name;
			attribute.Format = MeshAttributes[location].Format;
			attribute.Offset = MeshAttributes[location].Offset;
			attribute.ElementStride = skinned ? SkinnedVertexStride : StaticVertexStride;
			attribute.Location = location;
			attributes.push_back(attribute);
		}
		if (instanceTransform)
		{
			RHI::VertexAttributeDesc transform;
			transform.Name = "a_InstanceTransform";
			transform.Format = RHI::Format::RGBA32_FLOAT;
			transform.ArraySize = 4;
			transform.BufferIndex = 1;
			transform.ElementStride = (uint32_t)sizeof(glm::mat4);
			transform.IsInstanced = true;
			transform.Location = MeshInstanceLocation;
			attributes.push_back(transform);
		}
		return RHI::GetDevice()->CreateVertexInputLayout(attributes.data(), (uint32_t)attributes.size(), vertexShader);
	}

	RHI::VertexInputLayoutHandle CreateMeshInstanceInputLayout(MeshVertex vertex, RHI::Shader* vertexShader)
	{
		const bool skinned = vertex == MeshVertex::Skinned;
		const uint32_t count = skinned ? SkinnedAttributeCount : StaticAttributeCount;
		std::vector<RHI::VertexAttributeDesc> attributes;
		for (uint32_t location = 0; location < count; location++)
		{
			RHI::VertexAttributeDesc attribute;
			attribute.Name = MeshAttributes[location].Name;
			attribute.Format = MeshAttributes[location].Format;
			attribute.Offset = MeshAttributes[location].Offset;
			attribute.ElementStride = skinned ? SkinnedVertexStride : StaticVertexStride;
			attribute.BufferIndex = 1;
			attribute.IsInstanced = true;
			attribute.Location = location;
			attributes.push_back(attribute);
		}
		return RHI::GetDevice()->CreateVertexInputLayout(attributes.data(), (uint32_t)attributes.size(), vertexShader);
	}

	void DrawState::Reset(uint32_t width, uint32_t height)
	{
		State = RHI::GraphicsState();
		RHI::Viewport viewport;
		viewport.MaxX = (float)width;
		viewport.MaxY = (float)height;
		State.Viewport.Viewports = { viewport };
	}

	bool DrawState::Set(RHI::GraphicsPipeline* pipeline, std::initializer_list<RHI::BindingSet*> sets, RHI::Buffer* vertices, RHI::Buffer* indices,
		RHI::Buffer* slot1)
	{
		if (!pipeline)
		{
			return false;
		}
		const size_t vertexBuffers = vertices ? (slot1 ? 2 : 1) : 0;
		if (pipeline == State.Pipeline && std::equal(sets.begin(), sets.end(), State.Bindings.begin(), State.Bindings.end()) &&
			State.VertexBuffers.size() == vertexBuffers && (!vertices || State.VertexBuffers[0].Buffer == vertices) &&
			(!vertices || !slot1 || State.VertexBuffers[1].Buffer == slot1) && State.IndexBuffer.Buffer == indices)
		{
			return true;
		}
		State.Pipeline = pipeline;
		State.Bindings.assign(sets);
		State.VertexBuffers.clear();
		if (vertices)
		{
			State.VertexBuffers.push_back({ vertices, 0, 0 });
			if (slot1)
			{
				State.VertexBuffers.push_back({ slot1, 1, 0 });
			}
		}
		State.IndexBuffer = { indices, RHI::Format::R32_UINT, 0 };
		CommandList->SetGraphicsState(State);
		return true;
	}

	void SetMeshDrawConstants(RHI::CommandList* commandList, const glm::mat4& transform, const void* values, size_t valuesSize)
	{
		struct Constants
		{
			glm::mat4 Transform;
			uint8_t Values[64];
		} constants;
		static_assert(sizeof(Constants) == RHI::MaxDrawConstantsSize, "the mesh shaders' draw constants are 128 bytes");
		constants.Transform = transform;
		valuesSize = std::min(valuesSize, sizeof(constants.Values));
		if (valuesSize > 0)
		{
			std::memcpy(constants.Values, values, valuesSize);
		}
		commandList->SetDrawConstants(&constants, (sizeof(glm::mat4) + valuesSize + 3) & ~size_t(3));
	}

	void DrawMesh(RHI::CommandList* commandList, uint32_t indexCount, uint32_t baseIndex, uint32_t baseVertex, uint32_t instanceCount,
		uint32_t firstInstance)
	{
		RHI::DrawArguments args;
		args.VertexCount = indexCount;
		args.InstanceCount = instanceCount;
		args.StartIndexLocation = baseIndex;
		args.StartVertexLocation = baseVertex;
		args.StartInstanceLocation = firstInstance;
		commandList->DrawIndexed(args);
		Profiler::CountDraw(indexCount / 3 * instanceCount);
	}

	void DrawMeshEdges(RHI::CommandList* commandList, uint32_t indexCount, uint32_t baseIndex, uint32_t baseVertex)
	{
		RHI::DrawArguments args;
		args.VertexCount = indexCount * 2;
		args.StartIndexLocation = baseIndex * 2;
		args.StartVertexLocation = baseVertex;
		commandList->DrawIndexed(args);
		Profiler::CountDraw(indexCount / 3); // (as many as the wireframe fill of the same mesh)
	}
}

bool RHIPass::Create(const std::string& shaderName, const std::vector<RHI::BindingLayoutDesc>& layouts, const RHI::RenderState& state,
	RHI::VertexInputLayout* vertexInput)
{
	m_Name = shaderName;
	m_VertexShader = PassHelpers::LoadShader(shaderName, RHI::ShaderType::Vertex);
	m_FragmentShader = PassHelpers::LoadShader(shaderName, RHI::ShaderType::Fragment);
	m_State = state;
	m_VertexInput = vertexInput; // (null: the quad's, from PassHelpers::Init, when the first pipeline is made)
	m_Layouts.clear();
	for (const RHI::BindingLayoutDesc& desc : layouts)
	{
		m_Layouts.push_back(RHI::GetDevice()->CreateBindingLayout(desc));
	}
	m_Pipelines.clear();
	return IsValid();
}

void RHIPass::Destroy()
{
	m_VertexShader = m_FragmentShader = nullptr;
	m_Layouts.clear();
	m_VertexInput = nullptr;
	m_Pipelines.clear();
}

RHI::GraphicsPipeline* RHIPass::GetPipeline(RHI::Format colorFormat, RHI::Format depthFormat)
{
	for (const auto& [formats, pipeline] : m_Pipelines)
	{
		if (formats.first == colorFormat && formats.second == depthFormat)
		{
			return pipeline.Get();
		}
	}
	if (!IsValid())
	{
		return nullptr;
	}
	RHI::GraphicsPipelineDesc desc;
	desc.VertexInputLayout = m_VertexInput ? m_VertexInput.Get() : PassHelpers::GetQuadInputLayout();
	desc.VS = m_VertexShader;
	desc.FS = m_FragmentShader;
	desc.RenderState = m_State;
	desc.BindingLayouts = m_Layouts;
	RHI::FramebufferInfo info;
	info.ColorFormats = { colorFormat };
	info.DepthFormat = depthFormat;
	RHI::GraphicsPipelineHandle pipeline = RHI::GetDevice()->CreateGraphicsPipeline(desc, info);
	if (!pipeline)
	{
		Log::GetLogger()->error("{0}: no RHI pipeline for its target", m_Name);
	}
	m_Pipelines.push_back({ { colorFormat, depthFormat }, pipeline });
	return pipeline.Get();
}

RHI::BindingSetHandle RHIPass::CreateBindingSet(const RHI::BindingSetDesc& desc, size_t layout) const
{
	RHI::BindingLayout* bindingLayout = GetLayout(layout);
	return bindingLayout ? RHI::GetDevice()->CreateBindingSet(desc, bindingLayout) : nullptr;
}
