#include "RHI/Vulkan/VulkanPipeline.h"
#include "RHI/Vulkan/VulkanResources.h"

#include "Core/Log.h"

#include <algorithm>

// The RHI frees only what the GPU is done with (RunGarbageCollection): its calls need no wait before them
#include "Platform/Vulkan/VulkanSyncShimUndef.h"


namespace RHI::Vulkan
{
	// ---- Render passes and framebuffers

	void VulkanRenderPasses::Destroy()
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		for (const Framebuffer& framebuffer : m_Framebuffers)
		{
			vkDestroyFramebuffer(m_Device, framebuffer.Handle, nullptr);
		}
		m_Framebuffers.clear();
		for (const auto& [key, renderPass] : m_RenderPasses)
		{
			vkDestroyRenderPass(m_Device, renderPass, nullptr);
		}
		m_RenderPasses.clear();
	}

	VkRenderPass VulkanRenderPasses::GetRenderPass(const Key& key)
	{
		// The key as numbers (a map's key)
		std::vector<uint32_t> words;
		auto add = [&](const Attachment& a)
		{
			words.insert(words.end(), { (uint32_t)a.Format, (uint32_t)a.Samples, (uint32_t)a.Load, (uint32_t)a.Store, (uint32_t)a.StencilLoad,
				(uint32_t)a.StencilStore, (uint32_t)a.Layout });
		};
		words.push_back((uint32_t)key.Colors.size());
		for (const Attachment& color : key.Colors) add(color);
		words.push_back((uint32_t)key.Resolves.size());
		for (const Attachment& resolve : key.Resolves) add(resolve);
		add(key.Depth);

		std::lock_guard<std::mutex> lock(m_Mutex);
		auto found = m_RenderPasses.find(words);
		if (found != m_RenderPasses.end())
		{
			return found->second;
		}

		std::vector<VkAttachmentDescription> attachments;
		std::vector<VkAttachmentReference> colorReferences, resolveReferences;
		VkAttachmentReference depthReference = {};
		auto describe = [&](const Attachment& a)
		{
			VkAttachmentDescription description = {};
			description.format = a.Format;
			description.samples = a.Samples;
			description.loadOp = a.Load;
			description.storeOp = a.Store;
			description.stencilLoadOp = a.StencilLoad;
			description.stencilStoreOp = a.StencilStore;
			description.initialLayout = a.Layout;
			description.finalLayout = a.Layout;
			attachments.push_back(description);
			return VkAttachmentReference{ (uint32_t)attachments.size() - 1, a.Layout };
		};
		for (const Attachment& color : key.Colors) colorReferences.push_back(describe(color));
		for (const Attachment& resolve : key.Resolves) resolveReferences.push_back(describe(resolve));
		const bool hasDepth = key.Depth.Format != VK_FORMAT_UNDEFINED;
		if (hasDepth)
		{
			depthReference = describe(key.Depth);
		}

		VkSubpassDescription subpass = {};
		subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
		subpass.colorAttachmentCount = (uint32_t)colorReferences.size();
		subpass.pColorAttachments = colorReferences.data();
		subpass.pResolveAttachments = resolveReferences.empty() ? nullptr : resolveReferences.data();
		subpass.pDepthStencilAttachment = hasDepth ? &depthReference : nullptr;

		VkRenderPassCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
		info.attachmentCount = (uint32_t)attachments.size();
		info.pAttachments = attachments.data();
		info.subpassCount = 1;
		info.pSubpasses = &subpass;
		// No dependencies: the command list's barriers before and after the pass are its synchronization
		VkRenderPass renderPass = VK_NULL_HANDLE;
		if (vkCreateRenderPass(m_Device, &info, nullptr, &renderPass) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a render pass not made");
			return VK_NULL_HANDLE;
		}
		m_RenderPasses[words] = renderPass;
		return renderPass;
	}

	VkRenderPass VulkanRenderPasses::GetCompatibleRenderPass(const FramebufferInfo& info)
	{
		Key key;
		const VkSampleCountFlagBits samples = (VkSampleCountFlagBits)std::max(info.SampleCount, 1u);
		for (Format format : info.ColorFormats)
		{
			Attachment color;
			color.Format = ConvertFormat(format);
			color.Samples = samples;
			color.Layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			key.Colors.push_back(color);
		}
		if (info.DepthFormat != Format::UNKNOWN)
		{
			key.Depth.Format = ConvertFormat(info.DepthFormat);
			key.Depth.Samples = samples;
			key.Depth.Layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		}
		return GetRenderPass(key);
	}

	VkFramebuffer VulkanRenderPasses::GetFramebuffer(VkRenderPass renderPass, const std::vector<VkImageView>& views,
		const std::vector<Texture*>& textures, uint32_t width, uint32_t height, uint32_t layers)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		for (const Framebuffer& framebuffer : m_Framebuffers)
		{
			if (framebuffer.RenderPass == renderPass && framebuffer.Views == views && framebuffer.Width == width && framebuffer.Height == height &&
				framebuffer.Layers == layers)
			{
				return framebuffer.Handle;
			}
		}
		VkFramebufferCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		info.renderPass = renderPass;
		info.attachmentCount = (uint32_t)views.size();
		info.pAttachments = views.data();
		info.width = width;
		info.height = height;
		info.layers = layers;
		Framebuffer framebuffer;
		if (vkCreateFramebuffer(m_Device, &info, nullptr, &framebuffer.Handle) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a framebuffer of {0} x {1} not made", width, height);
			return VK_NULL_HANDLE;
		}
		framebuffer.RenderPass = renderPass;
		framebuffer.Views = views;
		framebuffer.Textures = textures;
		framebuffer.Width = width;
		framebuffer.Height = height;
		framebuffer.Layers = layers;
		m_Framebuffers.push_back(framebuffer);
		return framebuffer.Handle;
	}

	void VulkanRenderPasses::ForgetTexture(Texture* texture)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		auto end = std::remove_if(m_Framebuffers.begin(), m_Framebuffers.end(), [&](const Framebuffer& framebuffer)
		{
			if (std::find(framebuffer.Textures.begin(), framebuffer.Textures.end(), texture) == framebuffer.Textures.end())
			{
				return false;
			}
			vkDestroyFramebuffer(m_Device, framebuffer.Handle, nullptr);
			return true;
		});
		m_Framebuffers.erase(end, m_Framebuffers.end());
	}

	// ---- Pipeline layouts

	bool VulkanPipelineLayout::Create(VkDevice device, const std::vector<BindingLayoutHandle>& bindingLayouts, VkDescriptorSetLayout emptySetLayout)
	{
		std::vector<VkDescriptorSetLayout> setLayouts;
		for (const BindingLayoutHandle& handle : bindingLayouts)
		{
			const VulkanBindingLayout* layout = static_cast<const VulkanBindingLayout*>(handle.Get());
			if (!layout)
			{
				Log::GetLogger()->error("RHI Vulkan: a pipeline with a binding layout missing");
				return false;
			}
			const uint32_t space = layout->GetRegisterSpace();
			if (space >= MaxBindingLayouts)
			{
				Log::GetLogger()->error("RHI Vulkan: a binding layout in register space {0} (at most {1})", space, MaxBindingLayouts - 1);
				return false;
			}
			if (setLayouts.size() <= space)
			{
				setLayouts.resize(space + 1, emptySetLayout);
			}
			setLayouts[space] = layout->GetSetLayout();
			if (layout->GetDrawConstantsSize() > 0)
			{
				DrawConstantsSize = layout->GetDrawConstantsSize();
				DrawConstantsStages = layout->GetStages();
			}
		}
		VkPushConstantRange range = { DrawConstantsStages, 0, DrawConstantsSize };
		VkPipelineLayoutCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		info.setLayoutCount = (uint32_t)setLayouts.size();
		info.pSetLayouts = setLayouts.data();
		info.pushConstantRangeCount = DrawConstantsSize > 0 ? 1 : 0;
		info.pPushConstantRanges = &range;
		if (vkCreatePipelineLayout(device, &info, nullptr, &Layout) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a pipeline layout not made");
			return false;
		}
		return true;
	}

	void VulkanPipelineLayout::Destroy(VkDevice device)
	{
		if (Layout)
		{
			vkDestroyPipelineLayout(device, Layout, nullptr);
			Layout = VK_NULL_HANDLE;
		}
	}

	// ---- Graphics pipelines

	static VkPrimitiveTopology ConvertPrimitiveType(PrimitiveType type)
	{
		switch (type)
		{
		case PrimitiveType::PointList: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
		case PrimitiveType::LineList: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
		case PrimitiveType::LineStrip: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
		case PrimitiveType::TriangleStrip: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
		default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		}
	}

	static VkBlendFactor ConvertBlendFactor(BlendFactor factor)
	{
		switch (factor)
		{
		case BlendFactor::Zero: return VK_BLEND_FACTOR_ZERO;
		case BlendFactor::One: return VK_BLEND_FACTOR_ONE;
		case BlendFactor::SrcColor: return VK_BLEND_FACTOR_SRC_COLOR;
		case BlendFactor::InvSrcColor: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
		case BlendFactor::SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
		case BlendFactor::InvSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		case BlendFactor::DstAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
		case BlendFactor::InvDstAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
		case BlendFactor::DstColor: return VK_BLEND_FACTOR_DST_COLOR;
		case BlendFactor::InvDstColor: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
		case BlendFactor::SrcAlphaSaturate: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
		case BlendFactor::ConstantColor: return VK_BLEND_FACTOR_CONSTANT_COLOR;
		case BlendFactor::InvConstantColor: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
		default: return VK_BLEND_FACTOR_ONE;
		}
	}

	static bool IsConstantFactor(BlendFactor factor)
	{
		return factor == BlendFactor::ConstantColor || factor == BlendFactor::InvConstantColor;
	}

	static VkBlendOp ConvertBlendOp(BlendOp op)
	{
		switch (op)
		{
		case BlendOp::Subtract: return VK_BLEND_OP_SUBTRACT;
		case BlendOp::ReverseSubtract: return VK_BLEND_OP_REVERSE_SUBTRACT;
		case BlendOp::Min: return VK_BLEND_OP_MIN;
		case BlendOp::Max: return VK_BLEND_OP_MAX;
		default: return VK_BLEND_OP_ADD;
		}
	}

	static VkStencilOp ConvertStencilOp(StencilOp op)
	{
		switch (op)
		{
		case StencilOp::Zero: return VK_STENCIL_OP_ZERO;
		case StencilOp::Replace: return VK_STENCIL_OP_REPLACE;
		case StencilOp::IncrementAndClamp: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
		case StencilOp::DecrementAndClamp: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
		case StencilOp::Invert: return VK_STENCIL_OP_INVERT;
		case StencilOp::IncrementAndWrap: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
		case StencilOp::DecrementAndWrap: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
		default: return VK_STENCIL_OP_KEEP;
		}
	}

	static VkStencilOpState ConvertStencilOpDesc(const DepthStencilState::StencilOpDesc& desc, const DepthStencilState& state)
	{
		VkStencilOpState result = {};
		result.failOp = ConvertStencilOp(desc.FailOp);
		result.passOp = ConvertStencilOp(desc.PassOp);
		result.depthFailOp = ConvertStencilOp(desc.DepthFailOp);
		result.compareOp = ConvertComparisonFunc(desc.StencilFunc);
		result.compareMask = state.StencilReadMask;
		result.writeMask = state.StencilWriteMask;
		result.reference = state.StencilRefValue;
		return result;
	}

	NativeObject VulkanGraphicsPipeline::GetNativeObject(ObjectType type)
	{
		switch (type)
		{
		case ObjectType::VK_Pipeline: return NativeObject((uint64_t)m_Pipeline);
		case ObjectType::VK_PipelineLayout: return NativeObject((uint64_t)m_Layout.Layout);
		default: return NativeObject();
		}
	}

	bool VulkanGraphicsPipeline::Create(VkDevice device, VkRenderPass renderPass, VkDescriptorSetLayout emptySetLayout, VulkanPipelineCache& cache)
	{
		m_Device = device;
		if (!m_Desc.VS || !renderPass || !m_Layout.Create(device, m_Desc.BindingLayouts, emptySetLayout))
		{
			Log::GetLogger()->error("RHI Vulkan: a graphics pipeline without its vertex shader, render pass or layout");
			return false;
		}

		std::vector<VkPipelineShaderStageCreateInfo> stages;
		for (const ShaderHandle& shader : { m_Desc.VS, m_Desc.FS })
		{
			if (!shader)
			{
				continue;
			}
			VkPipelineShaderStageCreateInfo stage = {};
			stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
			stage.stage = (VkShaderStageFlagBits)ConvertShaderType(shader->GetDesc().ShaderType);
			stage.module = static_cast<VulkanShader*>(shader.Get())->GetModule();
			stage.pName = shader->GetDesc().EntryName.c_str();
			stages.push_back(stage);
		}

		VkPipelineVertexInputStateCreateInfo vertexInput = {};
		vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
		if (const VulkanVertexInputLayout* layout = static_cast<const VulkanVertexInputLayout*>(m_Desc.VertexInputLayout.Get()))
		{
			vertexInput.vertexBindingDescriptionCount = (uint32_t)layout->GetBindings().size();
			vertexInput.pVertexBindingDescriptions = layout->GetBindings().data();
			vertexInput.vertexAttributeDescriptionCount = (uint32_t)layout->GetVkAttributes().size();
			vertexInput.pVertexAttributeDescriptions = layout->GetVkAttributes().data();
		}

		VkPipelineInputAssemblyStateCreateInfo inputAssembly = {};
		inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
		inputAssembly.topology = ConvertPrimitiveType(m_Desc.PrimType);

		VkPipelineViewportStateCreateInfo viewport = {};
		viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
		viewport.viewportCount = 1;
		viewport.scissorCount = 1;

		const RasterState& raster = m_Desc.RenderState.RasterState;
		VkPipelineRasterizationStateCreateInfo rasterization = {};
		rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
		rasterization.polygonMode = raster.FillMode == RasterFillMode::Wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
		rasterization.cullMode = raster.CullMode == RasterCullMode::Back ? VK_CULL_MODE_BACK_BIT :
			raster.CullMode == RasterCullMode::Front ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE;
		rasterization.frontFace = raster.FrontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
		rasterization.depthClampEnable = raster.DepthClipEnable ? VK_FALSE : VK_TRUE;
		rasterization.depthBiasEnable = raster.DepthBias != 0.0f || raster.SlopeScaledDepthBias != 0.0f ? VK_TRUE : VK_FALSE;
		rasterization.depthBiasConstantFactor = raster.DepthBias;
		rasterization.depthBiasClamp = raster.DepthBiasClamp;
		rasterization.depthBiasSlopeFactor = raster.SlopeScaledDepthBias;
		rasterization.lineWidth = 1.0f;

		VkPipelineMultisampleStateCreateInfo multisample = {};
		multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
		multisample.rasterizationSamples = (VkSampleCountFlagBits)std::max(m_FramebufferInfo.SampleCount, 1u);
		multisample.alphaToCoverageEnable = m_Desc.RenderState.BlendState.AlphaToCoverageEnable ? VK_TRUE : VK_FALSE;

		const DepthStencilState& depth = m_Desc.RenderState.DepthStencilState;
		VkPipelineDepthStencilStateCreateInfo depthStencil = {};
		depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
		depthStencil.depthTestEnable = depth.DepthTestEnable ? VK_TRUE : VK_FALSE;
		depthStencil.depthWriteEnable = depth.DepthWriteEnable ? VK_TRUE : VK_FALSE;
		depthStencil.depthCompareOp = ConvertComparisonFunc(depth.DepthFunc);
		depthStencil.stencilTestEnable = depth.StencilEnable ? VK_TRUE : VK_FALSE;
		depthStencil.front = ConvertStencilOpDesc(depth.FrontFaceStencil, depth);
		depthStencil.back = ConvertStencilOpDesc(depth.BackFaceStencil, depth);

		std::vector<VkPipelineColorBlendAttachmentState> blendTargets;
		for (size_t i = 0; i < m_FramebufferInfo.ColorFormats.size() && i < MaxRenderTargets; i++)
		{
			const BlendState::RenderTarget& target = m_Desc.RenderState.BlendState.Targets[i];
			VkPipelineColorBlendAttachmentState state = {};
			state.blendEnable = target.BlendEnable ? VK_TRUE : VK_FALSE;
			state.srcColorBlendFactor = ConvertBlendFactor(target.SrcBlend);
			state.dstColorBlendFactor = ConvertBlendFactor(target.DestBlend);
			state.colorBlendOp = ConvertBlendOp(target.BlendOp);
			state.srcAlphaBlendFactor = ConvertBlendFactor(target.SrcBlendAlpha);
			state.dstAlphaBlendFactor = ConvertBlendFactor(target.DestBlendAlpha);
			state.alphaBlendOp = ConvertBlendOp(target.BlendOpAlpha);
			state.colorWriteMask = (VkColorComponentFlags)target.ColorWriteMask; // (the same bits: R 1, G 2, B 4, A 8)
			blendTargets.push_back(state);
			m_DynamicBlendConstants = m_DynamicBlendConstants || (target.BlendEnable && (IsConstantFactor(target.SrcBlend) ||
				IsConstantFactor(target.DestBlend) || IsConstantFactor(target.SrcBlendAlpha) || IsConstantFactor(target.DestBlendAlpha)));
		}
		VkPipelineColorBlendStateCreateInfo blend = {};
		blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
		blend.attachmentCount = (uint32_t)blendTargets.size();
		blend.pAttachments = blendTargets.data();

		std::vector<VkDynamicState> dynamicStates = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
		if (m_DynamicBlendConstants)
		{
			dynamicStates.push_back(VK_DYNAMIC_STATE_BLEND_CONSTANTS);
		}
		if (depth.DynamicStencilRef)
		{
			dynamicStates.push_back(VK_DYNAMIC_STATE_STENCIL_REFERENCE);
		}
		m_DrawsLines = raster.FillMode == RasterFillMode::Wireframe || m_Desc.PrimType == PrimitiveType::LineList || m_Desc.PrimType == PrimitiveType::LineStrip;
		if (m_DrawsLines)
		{
			dynamicStates.push_back(VK_DYNAMIC_STATE_LINE_WIDTH);
		}
		VkPipelineDynamicStateCreateInfo dynamic = {};
		dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		dynamic.dynamicStateCount = (uint32_t)dynamicStates.size();
		dynamic.pDynamicStates = dynamicStates.data();

		VkGraphicsPipelineCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
		info.stageCount = (uint32_t)stages.size();
		info.pStages = stages.data();
		info.pVertexInputState = &vertexInput;
		info.pInputAssemblyState = &inputAssembly;
		info.pViewportState = &viewport;
		info.pRasterizationState = &rasterization;
		info.pMultisampleState = &multisample;
		info.pDepthStencilState = &depthStencil;
		info.pColorBlendState = &blend;
		info.pDynamicState = &dynamic;
		info.layout = m_Layout.Layout;
		info.renderPass = renderPass;
		const VulkanPipelineCache::Time start = std::chrono::steady_clock::now();
		const VkResult result = vkCreateGraphicsPipelines(device, cache.Get(), 1, &info, nullptr, &m_Pipeline);
		cache.NoteMade(start);
		if (result != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: graphics pipeline ({0}) not made", m_Desc.VS->GetDesc().DebugName);
			return false;
		}
		SetObjectName(device, VK_OBJECT_TYPE_PIPELINE, (uint64_t)m_Pipeline, m_Desc.VS->GetDesc().DebugName);
		return true;
	}

	void VulkanGraphicsPipeline::DestroyNative()
	{
		if (m_Pipeline)
		{
			vkDestroyPipeline(m_Device, m_Pipeline, nullptr);
			m_Pipeline = VK_NULL_HANDLE;
		}
		m_Layout.Destroy(m_Device);
	}

	// ---- Compute pipelines

	NativeObject VulkanComputePipeline::GetNativeObject(ObjectType type)
	{
		switch (type)
		{
		case ObjectType::VK_Pipeline: return NativeObject((uint64_t)m_Pipeline);
		case ObjectType::VK_PipelineLayout: return NativeObject((uint64_t)m_Layout.Layout);
		default: return NativeObject();
		}
	}

	bool VulkanComputePipeline::Create(VkDevice device, VkDescriptorSetLayout emptySetLayout, VulkanPipelineCache& cache)
	{
		m_Device = device;
		if (!m_Desc.CS || !m_Layout.Create(device, m_Desc.BindingLayouts, emptySetLayout))
		{
			Log::GetLogger()->error("RHI Vulkan: a compute pipeline without its shader or layout");
			return false;
		}
		VkComputePipelineCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
		info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		info.stage.module = static_cast<VulkanShader*>(m_Desc.CS.Get())->GetModule();
		info.stage.pName = m_Desc.CS->GetDesc().EntryName.c_str();
		info.layout = m_Layout.Layout;
		const VulkanPipelineCache::Time start = std::chrono::steady_clock::now();
		const VkResult result = vkCreateComputePipelines(device, cache.Get(), 1, &info, nullptr, &m_Pipeline);
		cache.NoteMade(start);
		if (result != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: compute pipeline ({0}) not made", m_Desc.CS->GetDesc().DebugName);
			return false;
		}
		SetObjectName(device, VK_OBJECT_TYPE_PIPELINE, (uint64_t)m_Pipeline, m_Desc.CS->GetDesc().DebugName);
		return true;
	}

	void VulkanComputePipeline::DestroyNative()
	{
		if (m_Pipeline)
		{
			vkDestroyPipeline(m_Device, m_Pipeline, nullptr);
			m_Pipeline = VK_NULL_HANDLE;
		}
		m_Layout.Destroy(m_Device);
	}
}
