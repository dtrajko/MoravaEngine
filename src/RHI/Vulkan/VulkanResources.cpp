#include "RHI/Vulkan/VulkanResources.h"

#include "H2M/Platform/Vulkan/VulkanAllocatorH2M.h"

#include "Core/Log.h"


namespace RHI::Vulkan
{
	// ---- Buffers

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
			// The first memory type that is host visible and coherent, as the engine's own allocations took it
			allocationInfo.usage = VMA_MEMORY_USAGE_UNKNOWN;
			allocationInfo.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
			allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
			break;
		case CpuAccess::Read:
			allocationInfo.usage = VMA_MEMORY_USAGE_UNKNOWN;
			allocationInfo.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
			allocationInfo.preferredFlags = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
			allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
			break;
		}

		const VkResult result = vmaCreateBuffer(H2M::VulkanAllocatorH2M::GetVMAAllocator(), &bufferInfo, &allocationInfo, &m_Buffer, &m_Allocation,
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
			m_Address = vkGetBufferDeviceAddress(device, &addressInfo);
		}
		SetObjectName(device, VK_OBJECT_TYPE_BUFFER, (uint64_t)m_Buffer, m_Desc.DebugName);
		return true;
	}

	void VulkanBuffer::DestroyNative()
	{
		if (m_Buffer)
		{
			vmaDestroyBuffer(H2M::VulkanAllocatorH2M::GetVMAAllocator(), m_Buffer, m_Allocation);
			m_Buffer = VK_NULL_HANDLE;
			m_Allocation = nullptr;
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

	static VkCompareOp ConvertComparisonFunc(ComparisonFunc func)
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
}
