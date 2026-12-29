#include "RHI/D3D12/D3D12Device.h"

#include "Core/Log.h"

#include <algorithm>
#include <cmath>


namespace RHI::D3D12
{
	static uint32_t GetSamplerRegister(uint32_t slot) { return slot >= CombinedSamplerOffset ? slot - CombinedSamplerOffset : slot; }

	// ---- Binding layouts

	D3D12BindingLayout::D3D12BindingLayout(const BindingLayoutDesc& desc) : m_Desc(desc)
	{
		for (const BindingLayoutItem& item : desc.Bindings)
		{
			Entry entry;
			entry.Slot = item.Slot;
			entry.Type = item.Type;
			entry.Size = std::max(item.Size, 1u);
			switch (item.Type)
			{
			case ResourceType::None:
				break;
			case ResourceType::DrawConstants:
				DrawConstantsSize = std::max(DrawConstantsSize, item.Size);
				break;
			case ResourceType::Sampler:
				entry.Slot = GetSamplerRegister(item.Slot);
				entry.Offset = SamplerCount;
				SamplerCount += entry.Size;
				Samplers.push_back(entry);
				break;
			default:
				entry.Offset = ResourceCount;
				ResourceCount += entry.Size * (item.Type == ResourceType::StorageBuffer ? 2 : 1);
				Resources.push_back(entry);
				break;
			}
		}
	}

	D3D12BindingLayout::D3D12BindingLayout(const BindlessLayoutDesc& desc) : m_IsBindless(true)
	{
		m_Desc.Visibility = desc.Visibility;
		m_Desc.RegisterSpace = desc.RegisterSpace;
		Entry entry;
		entry.Slot = desc.FirstSlot;
		entry.Type = desc.Type;
		entry.Size = desc.MaxCapacity;
		Resources.push_back(entry);
		ResourceCount = desc.MaxCapacity;
	}

	// ---- Binding sets

	D3D12BindingSet::~D3D12BindingSet()
	{
		if (D3D12Device* device = GetBackendDevice())
		{
			device->GetShaderHeap().Free(m_Resources, m_ResourceCount);
			device->GetSamplerTables().Release(m_Samplers);
		}
	}

	// A raw view: the shaders read storage buffers as bytes (SPIRV-Cross's HLSL)
	static bool GetRawRange(const D3D12Buffer& buffer, const BufferRange& range, uint32_t alignment, uint64_t& offset, uint64_t& size)
	{
		offset = range.ByteOffset;
		size = range.ByteSize > 0 ? range.ByteSize : buffer.GetDesc().ByteSize - std::min(offset, buffer.GetDesc().ByteSize);
		if (offset % alignment != 0 || size == 0 || offset + size > buffer.GetDesc().ByteSize)
		{
			Log::GetLogger()->error("RHI DirectX 12: bytes {0} to {1} of buffer '{2}' ({3} bytes) can't be bound (from a multiple of {4})", offset, offset + size,
				buffer.GetDesc().DebugName, buffer.GetDesc().ByteSize, alignment);
			return false;
		}
		return true;
	}

	static bool WriteShaderBuffer(ID3D12Device* device, const D3D12Buffer* buffer, const BufferRange& range, D3D12_CPU_DESCRIPTOR_HANDLE place)
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
		view.Format = DXGI_FORMAT_R32_TYPELESS;
		view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		view.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
		uint64_t offset = 0, size = 0;
		const bool good = !buffer || GetRawRange(*buffer, range, D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT, offset, size);
		if (buffer && good)
		{
			view.Buffer.FirstElement = offset / 4;
			view.Buffer.NumElements = (UINT)((size + 3) / 4);
		}
		device->CreateShaderResourceView(buffer && good ? buffer->Get() : nullptr, &view, place);
		return good;
	}

	static bool WriteStorageBuffer(ID3D12Device* device, const D3D12Buffer* buffer, const BufferRange& range, D3D12_CPU_DESCRIPTOR_HANDLE place)
	{
		D3D12_UNORDERED_ACCESS_VIEW_DESC view = {};
		view.Format = DXGI_FORMAT_R32_TYPELESS;
		view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
		view.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
		uint64_t offset = 0, size = 0;
		const bool good = !buffer || GetRawRange(*buffer, range, D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT, offset, size);
		if (buffer && good)
		{
			view.Buffer.FirstElement = offset / 4;
			view.Buffer.NumElements = (UINT)((size + 3) / 4);
		}
		device->CreateUnorderedAccessView(buffer && good ? buffer->Get() : nullptr, nullptr, &view, place);
		return good;
	}

	static bool WriteConstantBuffer(ID3D12Device* device, const D3D12Buffer* buffer, const BufferRange& range, D3D12_CPU_DESCRIPTOR_HANDLE place)
	{
		D3D12_CONSTANT_BUFFER_VIEW_DESC view = {};
		uint64_t offset = 0, size = 0;
		const bool good = !buffer || GetRawRange(*buffer, range, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, offset, size);
		if (buffer && good)
		{
			view.BufferLocation = buffer->GetAddress() + offset;
			view.SizeInBytes = (UINT)std::min<uint64_t>(AlignUp<uint64_t>(size, 256), D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16);
		}
		device->CreateConstantBufferView(&view, place); // (address 0: reads as zeros)
		return good;
	}

	// The descriptors of an entry's element, from an item of the set (null: nothing bound, which shaders read as zeros)
	static bool WriteResource(D3D12Device& device, const D3D12BindingLayout::Entry& entry, uint32_t element, const BindingSetItem* item, uint32_t table)
	{
		ID3D12Device* native = device.GetDevice();
		const D3D12_CPU_DESCRIPTOR_HANDLE place = device.GetShaderHeap().GetCpu(table + entry.Offset + element);
		const D3D12Texture* texture = item && (entry.Type == ResourceType::Texture || entry.Type == ResourceType::StorageTexture) ? static_cast<D3D12Texture*>(item->ResourceHandle) : nullptr;
		const D3D12Buffer* buffer = item && (entry.Type == ResourceType::Buffer || entry.Type == ResourceType::StorageBuffer || entry.Type == ResourceType::ConstantBuffer) ?
			static_cast<D3D12Buffer*>(item->ResourceHandle) : nullptr;
		switch (entry.Type)
		{
		case ResourceType::Texture:
		{
			D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
			view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			view.Texture2D.MipLevels = 1;
			if (texture)
			{
				view = texture->GetShaderView(item->Dimension, item->Format, item->Subresources);
			}
			native->CreateShaderResourceView(texture ? texture->Get() : nullptr, &view, place);
			return true;
		}
		case ResourceType::StorageTexture:
		{
			D3D12_UNORDERED_ACCESS_VIEW_DESC view = {};
			view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
			if (texture)
			{
				view = texture->GetStorageView(item->Dimension, item->Format, item->Subresources);
			}
			native->CreateUnorderedAccessView(texture ? texture->Get() : nullptr, nullptr, &view, place);
			return true;
		}
		case ResourceType::Buffer:
			return WriteShaderBuffer(native, buffer, item ? item->Range : EntireBuffer, place);
		case ResourceType::StorageBuffer:
			// (Memory the CPU writes can't be written by shaders: only the descriptor that reads it)
			return WriteShaderBuffer(native, buffer, item ? item->Range : EntireBuffer, place) &&
				WriteStorageBuffer(native, buffer && buffer->IsStorage() ? buffer : nullptr, item ? item->Range : EntireBuffer, device.GetShaderHeap().GetCpu(table + entry.Offset + entry.Size + element));
		case ResourceType::ConstantBuffer:
			return WriteConstantBuffer(native, buffer, item ? item->Range : EntireBuffer, place);
		case ResourceType::AccelStruct:
		{
			// (By its address alone; 0: nothing is ever hit)
			const D3D12AccelStruct* accelStruct = item ? static_cast<D3D12AccelStruct*>(item->ResourceHandle) : nullptr;
			D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
			view.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
			view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			view.RaytracingAccelerationStructure.Location = accelStruct && accelStruct->GetMemory() ? accelStruct->GetMemory()->GetAddress() : 0;
			native->CreateShaderResourceView(nullptr, &view, place);
			return true;
		}
		default:
			NotYet("volatile constant buffers in binding sets", "phase D");
			return false;
		}
	}

	bool D3D12BindingSet::Create(D3D12Device& device)
	{
		const D3D12BindingLayout& layout = *static_cast<D3D12BindingLayout*>(m_Layout.Get());
		for (const BindingSetItem& item : m_Desc.Bindings)
		{
			if (!item.ResourceHandle)
			{
				continue;
			}
			m_Kept.push_back(item.ResourceHandle);
			if (item.Type == ResourceType::Buffer || item.Type == ResourceType::StorageBuffer || item.Type == ResourceType::ConstantBuffer)
			{
				D3D12Buffer* buffer = static_cast<D3D12Buffer*>(item.ResourceHandle);
				if (buffer->GetDesc().CpuAccess == CpuAccess::Write)
				{
					m_WrittenBuffers.push_back(buffer);
				}
			}
		}
		auto find = [&](const D3D12BindingLayout::Entry& entry, uint32_t element) -> const BindingSetItem*
		{
			for (const BindingSetItem& item : m_Desc.Bindings)
			{
				// (A set may give a storage buffer for reading only, and the other way round: what counts is the slot)
				const bool isSampler = item.Type == ResourceType::Sampler;
				if (item.Type != ResourceType::None && item.Type != ResourceType::DrawConstants && isSampler == (entry.Type == ResourceType::Sampler) &&
					(isSampler ? GetSamplerRegister(item.Slot) : item.Slot) == entry.Slot && item.ArrayElement == element && item.ResourceHandle)
				{
					return &item;
				}
			}
			return nullptr;
		};

		if (layout.ResourceCount > 0)
		{
			m_Resources = device.GetShaderHeap().Allocate(layout.ResourceCount);
			if (m_Resources == DescriptorHeap::None)
			{
				return false;
			}
			m_ResourceCount = layout.ResourceCount;
			for (const D3D12BindingLayout::Entry& entry : layout.Resources)
			{
				for (uint32_t element = 0; element < entry.Size; element++)
				{
					if (!WriteResource(device, entry, element, find(entry, element), m_Resources))
					{
						return false;
					}
				}
			}
		}
		if (layout.SamplerCount > 0)
		{
			std::vector<D3D12_SAMPLER_DESC> samplers(layout.SamplerCount, D3D12Sampler(SamplerDesc()).Get());
			for (const D3D12BindingLayout::Entry& entry : layout.Samplers)
			{
				for (uint32_t element = 0; element < entry.Size; element++)
				{
					if (const BindingSetItem* item = find(entry, element))
					{
						samplers[entry.Offset + element] = static_cast<D3D12Sampler*>(item->ResourceHandle)->Get();
					}
				}
			}
			m_Samplers = device.GetSamplerTables().Acquire(device.GetDevice(), samplers);
			return m_Samplers != DescriptorHeap::None;
		}
		return true;
	}

	// ---- Bindless tables

	D3D12BindlessTable::~D3D12BindlessTable()
	{
		if (D3D12Device* device = GetBackendDevice())
		{
			device->GetShaderHeap().Free(m_Resources, GetCapacity());
		}
	}

	bool D3D12BindlessTable::Create(D3D12Device& device)
	{
		m_Resources = device.GetShaderHeap().Allocate(GetCapacity());
		if (m_Resources == DescriptorHeap::None)
		{
			return false;
		}
		// The elements not written yet read as zeros. Empty descriptors would do by the rules, but Windows' software renderer
		// (10.0.26100) crashes on one reached by a nonuniform index, even where the shader's branch isn't taken: a black pixel then.
		// (A committed resource's memory is zeros from the start)
		D3D12_HEAP_PROPERTIES heap = {};
		heap.Type = D3D12_HEAP_TYPE_DEFAULT;
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		desc.Width = desc.Height = 1;
		desc.DepthOrArraySize = desc.MipLevels = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		if (FAILED(device.GetDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&m_Black))))
		{
			Log::GetLogger()->error("RHI DirectX 12: no memory for a bindless table's black pixel");
			return false;
		}
		SetName(m_Black.Get(), "bindless table: empty elements");
		for (uint32_t element = 0; element < GetCapacity(); element++)
		{
			device.GetDevice()->CreateShaderResourceView(m_Black.Get(), nullptr, device.GetShaderHeap().GetCpu(m_Resources + element));
		}
		return true;
	}

	bool D3D12BindlessTable::Write(D3D12Device& device, const BindingSetItem& item)
	{
		const D3D12BindingLayout::Entry& entry = static_cast<D3D12BindingLayout*>(m_Layout.Get())->Resources.front();
		if (!item.ResourceHandle || item.Type != entry.Type || item.Slot >= GetCapacity())
		{
			Log::GetLogger()->error("RHI DirectX 12: element {0} of a bindless table of {1}: past its end, or nothing of its type", item.Slot, GetCapacity());
			return false;
		}
		return WriteResource(device, entry, item.Slot, &item, m_Resources);
	}

	// ---- Root signatures

	const RootLayout* RootLayouts::Get(D3D12Device& device, const std::vector<BindingLayoutHandle>& layouts, bool compute, const std::string& name)
	{
		RootLayout root;
		std::vector<D3D12_ROOT_PARAMETER1> parameters;
		std::vector<std::vector<D3D12_DESCRIPTOR_RANGE1>> tables;
		tables.reserve(2 * MaxBindingLayouts + 1); // (the parameters point into them)
		auto addConstants = [&](uint32_t slot, uint32_t count, D3D12_SHADER_VISIBILITY visibility)
		{
			D3D12_ROOT_PARAMETER1& parameter = parameters.emplace_back();
			parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
			parameter.Constants = { slot, DrawSpace, count };
			parameter.ShaderVisibility = visibility;
			return (int)parameters.size() - 1;
		};
		auto addTable = [&](std::vector<D3D12_DESCRIPTOR_RANGE1>&& ranges, D3D12_SHADER_VISIBILITY visibility)
		{
			tables.push_back(std::move(ranges));
			D3D12_ROOT_PARAMETER1& parameter = parameters.emplace_back();
			parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
			parameter.DescriptorTable = { (UINT)tables.back().size(), tables.back().data() };
			parameter.ShaderVisibility = visibility;
			return (int)parameters.size() - 1;
		};

		if (compute)
		{
			root.ThreadGroups = addConstants(3, 3, D3D12_SHADER_VISIBILITY_ALL);
		}
		else
		{
			root.FirstVertex = addConstants(0, 2, D3D12_SHADER_VISIBILITY_VERTEX);
			root.ClipY = addConstants(1, 1, D3D12_SHADER_VISIBILITY_VERTEX);
		}
		for (const BindingLayoutHandle& handle : layouts)
		{
			if (!handle)
			{
				continue;
			}
			const D3D12BindingLayout& layout = *static_cast<D3D12BindingLayout*>(handle.Get());
			const uint32_t space = layout.GetRegisterSpace();
			if (space >= MaxBindingLayouts || root.Resources[space] >= 0 || root.Samplers[space] >= 0)
			{
				Log::GetLogger()->error("RHI DirectX 12: pipeline '{0}': two binding layouts for set {1}, or a set past the last", name, space);
				return nullptr;
			}
			const ShaderType stages = layout.GetVisibility();
			const D3D12_SHADER_VISIBILITY visibility = stages == ShaderType::Vertex ? D3D12_SHADER_VISIBILITY_VERTEX :
				stages == ShaderType::Fragment ? D3D12_SHADER_VISIBILITY_PIXEL : D3D12_SHADER_VISIBILITY_ALL;
			std::vector<D3D12_DESCRIPTOR_RANGE1> resources, samplers;
			if (layout.IsBindless())
			{
				// Without an end, as the shaders declare it; its elements are written while it is bound
				constexpr D3D12_DESCRIPTOR_RANGE_FLAGS Changing = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE | D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE;
				root.Resources[space] = addTable({ { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, layout.Resources.front().Slot, space, Changing, 0 } }, visibility);
				if (root.Buffers < 0)
				{
					root.Buffers = addTable({ { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, BufferSpace, Changing, 0 } }, D3D12_SHADER_VISIBILITY_ALL);
				}
				continue;
			}
			for (const D3D12BindingLayout::Entry& entry : layout.Resources)
			{
				// (The descriptors don't change while a set is bound, what they show may: a pass may write a buffer between two draws)
				auto add = [&](D3D12_DESCRIPTOR_RANGE_TYPE type, uint32_t offset)
				{
					resources.push_back({ type, entry.Size, entry.Slot, space, D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE, offset });
				};
				const bool written = entry.Type == ResourceType::StorageTexture;
				add(entry.Type == ResourceType::ConstantBuffer ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV : written ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV, entry.Offset);
				if (entry.Type == ResourceType::StorageBuffer)
				{
					add(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, entry.Offset + entry.Size);
				}
			}
			for (const D3D12BindingLayout::Entry& entry : layout.Samplers)
			{
				samplers.push_back({ D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, entry.Size, entry.Slot, space, D3D12_DESCRIPTOR_RANGE_FLAG_NONE, entry.Offset });
			}
			if (!resources.empty())
			{
				root.Resources[space] = addTable(std::move(resources), visibility);
			}
			if (!samplers.empty())
			{
				root.Samplers[space] = addTable(std::move(samplers), visibility);
			}
			root.DrawConstantsSize = std::max(root.DrawConstantsSize, layout.DrawConstantsSize);
		}
		if (root.DrawConstantsSize > 0)
		{
			root.DrawConstants = addConstants(2, (root.DrawConstantsSize + 3) / 4, D3D12_SHADER_VISIBILITY_ALL);
		}

		D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc = {};
		desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
		desc.Desc_1_1.NumParameters = (UINT)parameters.size();
		desc.Desc_1_1.pParameters = parameters.data();
		desc.Desc_1_1.Flags = compute ? D3D12_ROOT_SIGNATURE_FLAG_NONE : D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		ComPtr<ID3DBlob> serialized, messages;
		if (FAILED(D3D12SerializeVersionedRootSignature(&desc, &serialized, &messages)))
		{
			Log::GetLogger()->error("RHI DirectX 12: no root signature for '{0}': {1}", name,
				messages ? std::string(static_cast<const char*>(messages->GetBufferPointer()), messages->GetBufferSize()) : std::string());
			return nullptr;
		}
		const std::string key(static_cast<const char*>(serialized->GetBufferPointer()), serialized->GetBufferSize());
		std::lock_guard<std::mutex> lock(m_Mutex);
		std::unique_ptr<RootLayout>& known = m_Layouts[key];
		if (!known)
		{
			if (FAILED(device.GetDevice()->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root.Signature))))
			{
				device.PollMessages();
				Log::GetLogger()->error("RHI DirectX 12: the root signature for '{0}' not made", name);
				m_Layouts.erase(key);
				return nullptr;
			}
			known = std::make_unique<RootLayout>(root);
		}
		return known.get();
	}

	// ---- Vertex input

	D3D12VertexInputLayout::D3D12VertexInputLayout(const VertexAttributeDesc* attributes, uint32_t count) : m_Attributes(attributes, attributes + count)
	{
		uint32_t next = 0;
		for (VertexAttributeDesc& attribute : m_Attributes)
		{
			attribute.Location = attribute.Location == VertexAttributeDesc::AutoLocation ? next : attribute.Location;
			for (uint32_t i = 0; i < std::max(attribute.ArraySize, 1u); i++)
			{
				D3D12_INPUT_ELEMENT_DESC element = {};
				element.SemanticName = "TEXCOORD";                 // (SPIRV-Cross's name for all of them, the location as the number)
				element.SemanticIndex = attribute.Location + i;
				element.Format = ConvertFormat(attribute.Format).Shader;
				element.InputSlot = attribute.BufferIndex;
				element.AlignedByteOffset = attribute.Offset + i * GetFormatInfo(attribute.Format).BytesPerBlock;
				element.InputSlotClass = attribute.IsInstanced ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
				element.InstanceDataStepRate = attribute.IsInstanced ? 1 : 0;
				m_Elements.push_back(element);
			}
			next = attribute.Location + std::max(attribute.ArraySize, 1u);
			m_Strides.resize(std::max<size_t>(m_Strides.size(), attribute.BufferIndex + 1));
			m_Strides[attribute.BufferIndex] = attribute.ElementStride;
		}
	}

	// ---- Pipelines

	static D3D12_BLEND ConvertBlend(BlendFactor factor, bool alpha)
	{
		switch (factor)
		{
		case BlendFactor::Zero: return D3D12_BLEND_ZERO;
		case BlendFactor::One: return D3D12_BLEND_ONE;
		case BlendFactor::SrcColor: return alpha ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_SRC_COLOR; // (alpha's own factors are alphas)
		case BlendFactor::InvSrcColor: return alpha ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_INV_SRC_COLOR;
		case BlendFactor::SrcAlpha: return D3D12_BLEND_SRC_ALPHA;
		case BlendFactor::InvSrcAlpha: return D3D12_BLEND_INV_SRC_ALPHA;
		case BlendFactor::DstAlpha: return D3D12_BLEND_DEST_ALPHA;
		case BlendFactor::InvDstAlpha: return D3D12_BLEND_INV_DEST_ALPHA;
		case BlendFactor::DstColor: return alpha ? D3D12_BLEND_DEST_ALPHA : D3D12_BLEND_DEST_COLOR;
		case BlendFactor::InvDstColor: return alpha ? D3D12_BLEND_INV_DEST_ALPHA : D3D12_BLEND_INV_DEST_COLOR;
		case BlendFactor::SrcAlphaSaturate: return alpha ? D3D12_BLEND_ONE : D3D12_BLEND_SRC_ALPHA_SAT;
		case BlendFactor::ConstantColor: return D3D12_BLEND_BLEND_FACTOR;
		case BlendFactor::InvConstantColor: return D3D12_BLEND_INV_BLEND_FACTOR;
		default: return D3D12_BLEND_ONE;
		}
	}

	static D3D12_BLEND_OP ConvertBlendOp(BlendOp op)
	{
		switch (op)
		{
		case BlendOp::Subtract: return D3D12_BLEND_OP_SUBTRACT;
		case BlendOp::ReverseSubtract: return D3D12_BLEND_OP_REV_SUBTRACT;
		case BlendOp::Min: return D3D12_BLEND_OP_MIN;
		case BlendOp::Max: return D3D12_BLEND_OP_MAX;
		default: return D3D12_BLEND_OP_ADD;
		}
	}

	static D3D12_STENCIL_OP ConvertStencilOp(StencilOp op)
	{
		switch (op)
		{
		case StencilOp::Zero: return D3D12_STENCIL_OP_ZERO;
		case StencilOp::Replace: return D3D12_STENCIL_OP_REPLACE;
		case StencilOp::IncrementAndClamp: return D3D12_STENCIL_OP_INCR_SAT;
		case StencilOp::DecrementAndClamp: return D3D12_STENCIL_OP_DECR_SAT;
		case StencilOp::Invert: return D3D12_STENCIL_OP_INVERT;
		case StencilOp::IncrementAndWrap: return D3D12_STENCIL_OP_INCR;
		case StencilOp::DecrementAndWrap: return D3D12_STENCIL_OP_DECR;
		default: return D3D12_STENCIL_OP_KEEP;
		}
	}

	uint32_t D3D12GraphicsPipeline::GetVertexStride(uint32_t slot) const
	{
		return m_Desc.VertexInputLayout ? static_cast<const D3D12VertexInputLayout*>(m_Desc.VertexInputLayout.Get())->GetStride(slot) : 0;
	}

	bool D3D12GraphicsPipeline::Create(D3D12Device& device)
	{
		if (!m_Desc.VS || m_FramebufferInfo.ColorFormats.size() > MaxRenderTargets)
		{
			Log::GetLogger()->error("RHI DirectX 12: a graphics pipeline without a vertex shader, or with too many targets");
			return false;
		}
		const std::string& name = m_Desc.VS->GetDesc().DebugName;
		m_Layout = device.GetRootLayouts().Get(device, m_Desc.BindingLayouts, false, name);
		if (!m_Layout)
		{
			return false;
		}
		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = m_Layout->Signature.Get();
		desc.VS = static_cast<D3D12Shader*>(m_Desc.VS.Get())->Get();
		desc.PS = m_Desc.FS ? static_cast<D3D12Shader*>(m_Desc.FS.Get())->Get() : D3D12_SHADER_BYTECODE{};
		if (m_Desc.VertexInputLayout)
		{
			const std::vector<D3D12_INPUT_ELEMENT_DESC>& elements = static_cast<D3D12VertexInputLayout*>(m_Desc.VertexInputLayout.Get())->GetElements();
			desc.InputLayout = { elements.data(), (UINT)elements.size() };
		}
		switch (m_Desc.PrimType)
		{
		case PrimitiveType::PointList: m_Topology = D3D_PRIMITIVE_TOPOLOGY_POINTLIST; desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT; break;
		case PrimitiveType::LineList: m_Topology = D3D_PRIMITIVE_TOPOLOGY_LINELIST; desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE; break;
		case PrimitiveType::LineStrip: m_Topology = D3D_PRIMITIVE_TOPOLOGY_LINESTRIP; desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE; break;
		case PrimitiveType::TriangleStrip: m_Topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP; desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; break;
		default: m_Topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST; desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; break;
		}

		const RasterState& raster = m_Desc.RenderState.RasterState;
		desc.RasterizerState.FillMode = raster.FillMode == RasterFillMode::Wireframe ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
		desc.RasterizerState.CullMode = raster.CullMode == RasterCullMode::Back ? D3D12_CULL_MODE_BACK : raster.CullMode == RasterCullMode::Front ? D3D12_CULL_MODE_FRONT : D3D12_CULL_MODE_NONE;
		desc.RasterizerState.FrontCounterClockwise = raster.FrontCounterClockwise;
		desc.RasterizerState.DepthBias = (INT)std::lround(raster.DepthBias);
		desc.RasterizerState.DepthBiasClamp = raster.DepthBiasClamp;
		desc.RasterizerState.SlopeScaledDepthBias = raster.SlopeScaledDepthBias;
		desc.RasterizerState.DepthClipEnable = raster.DepthClipEnable;
		desc.RasterizerState.MultisampleEnable = m_FramebufferInfo.SampleCount > 1;

		const BlendState& blend = m_Desc.RenderState.BlendState;
		desc.BlendState.AlphaToCoverageEnable = blend.AlphaToCoverageEnable;
		desc.BlendState.IndependentBlendEnable = TRUE;
		for (uint32_t i = 0; i < MaxRenderTargets; i++)
		{
			const BlendState::RenderTarget& target = blend.Targets[i];
			D3D12_RENDER_TARGET_BLEND_DESC& native = desc.BlendState.RenderTarget[i];
			native.BlendEnable = target.BlendEnable;
			native.SrcBlend = ConvertBlend(target.SrcBlend, false);
			native.DestBlend = ConvertBlend(target.DestBlend, false);
			native.BlendOp = ConvertBlendOp(target.BlendOp);
			native.SrcBlendAlpha = ConvertBlend(target.SrcBlendAlpha, true);
			native.DestBlendAlpha = ConvertBlend(target.DestBlendAlpha, true);
			native.BlendOpAlpha = ConvertBlendOp(target.BlendOpAlpha);
			native.LogicOp = D3D12_LOGIC_OP_NOOP;
			native.RenderTargetWriteMask = (UINT8)target.ColorWriteMask; // (the same bits)
			for (BlendFactor factor : { target.SrcBlend, target.DestBlend, target.SrcBlendAlpha, target.DestBlendAlpha })
			{
				m_HasBlendConstants = m_HasBlendConstants || (target.BlendEnable && (factor == BlendFactor::ConstantColor || factor == BlendFactor::InvConstantColor));
			}
		}

		const DepthStencilState& depth = m_Desc.RenderState.DepthStencilState;
		const FormatInfo& depthInfo = GetFormatInfo(m_FramebufferInfo.DepthFormat);
		desc.DepthStencilState.DepthEnable = depth.DepthTestEnable && depthInfo.HasDepth;
		desc.DepthStencilState.DepthWriteMask = depth.DepthWriteEnable ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
		desc.DepthStencilState.DepthFunc = ConvertComparisonFunc(depth.DepthFunc);
		desc.DepthStencilState.StencilEnable = depth.StencilEnable && depthInfo.HasStencil;
		desc.DepthStencilState.StencilReadMask = depth.StencilReadMask;
		desc.DepthStencilState.StencilWriteMask = depth.StencilWriteMask;
		auto convertFace = [](const DepthStencilState::StencilOpDesc& face) -> D3D12_DEPTH_STENCILOP_DESC
		{
			return { ConvertStencilOp(face.FailOp), ConvertStencilOp(face.DepthFailOp), ConvertStencilOp(face.PassOp), ConvertComparisonFunc(face.StencilFunc) };
		};
		desc.DepthStencilState.FrontFace = convertFace(depth.FrontFaceStencil);
		desc.DepthStencilState.BackFace = convertFace(depth.BackFaceStencil);

		desc.NumRenderTargets = (UINT)m_FramebufferInfo.ColorFormats.size();
		for (uint32_t i = 0; i < desc.NumRenderTargets; i++)
		{
			desc.RTVFormats[i] = ConvertFormat(m_FramebufferInfo.ColorFormats[i]).Target;
		}
		desc.DSVFormat = ConvertFormat(m_FramebufferInfo.DepthFormat).Target;
		desc.SampleMask = ~0u;
		desc.SampleDesc.Count = std::max(m_FramebufferInfo.SampleCount, 1u);
		const HRESULT result = device.GetDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&m_Pipeline));
		if (FAILED(result))
		{
			device.PollMessages();
			Log::GetLogger()->error("RHI DirectX 12: graphics pipeline '{0}' not made: 0x{1:08x}", name, (uint32_t)result);
			return false;
		}
		SetName(m_Pipeline.Get(), name);
		return true;
	}

	bool D3D12ComputePipeline::Create(D3D12Device& device)
	{
		if (!m_Desc.CS)
		{
			Log::GetLogger()->error("RHI DirectX 12: a compute pipeline without a shader");
			return false;
		}
		const std::string& name = m_Desc.CS->GetDesc().DebugName;
		m_Layout = device.GetRootLayouts().Get(device, m_Desc.BindingLayouts, true, name);
		if (!m_Layout)
		{
			return false;
		}
		D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = m_Layout->Signature.Get();
		desc.CS = static_cast<D3D12Shader*>(m_Desc.CS.Get())->Get();
		const HRESULT result = device.GetDevice()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&m_Pipeline));
		if (FAILED(result))
		{
			device.PollMessages();
			Log::GetLogger()->error("RHI DirectX 12: compute pipeline '{0}' not made: 0x{1:08x}", name, (uint32_t)result);
			return false;
		}
		SetName(m_Pipeline.Get(), name);
		return true;
	}
}
