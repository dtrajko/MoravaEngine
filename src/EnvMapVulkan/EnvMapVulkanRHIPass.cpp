#include "EnvMapVulkanRHIPass.h"

#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#include "H2M/Renderer/RendererH2M.h"

#include "Core/Log.h"


namespace EnvMapVulkanRHI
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

		// As VulkanShaderH2M::GetSharedSampler makes them for the passes that still bind them themselves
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
		H2M::RefH2M<H2M::VulkanShaderH2M> shader = H2M::RendererH2M::GetShaderLibrary()->Get(name).As<H2M::VulkanShaderH2M>();
		const VkShaderStageFlagBits vkStage = stage == RHI::ShaderType::Vertex ? VK_SHADER_STAGE_VERTEX_BIT :
			stage == RHI::ShaderType::Fragment ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_COMPUTE_BIT;
		const std::vector<uint32_t>* spirv = shader ? shader->GetSPIRV(vkStage) : nullptr;
		if (!spirv)
		{
			Log::GetLogger()->error("{0}: no SPIR-V of that stage for the RHI's shader", name);
			return nullptr;
		}
		RHI::ShaderDesc desc;
		desc.ShaderType = stage;
		desc.DebugName = name;
		return RHI::GetDevice()->CreateShader(desc, spirv->data(), spirv->size() * sizeof(uint32_t));
	}

	RHI::VertexInputLayout* GetQuadInputLayout()
	{
		return s_QuadInput.Get();
	}

	RHI::RenderState QuadRenderState()
	{
		RHI::RenderState state;
		state.RasterState.CullMode = RHI::RasterCullMode::None;
		state.DepthStencilState.DepthTestEnable = false;
		state.DepthStencilState.DepthWriteEnable = false;
		return state;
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
		commandList->ClearState(); // (the frame's Vulkan commands before it bound their own)
	}
}

bool EnvMapVulkanRHIPass::Create(const std::string& shaderName, const std::vector<RHI::BindingLayoutDesc>& layouts, const RHI::RenderState& state,
	RHI::VertexInputLayout* vertexInput)
{
	m_Name = shaderName;
	m_VertexShader = EnvMapVulkanRHI::LoadShader(shaderName, RHI::ShaderType::Vertex);
	m_FragmentShader = EnvMapVulkanRHI::LoadShader(shaderName, RHI::ShaderType::Fragment);
	m_State = state;
	m_VertexInput = vertexInput; // (null: the quad's, from EnvMapVulkanRHI::Init, when the first pipeline is made)
	m_Layouts.clear();
	for (const RHI::BindingLayoutDesc& desc : layouts)
	{
		m_Layouts.push_back(RHI::GetDevice()->CreateBindingLayout(desc));
	}
	m_Pipelines.clear();
	return IsValid();
}

void EnvMapVulkanRHIPass::Destroy()
{
	m_VertexShader = m_FragmentShader = nullptr;
	m_Layouts.clear();
	m_VertexInput = nullptr;
	m_Pipelines.clear();
}

RHI::GraphicsPipeline* EnvMapVulkanRHIPass::GetPipeline(RHI::Format colorFormat, RHI::Format depthFormat)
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
	desc.VertexInputLayout = m_VertexInput ? m_VertexInput.Get() : EnvMapVulkanRHI::GetQuadInputLayout();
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

RHI::BindingSetHandle EnvMapVulkanRHIPass::CreateBindingSet(const RHI::BindingSetDesc& desc, size_t layout) const
{
	RHI::BindingLayout* bindingLayout = GetLayout(layout);
	return bindingLayout ? RHI::GetDevice()->CreateBindingSet(desc, bindingLayout) : nullptr;
}
