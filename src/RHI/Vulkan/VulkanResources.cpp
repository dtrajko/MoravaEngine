#include "RHI/Vulkan/VulkanResources.h"
#include "RHI/Vulkan/VulkanTexture.h"
#include "RHI/Vulkan/VulkanTarget.h"

#include "Platform/Vulkan/VulkanAllocator.h"
#include "Platform/Vulkan/VulkanFrameSync.h"

#include "Core/Log.h"

#include <algorithm>
#include <map>

// The RHI frees only what the GPU is done with (RunGarbageCollection): its calls need no wait before them
#include "Platform/Vulkan/VulkanSyncShimUndef.h"


namespace RHI::Vulkan
{
	// ---- Buffers

	// The GPU's own memory that the CPU can write (over the PCIe bus): all of it with Resizable BAR, else a window of 256 MB
	// that the driver and other programs use too, so half of it at most
	static bool HasRoomInMappedGpuMemory(uint64_t size)
	{
		const VmaAllocator allocator = ::VulkanAllocator::GetVMAAllocator();
		const VkPhysicalDeviceMemoryProperties* memory = nullptr;
		vmaGetMemoryProperties(allocator, &memory);
		constexpr VkMemoryPropertyFlags Wanted = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
		for (uint32_t type = 0; type < memory->memoryTypeCount; type++)
		{
			if ((memory->memoryTypes[type].propertyFlags & Wanted) != Wanted)
			{
				continue;
			}
			const uint32_t heap = memory->memoryTypes[type].heapIndex;
			const uint64_t heapSize = memory->memoryHeaps[heap].size;
			const bool window = heapSize <= 512ull * 1024 * 1024;
			VmaBudget budgets[VK_MAX_MEMORY_HEAPS] = {};
			vmaGetBudget(allocator, budgets);
			static bool s_Logged = false;
			if (!s_Logged)
			{
				s_Logged = true;
				Log::GetLogger()->info("RHI Vulkan: the CPU writes into {0} MB of the GPU's memory{1}", heapSize / (1024 * 1024), window ? " (no Resizable BAR)" : "");
			}
			return budgets[heap].usage + size <= (window ? heapSize / 2 : budgets[heap].budget);
		}
		return false;
	}

	NativeObject VulkanBuffer::GetNativeObject(ObjectType type)
	{
		switch (type)
		{
		case ObjectType::VK_Buffer: return NativeObject((uint64_t)m_Buffer);
		case ObjectType::VK_DeviceMemory: return NativeObject((uint64_t)m_AllocationInfo.deviceMemory);
		case ObjectType::VK_DeviceMemoryOffset: return NativeObject((uint64_t)m_AllocationInfo.offset);
		case ObjectType::VK_DeviceAddress: return NativeObject((uint64_t)m_Address);
		default: return NativeObject();
		}
	}

	bool VulkanBuffer::Create(VkDevice device, bool deviceAddress)
	{
		VkBufferCreateInfo bufferInfo = {};
		bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bufferInfo.size = m_Desc.ByteSize;
		bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		// Every buffer can be copied to and from, and cleared (as NVRHI's buffers)
		bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		if (m_Desc.IsVertexBuffer) bufferInfo.usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
		if (m_Desc.IsIndexBuffer) bufferInfo.usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
		if (m_Desc.IsConstantBuffer || m_Desc.IsVolatile) bufferInfo.usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
		if (m_Desc.IsStorageBuffer) bufferInfo.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
		if (m_Desc.IsDrawIndirectArgs) bufferInfo.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
		if (deviceAddress && m_Desc.IsAccelStructBuildInput)
		{
			bufferInfo.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
		}
		if (deviceAddress && m_Desc.IsAccelStructStorage)
		{
			bufferInfo.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
		}

		VmaAllocationCreateInfo allocationInfo = {};
		switch (m_Desc.CpuAccess)
		{
		case CpuAccess::None:
			allocationInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
			break;
		case CpuAccess::Write:
			// Host visible and coherent; the GPU's own memory if it has room, or it reads every draw's data over the PCIe bus
			allocationInfo.usage = VMA_MEMORY_USAGE_UNKNOWN;
			allocationInfo.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
			allocationInfo.preferredFlags = HasRoomInMappedGpuMemory(m_Desc.ByteSize) ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT : 0;
			allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
			break;
		case CpuAccess::Read:
			allocationInfo.usage = VMA_MEMORY_USAGE_UNKNOWN;
			allocationInfo.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
			allocationInfo.preferredFlags = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
			allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
			break;
		}

		const VkResult result = vmaCreateBuffer(::VulkanAllocator::GetVMAAllocator(), &bufferInfo, &allocationInfo, &m_Buffer, &m_Allocation,
			&m_AllocationInfo);
		if (result != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: buffer '{0}' ({1} bytes) not made: VkResult {2}", m_Desc.DebugName, m_Desc.ByteSize, (int)result);
			return false;
		}
		if (bufferInfo.usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)
		{
			VkBufferDeviceAddressInfo addressInfo = {};
			addressInfo.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
			addressInfo.buffer = m_Buffer;
			m_Address = VulkanTarget::Get().GetBufferDeviceAddress(device, &addressInfo);
		}
		SetObjectName(device, VK_OBJECT_TYPE_BUFFER, (uint64_t)m_Buffer, m_Desc.DebugName);
		m_Memory.Set(m_Desc, m_AllocationInfo.size);
		return true;
	}

	void VulkanBuffer::DestroyNative()
	{
		if (m_Buffer)
		{
			if (m_AllocationInfo.pMappedData)
			{
				::VulkanFrameSync::ForgetMapped(m_AllocationInfo.pMappedData, (size_t)m_Desc.ByteSize); // (another buffer may get this memory)
			}
			vmaDestroyBuffer(::VulkanAllocator::GetVMAAllocator(), m_Buffer, m_Allocation);
			m_Buffer = VK_NULL_HANDLE;
			m_Allocation = nullptr;
			m_Memory.Clear();
		}
	}

	// ---- Samplers

	static VkSamplerAddressMode ConvertAddressMode(SamplerAddressMode mode)
	{
		switch (mode)
		{
		case SamplerAddressMode::Wrap: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
		case SamplerAddressMode::Border: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
		case SamplerAddressMode::Mirror: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
		case SamplerAddressMode::MirrorOnce: return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
		default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		}
	}

	VkCompareOp ConvertComparisonFunc(ComparisonFunc func)
	{
		switch (func)
		{
		case ComparisonFunc::Never: return VK_COMPARE_OP_NEVER;
		case ComparisonFunc::Less: return VK_COMPARE_OP_LESS;
		case ComparisonFunc::Equal: return VK_COMPARE_OP_EQUAL;
		case ComparisonFunc::LessOrEqual: return VK_COMPARE_OP_LESS_OR_EQUAL;
		case ComparisonFunc::Greater: return VK_COMPARE_OP_GREATER;
		case ComparisonFunc::NotEqual: return VK_COMPARE_OP_NOT_EQUAL;
		case ComparisonFunc::GreaterOrEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
		default: return VK_COMPARE_OP_ALWAYS;
		}
	}

	NativeObject VulkanSampler::GetNativeObject(ObjectType type)
	{
		return type == ObjectType::VK_Sampler ? NativeObject((uint64_t)m_Sampler) : NativeObject();
	}

	bool VulkanSampler::Create(VkDevice device)
	{
		m_Device = device;
		VkSamplerCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
		info.magFilter = m_Desc.MagFilter ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
		info.minFilter = m_Desc.MinFilter ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
		info.mipmapMode = m_Desc.MipFilter ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
		info.addressModeU = ConvertAddressMode(m_Desc.AddressU);
		info.addressModeV = ConvertAddressMode(m_Desc.AddressV);
		info.addressModeW = ConvertAddressMode(m_Desc.AddressW);
		info.mipLodBias = m_Desc.MipBias;
		info.anisotropyEnable = m_Desc.MaxAnisotropy > 1.0f ? VK_TRUE : VK_FALSE;
		info.maxAnisotropy = m_Desc.MaxAnisotropy;
		info.compareEnable = m_Desc.ReductionType == SamplerReductionType::Comparison ? VK_TRUE : VK_FALSE;
		info.compareOp = ConvertComparisonFunc(m_Desc.ComparisonFunc);
		info.minLod = m_Desc.MinLod;
		info.maxLod = m_Desc.MaxLod;
		// Vulkan's border colors: transparent black, opaque black or opaque white, the nearest to the one asked for
		const Color& border = m_Desc.BorderColor;
		info.borderColor = border.A < 0.5f ? VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK :
			border.R + border.G + border.B < 1.5f ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK : VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
		if (m_Desc.ReductionType == SamplerReductionType::Minimum || m_Desc.ReductionType == SamplerReductionType::Maximum)
		{
			NotYet("SamplerReductionType::Minimum and Maximum", "when a pass needs them");
		}
		if (vkCreateSampler(device, &info, nullptr, &m_Sampler) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: sampler '{0}' not made", m_Desc.DebugName);
			return false;
		}
		SetObjectName(device, VK_OBJECT_TYPE_SAMPLER, (uint64_t)m_Sampler, m_Desc.DebugName);
		return true;
	}

	void VulkanSampler::DestroyNative()
	{
		if (m_Sampler)
		{
			vkDestroySampler(m_Device, m_Sampler, nullptr);
			m_Sampler = VK_NULL_HANDLE;
		}
	}

	VkShaderStageFlags ConvertShaderType(ShaderType type)
	{
		VkShaderStageFlags stages = 0;
		if (Any(type & ShaderType::Vertex)) stages |= VK_SHADER_STAGE_VERTEX_BIT;
		if (Any(type & ShaderType::Fragment)) stages |= VK_SHADER_STAGE_FRAGMENT_BIT;
		if (Any(type & ShaderType::Compute)) stages |= VK_SHADER_STAGE_COMPUTE_BIT;
		return stages;
	}

	// ---- Shaders

	bool VulkanShader::Create(VkDevice device, const void* binary, size_t binarySize)
	{
		m_Device = device;
		if (!binary || binarySize == 0 || binarySize % 4 != 0)
		{
			Log::GetLogger()->error("RHI Vulkan: shader '{0}' isn't SPIR-V ({1} bytes)", m_Desc.DebugName, binarySize);
			return false;
		}
		VkShaderModuleCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		info.codeSize = binarySize;
		info.pCode = (const uint32_t*)binary;
		if (vkCreateShaderModule(device, &info, nullptr, &m_Module) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: shader '{0}' not made", m_Desc.DebugName);
			return false;
		}
		SetObjectName(device, VK_OBJECT_TYPE_SHADER_MODULE, (uint64_t)m_Module, m_Desc.DebugName);
		return true;
	}

	void VulkanShader::DestroyNative()
	{
		if (m_Module)
		{
			vkDestroyShaderModule(m_Device, m_Module, nullptr);
			m_Module = VK_NULL_HANDLE;
		}
	}

	// ---- Vertex input layouts

	VulkanVertexInputLayout::VulkanVertexInputLayout(const VertexAttributeDesc* attributes, uint32_t attributeCount)
		: m_Attributes(attributes, attributes + attributeCount)
	{
		uint32_t location = 0;
		for (const VertexAttributeDesc& attribute : m_Attributes)
		{
			auto binding = std::find_if(m_Bindings.begin(), m_Bindings.end(),
				[&](const VkVertexInputBindingDescription& b) { return b.binding == attribute.BufferIndex; });
			if (binding == m_Bindings.end())
			{
				VkVertexInputBindingDescription description = {};
				description.binding = attribute.BufferIndex;
				description.stride = attribute.ElementStride;
				description.inputRate = attribute.IsInstanced ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
				m_Bindings.push_back(description);
			}
			if (attribute.Location != VertexAttributeDesc::AutoLocation)
			{
				location = attribute.Location;
			}
			const uint32_t elementSize = GetFormatInfo(attribute.Format).BytesPerBlock;
			for (uint32_t element = 0; element < std::max(attribute.ArraySize, 1u); element++)
			{
				VkVertexInputAttributeDescription description = {};
				description.location = location++;
				description.binding = attribute.BufferIndex;
				description.format = ConvertFormat(attribute.Format);
				description.offset = attribute.Offset + element * elementSize;
				m_VkAttributes.push_back(description);
			}
		}
	}

	// ---- Timer queries

	bool VulkanTimerQuery::Create(VkDevice device)
	{
		m_Device = device;
		VkQueryPoolCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
		info.queryType = VK_QUERY_TYPE_TIMESTAMP;
		info.queryCount = 2;
		if (vkCreateQueryPool(device, &info, nullptr, &m_Pool) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a timer query not made");
			return false;
		}
		Reset();
		return true;
	}

	void VulkanTimerQuery::Reset()
	{
		VulkanTarget::Get().ResetQueryPool(m_Device, m_Pool, 0, 2);
		Started = Ended = Resolved = false;
		Seconds = 0.0f;
	}

	void VulkanTimerQuery::DestroyNative()
	{
		if (m_Pool)
		{
			vkDestroyQueryPool(m_Device, m_Pool, nullptr);
			m_Pool = VK_NULL_HANDLE;
		}
	}

	// ---- Pipeline statistics queries

	bool VulkanPipelineStatisticsQuery::Create(VkDevice device)
	{
		m_Device = device;
		VkQueryPoolCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
		info.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS;
		info.queryCount = 1;
		// (Written in the order of the bits: PipelineStatistics' members)
		info.pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_VERTICES_BIT | VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_PRIMITIVES_BIT |
			VK_QUERY_PIPELINE_STATISTIC_VERTEX_SHADER_INVOCATIONS_BIT | VK_QUERY_PIPELINE_STATISTIC_CLIPPING_INVOCATIONS_BIT |
			VK_QUERY_PIPELINE_STATISTIC_CLIPPING_PRIMITIVES_BIT | VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT;
		if (vkCreateQueryPool(device, &info, nullptr, &m_Pool) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a pipeline statistics query not made");
			return false;
		}
		Reset();
		return true;
	}

	void VulkanPipelineStatisticsQuery::Reset()
	{
		VulkanTarget::Get().ResetQueryPool(m_Device, m_Pool, 0, 1);
		Started = Ended = Resolved = false;
		Statistics = PipelineStatistics();
	}

	void VulkanPipelineStatisticsQuery::DestroyNative()
	{
		if (m_Pool)
		{
			vkDestroyQueryPool(m_Device, m_Pool, nullptr);
			m_Pool = VK_NULL_HANDLE;
		}
	}

	// ---- Binding layouts

	VkDescriptorType GetDescriptorType(ResourceType type)
	{
		switch (type)
		{
		case ResourceType::Texture: return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
		case ResourceType::StorageTexture: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		case ResourceType::Buffer:
		case ResourceType::StorageBuffer: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		case ResourceType::ConstantBuffer: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
		case ResourceType::Sampler: return VK_DESCRIPTOR_TYPE_SAMPLER;
		case ResourceType::AccelStruct: return VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
		default: return VK_DESCRIPTOR_TYPE_MAX_ENUM;
		}
	}

	NativeObject VulkanBindingLayout::GetNativeObject(ObjectType type)
	{
		return type == ObjectType::VK_DescriptorSetLayout ? NativeObject((uint64_t)m_SetLayout) : NativeObject();
	}

	bool VulkanBindingLayout::Create(VkDevice device, bool rayTracing)
	{
		m_Device = device;
		if (m_Bindless)
		{
			return CreateBindless();
		}
		m_Stages = ConvertShaderType(m_Desc.Visibility);
		std::vector<VkDescriptorSetLayoutBinding> bindings;
		for (const BindingLayoutItem& item : m_Desc.Bindings)
		{
			if (item.Type == ResourceType::DrawConstants)
			{
				if (item.Size > MaxDrawConstantsSize || item.Size % 4 != 0)
				{
					Log::GetLogger()->error("RHI Vulkan: draw constants of {0} bytes (at most {1}, a multiple of 4)", item.Size, MaxDrawConstantsSize);
					return false;
				}
				m_DrawConstantsSize = item.Size;
				continue;
			}
			if (item.Type == ResourceType::VolatileConstantBuffer)
			{
				NotYet("ResourceType::VolatileConstantBuffer", "R2.2");
				return false;
			}
			if (item.Type == ResourceType::AccelStruct && !rayTracing)
			{
				Log::GetLogger()->error("RHI Vulkan: an acceleration structure binding without ray tracing");
				return false;
			}
			const VkDescriptorType descriptorType = GetDescriptorType(item.Type);
			if (descriptorType == VK_DESCRIPTOR_TYPE_MAX_ENUM)
			{
				Log::GetLogger()->error("RHI Vulkan: a binding of no type (slot {0})", item.Slot);
				return false;
			}
			VkDescriptorSetLayoutBinding binding = {};
			binding.binding = item.Slot;
			binding.descriptorType = descriptorType;
			binding.descriptorCount = std::max(item.Size, 1u);
			binding.stageFlags = m_Stages;
			bindings.push_back(binding);
		}
		VkDescriptorSetLayoutCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		info.bindingCount = (uint32_t)bindings.size();
		info.pBindings = bindings.data();
		if (vkCreateDescriptorSetLayout(device, &info, nullptr, &m_SetLayout) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a binding layout not made");
			return false;
		}
		return true;
	}

	bool VulkanBindingLayout::CreateBindless()
	{
		m_Stages = ConvertShaderType(m_BindlessDesc.Visibility);
		if (m_BindlessDesc.Type != ResourceType::Texture || m_BindlessDesc.MaxCapacity == 0)
		{
			Log::GetLogger()->error("RHI Vulkan: a bindless layout of something else than textures, or of none");
			return false;
		}
		VkDescriptorSetLayoutBinding binding = {};
		binding.binding = m_BindlessDesc.FirstSlot;
		binding.descriptorType = GetDescriptorType(m_BindlessDesc.Type);
		binding.descriptorCount = m_BindlessDesc.MaxCapacity;
		binding.stageFlags = m_Stages;
		// Only the elements a shader reads must hold a texture, and the others may be written while the set is in use
		const VkDescriptorBindingFlags flags = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
			VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
		VkDescriptorSetLayoutBindingFlagsCreateInfo flagsInfo = {};
		flagsInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
		flagsInfo.bindingCount = 1;
		flagsInfo.pBindingFlags = &flags;
		VkDescriptorSetLayoutCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		info.pNext = &flagsInfo;
		info.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
		info.bindingCount = 1;
		info.pBindings = &binding;
		if (vkCreateDescriptorSetLayout(m_Device, &info, nullptr, &m_SetLayout) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a bindless layout not made");
			return false;
		}
		return true;
	}

	void VulkanBindingLayout::DestroyNative()
	{
		if (m_SetLayout)
		{
			vkDestroyDescriptorSetLayout(m_Device, m_SetLayout, nullptr);
			m_SetLayout = VK_NULL_HANDLE;
		}
	}

	// ---- Binding sets

	NativeObject VulkanBindingSet::GetNativeObject(ObjectType type)
	{
		return type == ObjectType::VK_DescriptorSet ? NativeObject((uint64_t)m_Set) : NativeObject();
	}

	bool VulkanBindingSet::Create(VkDevice device)
	{
		m_Device = device;
		VulkanBindingLayout* layout = static_cast<VulkanBindingLayout*>(m_Layout.Get());
		if (!layout || !layout->GetSetLayout() || !layout->GetDesc())
		{
			Log::GetLogger()->error("RHI Vulkan: a binding set without its layout (a bindless one makes a table: CreateBindlessTable)");
			return false;
		}

		// A pool of its own, for exactly its descriptors
		std::map<VkDescriptorType, uint32_t> counts;
		for (const BindingLayoutItem& item : layout->GetDesc()->Bindings)
		{
			const VkDescriptorType type = GetDescriptorType(item.Type);
			if (type != VK_DESCRIPTOR_TYPE_MAX_ENUM)
			{
				counts[type] += std::max(item.Size, 1u);
			}
		}
		std::vector<VkDescriptorPoolSize> sizes;
		for (const auto& [type, count] : counts)
		{
			sizes.push_back({ type, count });
		}
		VkDescriptorPoolCreateInfo poolInfo = {};
		poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
		poolInfo.maxSets = 1;
		poolInfo.poolSizeCount = (uint32_t)sizes.size();
		poolInfo.pPoolSizes = sizes.data();
		if (!sizes.empty() && vkCreateDescriptorPool(device, &poolInfo, nullptr, &m_Pool) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a binding set's pool not made");
			return false;
		}
		if (!m_Pool)
		{
			return true; // only draw constants: nothing to bind
		}
		VkDescriptorSetLayout setLayout = layout->GetSetLayout();
		VkDescriptorSetAllocateInfo allocateInfo = {};
		allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocateInfo.descriptorPool = m_Pool;
		allocateInfo.descriptorSetCount = 1;
		allocateInfo.pSetLayouts = &setLayout;
		if (vkAllocateDescriptorSets(device, &allocateInfo, &m_Set) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a binding set not made");
			return false;
		}

		// The writes (their image and buffer infos kept until vkUpdateDescriptorSets)
		std::vector<VkWriteDescriptorSet> writes;
		std::vector<VkDescriptorImageInfo> images;
		std::vector<VkDescriptorBufferInfo> buffers;
		std::vector<VkAccelerationStructureKHR> structures;
		std::vector<VkWriteDescriptorSetAccelerationStructureKHR> structureInfos;
		structures.reserve(m_Desc.Bindings.size());
		structureInfos.reserve(m_Desc.Bindings.size());
		images.reserve(m_Desc.Bindings.size());
		buffers.reserve(m_Desc.Bindings.size());
		for (const BindingSetItem& item : m_Desc.Bindings)
		{
			if (item.Type == ResourceType::DrawConstants)
			{
				continue;
			}
			if (!item.ResourceHandle)
			{
				Log::GetLogger()->error("RHI Vulkan: binding set item at slot {0} has no resource", item.Slot);
				return false;
			}
			m_Resources.push_back(ResourceHandle(item.ResourceHandle));
			VkWriteDescriptorSet write = {};
			write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			write.dstSet = m_Set;
			write.dstBinding = item.Slot;
			write.dstArrayElement = item.ArrayElement;
			write.descriptorCount = 1;
			write.descriptorType = GetDescriptorType(item.Type);
			switch (item.Type)
			{
			case ResourceType::Texture:
			case ResourceType::StorageTexture:
			{
				Texture* texture = static_cast<Texture*>(item.ResourceHandle);
				const Format format = item.Format == Format::UNKNOWN ? texture->GetDesc().Format : item.Format;
				// A depth-stencil texture is read by its depth
				const VkImageAspectFlags aspects = GetFormatInfo(format).HasDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : GetAspects(format);
				const ResourceStates state = item.Type == ResourceType::Texture ? ResourceStates::ShaderResource : ResourceStates::Storage;
				images.push_back({ VK_NULL_HANDLE, static_cast<VulkanTexture*>(texture)->GetView(item.Subresources, item.Dimension, item.Format, aspects),
					ConvertTextureState(state, texture->GetDesc().Format, texture->GetDesc().IsRenderTarget).Layout });
				write.pImageInfo = &images.back();
				break;
			}
			case ResourceType::Sampler:
				images.push_back({ GetVkSampler(static_cast<Sampler*>(item.ResourceHandle)), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED });
				write.pImageInfo = &images.back();
				break;
			case ResourceType::Buffer:
			case ResourceType::StorageBuffer:
			case ResourceType::ConstantBuffer:
			{
				Buffer* buffer = static_cast<Buffer*>(item.ResourceHandle);
				buffers.push_back({ GetVkBuffer(buffer), item.Range.ByteOffset, item.Range.ByteSize ? item.Range.ByteSize : VK_WHOLE_SIZE });
				write.pBufferInfo = &buffers.back();
				break;
			}
			case ResourceType::AccelStruct:
			{
				// (A top level one: never compacted, so its Vulkan structure stays the one written here)
				structures.push_back(item.ResourceHandle->GetNativeObject(ObjectType::VK_AccelerationStructure).As<VkAccelerationStructureKHR>());
				VkWriteDescriptorSetAccelerationStructureKHR& structureInfo = structureInfos.emplace_back();
				structureInfo = {};
				structureInfo.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR;
				structureInfo.accelerationStructureCount = 1;
				structureInfo.pAccelerationStructures = &structures.back();
				write.pNext = &structureInfo;
				break;
			}
			default:
				NotYet("a binding set item of this type", "R2.2");
				return false;
			}
			writes.push_back(write);
		}
		// A new set, which no frame in flight uses: written without waiting for the GPU (the sync shim's form waits). Counted
		// as the shim counts: the pass that copies descriptors from a set (the probes CopyFrameSet) copies again after any write, and a new
		// set may get the handle of one freed before
		(vkUpdateDescriptorSets)(device, (uint32_t)writes.size(), writes.data(), 0, nullptr);
		::VulkanFrameSync::CountDescriptorUpdate();
		return true;
	}

	void VulkanBindingSet::DestroyNative()
	{
		if (m_Pool)
		{
			vkDestroyDescriptorPool(m_Device, m_Pool, nullptr); // (its set with it)
			m_Pool = VK_NULL_HANDLE;
			m_Set = VK_NULL_HANDLE;
		}
		m_Resources.clear();
	}

	// ---- Bindless tables

	NativeObject VulkanBindlessTable::GetNativeObject(ObjectType type)
	{
		return type == ObjectType::VK_DescriptorSet ? NativeObject((uint64_t)m_Set) : NativeObject();
	}

	uint32_t VulkanBindlessTable::GetCapacity() const
	{
		return static_cast<VulkanBindingLayout*>(m_Layout.Get())->GetBindlessDesc()->MaxCapacity;
	}

	bool VulkanBindlessTable::Create(VkDevice device)
	{
		m_Device = device;
		const VulkanBindingLayout* layout = static_cast<const VulkanBindingLayout*>(m_Layout.Get());
		if (!layout || !layout->GetBindlessDesc() || !layout->GetSetLayout())
		{
			Log::GetLogger()->error("RHI Vulkan: a bindless table without its bindless layout");
			return false;
		}
		const VkDescriptorPoolSize size = { GetDescriptorType(layout->GetBindlessDesc()->Type), layout->GetBindlessDesc()->MaxCapacity };
		VkDescriptorPoolCreateInfo poolInfo = {};
		poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
		poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
		poolInfo.maxSets = 1;
		poolInfo.poolSizeCount = 1;
		poolInfo.pPoolSizes = &size;
		if (vkCreateDescriptorPool(device, &poolInfo, nullptr, &m_Pool) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a bindless table's pool not made");
			return false;
		}
		const VkDescriptorSetLayout setLayout = layout->GetSetLayout();
		VkDescriptorSetAllocateInfo allocateInfo = {};
		allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocateInfo.descriptorPool = m_Pool;
		allocateInfo.descriptorSetCount = 1;
		allocateInfo.pSetLayouts = &setLayout;
		if (vkAllocateDescriptorSets(device, &allocateInfo, &m_Set) != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a bindless table not made");
			return false;
		}
		return true;
	}

	bool VulkanBindlessTable::Write(const BindingSetItem& item)
	{
		if (!item.ResourceHandle || item.Type != ResourceType::Texture || item.Slot >= GetCapacity())
		{
			Log::GetLogger()->error("RHI Vulkan: element {0} of a bindless table of {1} textures: past its end, or no texture", item.Slot, GetCapacity());
			return false;
		}
		VulkanTexture* texture = static_cast<VulkanTexture*>(static_cast<Texture*>(item.ResourceHandle));
		const Format format = item.Format == Format::UNKNOWN ? texture->GetDesc().Format : item.Format;
		VkDescriptorImageInfo image = {};
		image.imageView = texture->GetView(item.Subresources, item.Dimension, item.Format,
			GetFormatInfo(format).HasDepth ? (VkImageAspectFlags)VK_IMAGE_ASPECT_DEPTH_BIT : GetAspects(format));
		image.imageLayout = ConvertTextureState(ResourceStates::ShaderResource, texture->GetDesc().Format, texture->GetDesc().IsRenderTarget).Layout;
		VkWriteDescriptorSet write = {};
		write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		write.dstSet = m_Set;
		write.dstBinding = static_cast<VulkanBindingLayout*>(m_Layout.Get())->GetBindlessDesc()->FirstSlot;
		write.dstArrayElement = item.Slot;
		write.descriptorCount = 1;
		write.descriptorType = GetDescriptorType(item.Type);
		write.pImageInfo = &image;
		// (Not the sync shim's form, which waits for the GPU: no frame in flight reads this element)
		(vkUpdateDescriptorSets)(m_Device, 1, &write, 0, nullptr);
		return true;
	}

	void VulkanBindlessTable::DestroyNative()
	{
		if (m_Pool)
		{
			vkDestroyDescriptorPool(m_Device, m_Pool, nullptr); // (its set with it)
			m_Pool = VK_NULL_HANDLE;
			m_Set = VK_NULL_HANDLE;
		}
	}
}
