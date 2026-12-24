#include "RHI/WebGPU/WebGPUDevice.h"

#include "Core/Log.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>


namespace RHI::WebGPU
{
	// ---- Shaders

	static wgpu::TextureSampleType SampleType(std::string_view component)
	{
		return component == "i32" ? wgpu::TextureSampleType::Sint : component == "u32" ? wgpu::TextureSampleType::Uint : wgpu::TextureSampleType::Float;
	}

	static wgpu::TextureViewDimension ViewDimension(std::string_view name)
	{
		// (the longer names first: each is the beginning of a type's name after "texture_")
		if (name.find("cube_array") != std::string_view::npos) return wgpu::TextureViewDimension::CubeArray;
		if (name.find("cube") != std::string_view::npos) return wgpu::TextureViewDimension::Cube;
		if (name.find("2d_array") != std::string_view::npos) return wgpu::TextureViewDimension::e2DArray;
		if (name.find("3d") != std::string_view::npos) return wgpu::TextureViewDimension::e3D;
		if (name.find("1d") != std::string_view::npos) return wgpu::TextureViewDimension::e1D;
		return wgpu::TextureViewDimension::e2D;
	}

	static wgpu::TextureFormat StorageFormat(std::string_view name)
	{
		static const std::map<std::string_view, wgpu::TextureFormat> formats = {
			{ "r8unorm", wgpu::TextureFormat::R8Unorm }, { "rg8unorm", wgpu::TextureFormat::RG8Unorm }, { "rgba8unorm", wgpu::TextureFormat::RGBA8Unorm },
			{ "rgba8uint", wgpu::TextureFormat::RGBA8Uint }, { "bgra8unorm", wgpu::TextureFormat::BGRA8Unorm }, { "r16float", wgpu::TextureFormat::R16Float },
			{ "rg16float", wgpu::TextureFormat::RG16Float }, { "rgba16float", wgpu::TextureFormat::RGBA16Float }, { "rgba16uint", wgpu::TextureFormat::RGBA16Uint },
			{ "r32uint", wgpu::TextureFormat::R32Uint }, { "r32sint", wgpu::TextureFormat::R32Sint }, { "r32float", wgpu::TextureFormat::R32Float },
			{ "rg32sint", wgpu::TextureFormat::RG32Sint }, { "rg32float", wgpu::TextureFormat::RG32Float }, { "rgba32uint", wgpu::TextureFormat::RGBA32Uint },
			{ "rgba32sint", wgpu::TextureFormat::RGBA32Sint }, { "rgba32float", wgpu::TextureFormat::RGBA32Float },
			{ "rgb10a2unorm", wgpu::TextureFormat::RGB10A2Unorm }, { "rg11b10ufloat", wgpu::TextureFormat::RG11B10Ufloat },
		};
		auto it = formats.find(name);
		return it == formats.end() ? wgpu::TextureFormat::Undefined : it->second;
	}

	// The type of a binding ("texture_2d<f32>", "sampler", or a struct of "var<uniform>") into its layout entry
	static bool ParseBinding(std::string_view addressSpace, std::string_view type, wgpu::BindGroupLayoutEntry& entry)
	{
		const size_t open = type.find('<');
		const std::string_view name = type.substr(0, open);
		const std::string_view parameters = open == std::string_view::npos ? std::string_view() : type.substr(open + 1, type.rfind('>') - open - 1);
		if (addressSpace == "uniform")
		{
			entry.buffer.type = wgpu::BufferBindingType::Uniform;
		}
		else if (addressSpace.substr(0, 7) == "storage")
		{
			entry.buffer.type = addressSpace.find("read_write") != std::string_view::npos ? wgpu::BufferBindingType::Storage : wgpu::BufferBindingType::ReadOnlyStorage;
		}
		else if (name == "sampler" || name == "sampler_comparison")
		{
			entry.sampler.type = name == "sampler" ? wgpu::SamplerBindingType::Filtering : wgpu::SamplerBindingType::Comparison;
		}
		else if (name.substr(0, 16) == "texture_storage_")
		{
			const size_t comma = parameters.find(',');
			const std::string_view access = parameters.substr(comma + 1);
			entry.storageTexture.format = StorageFormat(parameters.substr(0, comma));
			entry.storageTexture.access = access.find("read_write") != std::string_view::npos ? wgpu::StorageTextureAccess::ReadWrite :
				access.find("read") != std::string_view::npos ? wgpu::StorageTextureAccess::ReadOnly : wgpu::StorageTextureAccess::WriteOnly;
			entry.storageTexture.viewDimension = ViewDimension(name);
			return comma != std::string_view::npos && entry.storageTexture.format != wgpu::TextureFormat::Undefined;
		}
		else if (name.substr(0, 8) == "texture_")
		{
			entry.texture.multisampled = name.find("multisampled") != std::string_view::npos;
			entry.texture.sampleType = name.substr(0, 14) == "texture_depth_" ? wgpu::TextureSampleType::Depth :
				entry.texture.multisampled && SampleType(parameters) == wgpu::TextureSampleType::Float ? wgpu::TextureSampleType::UnfilterableFloat : SampleType(parameters);
			entry.texture.viewDimension = ViewDimension(name);
		}
		else
		{
			return false;
		}
		return true;
	}

	// Whether a shader only loads texels of a texture (or asks for its size), never samples it: its name is given to those
	// functions alone
	static bool OnlyLoads(std::string_view wgsl, std::string_view name)
	{
		auto inName = [](char c) { return std::isalnum((unsigned char)c) || c == '_'; };
		for (size_t at = wgsl.find(name); at != std::string_view::npos; at = wgsl.find(name, at + 1))
		{
			const bool whole = at > 0 && !inName(wgsl[at - 1]) && at + name.size() < wgsl.size() && !inName(wgsl[at + name.size()]);
			const std::string_view before = wgsl.substr(0, at);
			const size_t last = before.find_last_not_of(" \n\r\t");
			if (!whole || last == std::string_view::npos || (before[last] == '>' || before.substr(0, last + 1).ends_with("var")))
			{
				continue;   // (another name, or its declaration: "var name", "var<...> name")
			}
			const std::string_view call = before.substr(0, last + 1);
			if (!call.ends_with("textureLoad(") && !call.ends_with("textureDimensions(") && !call.ends_with("textureNumLevels(") &&
				!call.ends_with("textureNumLayers(") && !call.ends_with("textureNumSamples("))
			{
				return false;
			}
		}
		return true;
	}

	bool WebGPUShader::Create(WebGPUDevice& device, std::string_view wgsl)
	{
		const wgpu::ShaderStage stage = m_Desc.ShaderType == ShaderType::Vertex ? wgpu::ShaderStage::Vertex :
			m_Desc.ShaderType == ShaderType::Fragment ? wgpu::ShaderStage::Fragment : wgpu::ShaderStage::Compute;
		// "@group(0u) @binding(1u) var<storage, read_write> name : type;", as Tint writes them
		for (size_t at = wgsl.find("@group("); at != std::string_view::npos; at = wgsl.find("@group(", at + 1))
		{
			const size_t end = wgsl.find(';', at);
			const std::string_view text = wgsl.substr(at, end == std::string_view::npos ? end : end - at);
			const size_t binding = text.find("@binding("), var = text.find("var"), colon = text.find(':');
			ShaderBinding result;
			bool good = binding != std::string_view::npos && var != std::string_view::npos && colon != std::string_view::npos;
			if (good)
			{
				result.Group = (uint32_t)std::strtoul(text.data() + 7, nullptr, 10);
				result.Entry.binding = (uint32_t)std::strtoul(text.data() + binding + 9, nullptr, 10);
				result.Entry.visibility = stage;
				std::string_view space;
				if (text[var + 3] == '<')
				{
					space = text.substr(var + 4, text.find('>', var) - var - 4);
				}
				std::string_view type = text.substr(text.find_first_not_of(" \n\r\t", colon + 1));
				type = type.substr(0, type.find_last_not_of(" \n\r\t") + 1);
				good = result.Group < MaxBindingLayouts && ParseBinding(space, type, result.Entry);
				if (good && result.Entry.texture.sampleType == wgpu::TextureSampleType::Float)
				{
					// Texels only loaded: a depth texture or 32-bit floats do as well, which WebGPU doesn't filter
					const size_t name = text.find_first_not_of(" \n\r\t", text[var + 3] == '<' ? text.find('>', var) + 1 : var + 3);
					const std::string_view named = text.substr(name, colon - name);
					if (OnlyLoads(wgsl, named.substr(0, named.find_last_not_of(" \n\r\t") + 1)))
					{
						result.Entry.texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
					}
				}
			}
			if (!good)
			{
				Log::GetLogger()->error("RHI WebGPU: shader {0}: a binding not understood: {1}", m_Desc.DebugName, std::string(text));
				return false;
			}
			if (result.Group == DrawConstantsGroup && result.Entry.binding == DrawConstantsBinding)
			{
				result.Entry.buffer.hasDynamicOffset = true;
				result.Entry.buffer.minBindingSize = MaxDrawConstantsSize;
			}
			m_Bindings.push_back(result);
		}
		m_HasClipY = m_Desc.ShaderType == ShaderType::Vertex && wgsl.find("@id(1000)") != std::string_view::npos;

		wgpu::ShaderSourceWGSL source = {};
		source.code = wgpu::StringView(wgsl.data(), wgsl.size());
		wgpu::ShaderModuleDescriptor desc = {};
		desc.nextInChain = &source;
		desc.label = m_Desc.DebugName.c_str();
		return device.Checked([&] { m_Module = device.Get().CreateShaderModule(&desc); });
	}

	// ---- Binding sets

	// Whether an item of a binding layout or set is what a shader's binding wants
	static bool IsFor(uint32_t slot, ResourceType type, const wgpu::BindGroupLayoutEntry& wanted)
	{
		const bool sampler = type == ResourceType::Sampler;
		if (type == ResourceType::DrawConstants || sampler != (wanted.sampler.type != wgpu::SamplerBindingType::BindingNotUsed))
		{
			return false;
		}
		return slot == wanted.binding || (sampler && slot + CombinedSamplerOffset == wanted.binding);
	}

	WebGPUBindingSet::WebGPUBindingSet(const BindingSetDesc& desc, BindingLayout* layout) : m_Desc(desc), m_Layout(layout)
	{
		for (const BindingSetItem& item : desc.Bindings)
		{
			m_Resources.emplace_back(item.ResourceHandle);
		}
	}

	const wgpu::BindGroup& WebGPUBindingSet::GetBindGroup(WebGPUDevice& device, const GroupLayout& layout, const wgpu::Buffer& constants, uint32_t chunkId)
	{
		wgpu::BindGroup& group = m_Groups[{ layout.Id, layout.HasDrawConstants ? chunkId : 0 }];
		if (group)
		{
			return group;
		}
		std::vector<wgpu::BindGroupEntry> entries;
		for (const wgpu::BindGroupLayoutEntry& wanted : layout.Entries)
		{
			wgpu::BindGroupEntry entry = {};
			entry.binding = wanted.binding;
			if (layout.HasDrawConstants && wanted.binding == DrawConstantsBinding)
			{
				entry.buffer = constants;
				entry.size = MaxDrawConstantsSize;
				entries.push_back(entry);
				continue;
			}
			const BindingSetItem* item = nullptr;
			for (const BindingSetItem& candidate : m_Desc.Bindings)
			{
				if (candidate.ResourceHandle && IsFor(candidate.Slot, candidate.Type, wanted))
				{
					item = &candidate;
				}
			}
			if (!item)
			{
				Log::GetLogger()->error("RHI WebGPU: a binding set without the shader's binding {0}", wanted.binding);
				return group;
			}
			if (wanted.buffer.type != wgpu::BufferBindingType::BindingNotUsed)
			{
				const WebGPUBuffer* buffer = static_cast<const WebGPUBuffer*>(item->ResourceHandle);
				entry.buffer = buffer->Get();
				entry.offset = item->Range.ByteOffset;
				entry.size = item->Range.ByteSize == 0 ? buffer->GetSize() - item->Range.ByteOffset : (item->Range.ByteSize + 3) & ~3ull;
			}
			else if (wanted.sampler.type != wgpu::SamplerBindingType::BindingNotUsed)
			{
				entry.sampler = static_cast<const WebGPUSampler*>(item->ResourceHandle)->Get();
			}
			else
			{
				WebGPUTexture* texture = static_cast<WebGPUTexture*>(item->ResourceHandle);
				const bool storage = wanted.storageTexture.access != wgpu::StorageTextureAccess::BindingNotUsed;
				TextureSubresourceRange range = texture->Resolve(item->Subresources);
				const wgpu::TextureViewDimension dimension = storage ? wanted.storageTexture.viewDimension : wanted.texture.viewDimension;
				if (storage)
				{
					range.NumMipLevels = 1;
				}
				if (dimension == wgpu::TextureViewDimension::e2D)
				{
					range.NumArraySlices = 1;
				}
				if (!storage && HasDepth(texture->GetDesc().Format) && wanted.texture.sampleType == wgpu::TextureSampleType::Float)
				{
					// (WebGPU filters a depth texture only through a comparison: the shader declares a depth texture, or loads)
					Log::GetLogger()->error("RHI WebGPU: depth texture '{0}' at binding {1}, which the shader samples as a color texture", texture->GetDesc().DebugName, wanted.binding);
					return group;
				}
				entry.textureView = texture->GetView(dimension, item->Format, range, true);
			}
			entries.push_back(entry);
		}
		wgpu::BindGroupDescriptor desc = {};
		desc.layout = layout.Layout;
		desc.entryCount = entries.size();
		desc.entries = entries.data();
		device.Checked([&] { group = device.Get().CreateBindGroup(&desc); });
		return group;
	}

	// ---- Pipelines

	bool PipelineGroups::Create(WebGPUDevice& device, const std::vector<BindingLayoutHandle>& layouts, std::initializer_list<const WebGPUShader*> shaders, const std::string& name)
	{
		std::array<const BindingLayoutDesc*, MaxBindingLayouts> declared = {};
		bool drawConstants = false;
		for (const BindingLayoutHandle& layout : layouts)
		{
			const BindingLayoutDesc* desc = layout ? layout->GetDesc() : nullptr;
			if (!desc || desc->RegisterSpace >= MaxBindingLayouts)
			{
				Log::GetLogger()->error("RHI WebGPU: pipeline {0}: a binding layout missing, bindless or in a register space above {1}", name, MaxBindingLayouts - 1);
				return false;
			}
			declared[desc->RegisterSpace] = desc;
			for (const BindingLayoutItem& item : desc->Bindings)
			{
				drawConstants = drawConstants || item.Type == ResourceType::DrawConstants;
			}
		}

		std::array<std::map<uint32_t, wgpu::BindGroupLayoutEntry>, MaxBindingLayouts> entries;
		for (const WebGPUShader* shader : shaders)
		{
			for (const ShaderBinding& binding : shader ? shader->GetBindings() : std::vector<ShaderBinding>())
			{
				const bool constants = binding.Group == DrawConstantsGroup && binding.Entry.binding == DrawConstantsBinding;
				bool found = constants && drawConstants;
				if (const BindingLayoutDesc* desc = constants ? nullptr : declared[binding.Group])
				{
					for (const BindingLayoutItem& item : desc->Bindings)
					{
						found = found || IsFor(item.Slot, item.Type, binding.Entry);
					}
				}
				if (!found)
				{
					Log::GetLogger()->error("RHI WebGPU: pipeline {0}: its shader's binding {1} of set {2} isn't in its binding layouts", name, binding.Entry.binding, binding.Group);
					return false;
				}
				auto [it, added] = entries[binding.Group].emplace(binding.Entry.binding, binding.Entry);
				it->second.visibility |= binding.Entry.visibility;
				if (binding.Entry.texture.sampleType == wgpu::TextureSampleType::Float)
				{
					it->second.texture.sampleType = wgpu::TextureSampleType::Float;   // (one stage loads it, the other samples it)
				}
			}
		}

		std::vector<wgpu::BindGroupLayout> native;
		for (uint32_t group = 0; group < MaxBindingLayouts; group++)
		{
			if (entries[group].empty())
			{
				continue;
			}
			std::vector<wgpu::BindGroupLayoutEntry> list;
			for (const auto& [slot, entry] : entries[group])
			{
				list.push_back(entry);
			}
			Groups[group] = device.GetGroupLayout(list);
			native.resize(group + 1);
			native[group] = Groups[group]->Layout;
		}
		wgpu::PipelineLayoutDescriptor desc = {};
		desc.label = name.c_str();
		desc.bindGroupLayoutCount = native.size();
		desc.bindGroupLayouts = native.data();
		return device.Checked([&] { Layout = device.Get().CreatePipelineLayout(&desc); });
	}

	static wgpu::BlendFactor ConvertBlendFactor(BlendFactor factor)
	{
		switch (factor)
		{
		case BlendFactor::Zero: return wgpu::BlendFactor::Zero;
		case BlendFactor::SrcColor: return wgpu::BlendFactor::Src;
		case BlendFactor::InvSrcColor: return wgpu::BlendFactor::OneMinusSrc;
		case BlendFactor::SrcAlpha: return wgpu::BlendFactor::SrcAlpha;
		case BlendFactor::InvSrcAlpha: return wgpu::BlendFactor::OneMinusSrcAlpha;
		case BlendFactor::DstAlpha: return wgpu::BlendFactor::DstAlpha;
		case BlendFactor::InvDstAlpha: return wgpu::BlendFactor::OneMinusDstAlpha;
		case BlendFactor::DstColor: return wgpu::BlendFactor::Dst;
		case BlendFactor::InvDstColor: return wgpu::BlendFactor::OneMinusDst;
		case BlendFactor::SrcAlphaSaturate: return wgpu::BlendFactor::SrcAlphaSaturated;
		case BlendFactor::ConstantColor: return wgpu::BlendFactor::Constant;
		case BlendFactor::InvConstantColor: return wgpu::BlendFactor::OneMinusConstant;
		default: return wgpu::BlendFactor::One;
		}
	}

	static wgpu::BlendComponent ConvertBlend(BlendFactor source, BlendFactor dest, BlendOp op)
	{
		wgpu::BlendComponent result = {};
		result.srcFactor = ConvertBlendFactor(source);
		result.dstFactor = ConvertBlendFactor(dest);
		switch (op)
		{
		case BlendOp::Subtract: result.operation = wgpu::BlendOperation::Subtract; break;
		case BlendOp::ReverseSubtract: result.operation = wgpu::BlendOperation::ReverseSubtract; break;
		case BlendOp::Min: result.operation = wgpu::BlendOperation::Min; break;
		case BlendOp::Max: result.operation = wgpu::BlendOperation::Max; break;
		default: result.operation = wgpu::BlendOperation::Add; break;
		}
		if (op == BlendOp::Min || op == BlendOp::Max)
		{
			result.srcFactor = result.dstFactor = wgpu::BlendFactor::One;   // (they have no factors: WebGPU wants One)
		}
		return result;
	}

	static wgpu::StencilOperation ConvertStencilOp(StencilOp op)
	{
		switch (op)
		{
		case StencilOp::Zero: return wgpu::StencilOperation::Zero;
		case StencilOp::Replace: return wgpu::StencilOperation::Replace;
		case StencilOp::IncrementAndClamp: return wgpu::StencilOperation::IncrementClamp;
		case StencilOp::DecrementAndClamp: return wgpu::StencilOperation::DecrementClamp;
		case StencilOp::Invert: return wgpu::StencilOperation::Invert;
		case StencilOp::IncrementAndWrap: return wgpu::StencilOperation::IncrementWrap;
		case StencilOp::DecrementAndWrap: return wgpu::StencilOperation::DecrementWrap;
		default: return wgpu::StencilOperation::Keep;
		}
	}

	static wgpu::StencilFaceState ConvertStencil(const DepthStencilState::StencilOpDesc& desc)
	{
		wgpu::StencilFaceState result = {};
		result.compare = ConvertComparisonFunc(desc.StencilFunc);
		result.failOp = ConvertStencilOp(desc.FailOp);
		result.depthFailOp = ConvertStencilOp(desc.DepthFailOp);
		result.passOp = ConvertStencilOp(desc.PassOp);
		return result;
	}

	bool WebGPUGraphicsPipeline::Create(WebGPUDevice& device)
	{
		const WebGPUShader* vertex = static_cast<const WebGPUShader*>(m_Desc.VS.Get());
		if (!vertex)
		{
			Log::GetLogger()->error("RHI WebGPU: a graphics pipeline without its vertex shader");
			return false;
		}
		const std::string& name = vertex->GetDesc().DebugName;
		if (m_Desc.RenderState.RasterState.FillMode == RasterFillMode::Wireframe)
		{
			Log::GetLogger()->error("RHI WebGPU: pipeline {0}: no wireframe fill (Feature::WireframeFill)", name);
			return false;
		}
		// Made now for the plain viewport, so an error shows here
		return m_Groups.Create(device, m_Desc.BindingLayouts, { vertex, static_cast<const WebGPUShader*>(m_Desc.FS.Get()) }, name) && Get(device, false);
	}

	const wgpu::RenderPipeline& WebGPUGraphicsPipeline::Get(WebGPUDevice& device, bool flippedViewport)
	{
		const bool other = flippedViewport && static_cast<const WebGPUShader*>(m_Desc.VS.Get())->HasClipY();
		wgpu::RenderPipeline& pipeline = m_Pipelines[other ? 1 : 0];
		if (!pipeline)
		{
			pipeline = Make(device, other ? 1.0 : -1.0);
		}
		return pipeline;
	}

	wgpu::RenderPipeline WebGPUGraphicsPipeline::Make(WebGPUDevice& device, double clipY)
	{
		const WebGPUShader* vertex = static_cast<const WebGPUShader*>(m_Desc.VS.Get());
		const WebGPUShader* fragment = static_cast<const WebGPUShader*>(m_Desc.FS.Get());

		wgpu::RenderPipelineDescriptor desc = {};
		desc.label = vertex->GetDesc().DebugName.c_str();
		desc.layout = m_Groups.Layout;
		desc.vertex.module = vertex->Get();
		desc.vertex.entryPoint = vertex->GetDesc().EntryName.c_str();
		wgpu::ConstantEntry clip = {};
		clip.key = "1000";
		clip.value = clipY;
		desc.vertex.constantCount = vertex->HasClipY() ? 1 : 0;
		desc.vertex.constants = &clip;

		// The attributes by vertex buffer slot
		std::vector<std::vector<wgpu::VertexAttribute>> attributes;
		std::vector<wgpu::VertexBufferLayout> buffers;
		uint32_t location = 0;
		for (uint32_t i = 0; m_Desc.VertexInputLayout && i < m_Desc.VertexInputLayout->GetNumAttributes(); i++)
		{
			const VertexAttributeDesc& attribute = *m_Desc.VertexInputLayout->GetAttributeDesc(i);
			if (attributes.size() <= attribute.BufferIndex)
			{
				attributes.resize(attribute.BufferIndex + 1);
				buffers.resize(attribute.BufferIndex + 1);
			}
			location = attribute.Location == VertexAttributeDesc::AutoLocation ? location : attribute.Location;
			for (uint32_t element = 0; element < attribute.ArraySize; element++)
			{
				wgpu::VertexAttribute native = {};
				native.format = ConvertVertexFormat(attribute.Format);
				native.offset = attribute.Offset + element * GetFormatInfo(attribute.Format).BytesPerBlock;
				native.shaderLocation = location++;
				attributes[attribute.BufferIndex].push_back(native);
			}
			buffers[attribute.BufferIndex].arrayStride = attribute.ElementStride;
			buffers[attribute.BufferIndex].stepMode = attribute.IsInstanced ? wgpu::VertexStepMode::Instance : wgpu::VertexStepMode::Vertex;
		}
		for (size_t i = 0; i < buffers.size(); i++)
		{
			buffers[i].attributeCount = attributes[i].size();
			buffers[i].attributes = attributes[i].data();
		}
		desc.vertex.bufferCount = buffers.size();
		desc.vertex.buffers = buffers.data();

		const RasterState& raster = m_Desc.RenderState.RasterState;
		const bool strip = m_Desc.PrimType == PrimitiveType::LineStrip || m_Desc.PrimType == PrimitiveType::TriangleStrip;
		const bool triangles = m_Desc.PrimType == PrimitiveType::TriangleList || m_Desc.PrimType == PrimitiveType::TriangleStrip;
		switch (m_Desc.PrimType)
		{
		case PrimitiveType::PointList: desc.primitive.topology = wgpu::PrimitiveTopology::PointList; break;
		case PrimitiveType::LineList: desc.primitive.topology = wgpu::PrimitiveTopology::LineList; break;
		case PrimitiveType::LineStrip: desc.primitive.topology = wgpu::PrimitiveTopology::LineStrip; break;
		case PrimitiveType::TriangleStrip: desc.primitive.topology = wgpu::PrimitiveTopology::TriangleStrip; break;
		default: desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList; break;
		}
		desc.primitive.stripIndexFormat = strip ? wgpu::IndexFormat::Uint32 : wgpu::IndexFormat::Undefined;
		// (as seen on the screen: the same on both APIs, whichever way the clip space points)
		desc.primitive.frontFace = raster.FrontCounterClockwise ? wgpu::FrontFace::CCW : wgpu::FrontFace::CW;
		desc.primitive.cullMode = raster.CullMode == RasterCullMode::Back ? wgpu::CullMode::Back : raster.CullMode == RasterCullMode::Front ? wgpu::CullMode::Front : wgpu::CullMode::None;
		desc.primitive.unclippedDepth = !raster.DepthClipEnable && device.QueryFeatureSupport(Feature::DepthClamp);

		wgpu::DepthStencilState depth = {};
		if (m_FramebufferInfo.DepthFormat != Format::UNKNOWN)
		{
			const DepthStencilState& state = m_Desc.RenderState.DepthStencilState;
			depth.format = ConvertFormat(m_FramebufferInfo.DepthFormat);
			depth.depthWriteEnabled = state.DepthTestEnable && state.DepthWriteEnable;   // (Vulkan: no test, no writes)
			depth.depthCompare = state.DepthTestEnable ? ConvertComparisonFunc(state.DepthFunc) : wgpu::CompareFunction::Always;
			if (state.StencilEnable && HasStencil(m_FramebufferInfo.DepthFormat))
			{
				depth.stencilFront = ConvertStencil(state.FrontFaceStencil);
				depth.stencilBack = ConvertStencil(state.BackFaceStencil);
				depth.stencilReadMask = state.StencilReadMask;
				depth.stencilWriteMask = state.StencilWriteMask;
			}
			if (triangles)
			{
				depth.depthBias = (int32_t)std::lround(raster.DepthBias);
				depth.depthBiasSlopeScale = raster.SlopeScaledDepthBias;
				depth.depthBiasClamp = raster.DepthBiasClamp;
			}
			desc.depthStencil = &depth;
		}

		desc.multisample.count = std::max(m_FramebufferInfo.SampleCount, 1u);
		desc.multisample.alphaToCoverageEnabled = m_Desc.RenderState.BlendState.AlphaToCoverageEnable;

		const size_t targetCount = std::min<size_t>(m_FramebufferInfo.ColorFormats.size(), MaxRenderTargets);
		std::vector<wgpu::ColorTargetState> targets(targetCount);
		std::vector<wgpu::BlendState> blends(targetCount);
		for (size_t i = 0; i < targetCount; i++)
		{
			const BlendState::RenderTarget& target = m_Desc.RenderState.BlendState.Targets[i];
			targets[i].format = ConvertFormat(m_FramebufferInfo.ColorFormats[i]);
			targets[i].writeMask = (wgpu::ColorWriteMask)(uint64_t)target.ColorWriteMask;   // (the same bits)
			if (target.BlendEnable)
			{
				blends[i].color = ConvertBlend(target.SrcBlend, target.DestBlend, target.BlendOp);
				blends[i].alpha = ConvertBlend(target.SrcBlendAlpha, target.DestBlendAlpha, target.BlendOpAlpha);
				targets[i].blend = &blends[i];
			}
		}
		wgpu::FragmentState fragmentState = {};
		if (fragment)
		{
			fragmentState.module = fragment->Get();
			fragmentState.entryPoint = fragment->GetDesc().EntryName.c_str();
			fragmentState.targetCount = targets.size();
			fragmentState.targets = targets.data();
			desc.fragment = &fragmentState;
		}
		wgpu::RenderPipeline pipeline;
		return device.Checked([&] { pipeline = device.Get().CreateRenderPipeline(&desc); }) ? pipeline : nullptr;
	}

	bool WebGPUComputePipeline::Create(WebGPUDevice& device)
	{
		const WebGPUShader* shader = static_cast<const WebGPUShader*>(m_Desc.CS.Get());
		if (!shader || !m_Groups.Create(device, m_Desc.BindingLayouts, { shader }, shader->GetDesc().DebugName))
		{
			Log::GetLogger()->error("RHI WebGPU: a compute pipeline without its shader or layout");
			return false;
		}
		wgpu::ComputePipelineDescriptor desc = {};
		desc.label = shader->GetDesc().DebugName.c_str();
		desc.layout = m_Groups.Layout;
		desc.compute.module = shader->Get();
		desc.compute.entryPoint = shader->GetDesc().EntryName.c_str();
		return device.Checked([&] { m_Pipeline = device.Get().CreateComputePipeline(&desc); });
	}
}
