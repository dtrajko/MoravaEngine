#include "RHI/Vulkan/VulkanRHI.h"

#include "H2M/Platform/Vulkan/VulkanAllocatorH2M.h"
#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"

#include "Core/Log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <string>
#include <mutex>
#include <vector>


/**
 * The Vulkan backend, phase R1: the device (on H2M's VulkanContextH2M), buffers, the garbage collection of released
 * resources, and command lists that upload into buffers. Textures, samplers and staging textures come in R1.2; pipelines,
 * binding, render passes and draws in R2; queries and acceleration structures with the passes that use them (R2, R4).
 * A call that isn't there yet logs which phase brings it, once, and does nothing.
 */
namespace RHI::Vulkan
{
	class VulkanDevice;

	static VulkanDevice* s_Device = nullptr; // the device alive (null after DestroyDevice: resources released then are left)
	static H2M::RefH2M<H2M::VulkanDeviceH2M> s_ContextDevice; // UseContextDevice

	void UseContextDevice(H2M::VulkanDeviceH2M* device)
	{
		s_ContextDevice = H2M::RefH2M<H2M::VulkanDeviceH2M>(device);
	}

	static void NotYet(const char* what, const char* phase)
	{
		static std::mutex s_Mutex;
		static std::vector<const char*> s_Logged;
		std::lock_guard<std::mutex> lock(s_Mutex);
		for (const char* logged : s_Logged)
		{
			if (logged == what)
			{
				return;
			}
		}
		s_Logged.push_back(what);
		Log::GetLogger()->error("RHI Vulkan: {0} isn't there yet (phase {1})", what, phase);
	}

	// ---- Formats

	struct FormatMapping
	{
		Format Rhi;
		VkFormat Vk;
	};

	static const std::array<FormatMapping, (size_t)Format::COUNT> s_FormatMap = { {
		{ Format::UNKNOWN,           VK_FORMAT_UNDEFINED },
		{ Format::R8_UNORM,          VK_FORMAT_R8_UNORM },
		{ Format::RG8_UNORM,         VK_FORMAT_R8G8_UNORM },
		{ Format::RGBA8_UINT,        VK_FORMAT_R8G8B8A8_UINT },
		{ Format::RGBA8_UNORM,       VK_FORMAT_R8G8B8A8_UNORM },
		{ Format::SRGBA8_UNORM,      VK_FORMAT_R8G8B8A8_SRGB },
		{ Format::BGRA8_UNORM,       VK_FORMAT_B8G8R8A8_UNORM },
		{ Format::SBGRA8_UNORM,      VK_FORMAT_B8G8R8A8_SRGB },
		{ Format::R16_UINT,          VK_FORMAT_R16_UINT },
		{ Format::R16_FLOAT,         VK_FORMAT_R16_SFLOAT },
		{ Format::RG16_FLOAT,        VK_FORMAT_R16G16_SFLOAT },
		{ Format::RGBA16_UINT,       VK_FORMAT_R16G16B16A16_UINT },
		{ Format::RGBA16_FLOAT,      VK_FORMAT_R16G16B16A16_SFLOAT },
		{ Format::R32_UINT,          VK_FORMAT_R32_UINT },
		{ Format::R32_SINT,          VK_FORMAT_R32_SINT },
		{ Format::R32_FLOAT,         VK_FORMAT_R32_SFLOAT },
		{ Format::RG32_SINT,         VK_FORMAT_R32G32_SINT },
		{ Format::RG32_FLOAT,        VK_FORMAT_R32G32_SFLOAT },
		{ Format::RGB32_SINT,        VK_FORMAT_R32G32B32_SINT },
		{ Format::RGB32_FLOAT,       VK_FORMAT_R32G32B32_SFLOAT },
		{ Format::RGBA32_UINT,       VK_FORMAT_R32G32B32A32_UINT },
		{ Format::RGBA32_SINT,       VK_FORMAT_R32G32B32A32_SINT },
		{ Format::RGBA32_FLOAT,      VK_FORMAT_R32G32B32A32_SFLOAT },
		{ Format::R10G10B10A2_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32 },
		{ Format::R11G11B10_FLOAT,   VK_FORMAT_B10G11R11_UFLOAT_PACK32 },
		{ Format::D16,               VK_FORMAT_D16_UNORM },
		{ Format::D24S8,             VK_FORMAT_D24_UNORM_S8_UINT },
		{ Format::D32,               VK_FORMAT_D32_SFLOAT },
		{ Format::D32S8,             VK_FORMAT_D32_SFLOAT_S8_UINT },
		{ Format::BC5_UNORM,         VK_FORMAT_BC5_UNORM_BLOCK },
		{ Format::BC7_UNORM,         VK_FORMAT_BC7_UNORM_BLOCK },
		{ Format::BC7_UNORM_SRGB,    VK_FORMAT_BC7_SRGB_BLOCK },
	} };

	VkFormat ConvertFormat(Format format)
	{
		const size_t index = (size_t)format;
		return index < s_FormatMap.size() ? s_FormatMap[index].Vk : VK_FORMAT_UNDEFINED;
	}

	Format ConvertFormat(VkFormat format)
	{
		for (const FormatMapping& mapping : s_FormatMap)
		{
			if (mapping.Vk == format)
			{
				return mapping.Rhi;
			}
		}
		return Format::UNKNOWN;
	}

	// The backend's resources that own Vulkan objects: their last reference queues them for the garbage collection, which
	// destroys the Vulkan objects (DestroyNative) and deletes them
	class Destroyable
	{
	public:
		virtual ~Destroyable() = default;
		virtual void DestroyNative() = 0;
	};

	// Resource::OnLastRelease of a Destroyable: to the device's queue (after DestroyDevice: deleted, its Vulkan objects left
	// to the process's end)
	static void ReleaseToDevice(Resource* resource, Destroyable* destroyable);

	static void SetObjectName(VkDevice device, VkObjectType type, uint64_t handle, const std::string& name)
	{
		static PFN_vkSetDebugUtilsObjectNameEXT s_SetName = (PFN_vkSetDebugUtilsObjectNameEXT)vkGetInstanceProcAddr(
			H2M::VulkanContextH2M::GetInstance(), "vkSetDebugUtilsObjectNameEXT");
		if (!s_SetName || name.empty() || !handle)
		{
			return;
		}
		VkDebugUtilsObjectNameInfoEXT nameInfo = {};
		nameInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
		nameInfo.objectType = type;
		nameInfo.objectHandle = handle;
		nameInfo.pObjectName = name.c_str();
		s_SetName(device, &nameInfo);
	}

	// ---- Buffers

	class VulkanBuffer final : public Buffer, public Destroyable
	{
	public:
		VulkanBuffer(const BufferDesc& desc) : m_Desc(desc) {}

		const BufferDesc& GetDesc() const override { return m_Desc; }

		NativeObject GetNativeObject(ObjectType type) override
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

		void* GetMapped() const { return m_AllocationInfo.pMappedData; }

		// Its memory: the key of the writes kept for Present (VulkanFrameSync)
		VkDeviceMemory GetMemory() const { return m_AllocationInfo.deviceMemory; }

		bool Create(VkDevice device, bool deviceAddress)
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

		void DestroyNative() override
		{
			if (m_Buffer)
			{
				vmaDestroyBuffer(H2M::VulkanAllocatorH2M::GetVMAAllocator(), m_Buffer, m_Allocation);
				m_Buffer = VK_NULL_HANDLE;
				m_Allocation = nullptr;
			}
		}

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		BufferDesc m_Desc;
		VkBuffer m_Buffer = VK_NULL_HANDLE;
		VmaAllocation m_Allocation = nullptr;
		VmaAllocationInfo m_AllocationInfo = {};
		VkDeviceAddress m_Address = 0;
	};

	// ---- Textures

	static VkImageAspectFlags GetAspects(Format format)
	{
		const FormatInfo& info = GetFormatInfo(format);
		if (info.HasDepth || info.HasStencil)
		{
			return (info.HasDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (info.HasStencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
		}
		return VK_IMAGE_ASPECT_COLOR_BIT;
	}

	static VkImageViewType GetViewType(TextureDimension dimension)
	{
		switch (dimension)
		{
		case TextureDimension::Texture1D: return VK_IMAGE_VIEW_TYPE_1D;
		case TextureDimension::Texture2DArray: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
		case TextureDimension::TextureCube: return VK_IMAGE_VIEW_TYPE_CUBE;
		case TextureDimension::TextureCubeArray: return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
		case TextureDimension::Texture3D: return VK_IMAGE_VIEW_TYPE_3D;
		default: return VK_IMAGE_VIEW_TYPE_2D;
		}
	}

	class VulkanTexture final : public Texture, public Destroyable
	{
	public:
		VulkanTexture(const TextureDesc& desc) : m_Desc(desc) {}

		const TextureDesc& GetDesc() const override { return m_Desc; }

		NativeObject GetNativeObject(ObjectType type) override
		{
			switch (type)
			{
			case ObjectType::VK_Image: return NativeObject((uint64_t)m_Image);
			case ObjectType::VK_ImageView: return NativeObject((uint64_t)GetView(AllSubresources, TextureDimension::Unknown, Format::UNKNOWN, 0));
			default: return NativeObject();
			}
		}

		bool Create(VkDevice device)
		{
			m_Device = device;
			const FormatInfo& info = GetFormatInfo(m_Desc.Format);
			VkImageCreateInfo imageInfo = {};
			imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
			imageInfo.imageType = m_Desc.Dimension == TextureDimension::Texture1D ? VK_IMAGE_TYPE_1D :
				m_Desc.Dimension == TextureDimension::Texture3D ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
			imageInfo.format = ConvertFormat(m_Desc.Format);
			imageInfo.extent = { m_Desc.Width, m_Desc.Height, m_Desc.Dimension == TextureDimension::Texture3D ? m_Desc.Depth : 1u };
			imageInfo.mipLevels = m_Desc.MipLevels;
			imageInfo.arrayLayers = m_Desc.Dimension == TextureDimension::Texture3D ? 1u : m_Desc.ArraySize;
			imageInfo.samples = (VkSampleCountFlagBits)m_Desc.SampleCount;
			imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
			imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			if (m_Desc.Dimension == TextureDimension::TextureCube || m_Desc.Dimension == TextureDimension::TextureCubeArray)
			{
				imageInfo.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
			}
			if (m_Desc.IsTypeless)
			{
				imageInfo.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
			}
			// Every texture can be copied to and from (as NVRHI's textures)
			imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
			if (m_Desc.IsShaderResource) imageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
			if (m_Desc.IsStorage) imageInfo.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
			if (m_Desc.IsRenderTarget)
			{
				imageInfo.usage |= info.HasDepth || info.HasStencil ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
			}
			if (imageInfo.format == VK_FORMAT_UNDEFINED)
			{
				Log::GetLogger()->error("RHI Vulkan: texture '{0}' has no format", m_Desc.DebugName);
				return false;
			}

			VmaAllocationCreateInfo allocationInfo = {};
			allocationInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
			const VkResult result = vmaCreateImage(H2M::VulkanAllocatorH2M::GetVMAAllocator(), &imageInfo, &allocationInfo, &m_Image, &m_Allocation, nullptr);
			if (result != VK_SUCCESS)
			{
				Log::GetLogger()->error("RHI Vulkan: texture '{0}' ({1} x {2}, {3}) not made: VkResult {4}", m_Desc.DebugName, m_Desc.Width, m_Desc.Height,
					info.Name, (int)result);
				return false;
			}
			SetObjectName(device, VK_OBJECT_TYPE_IMAGE, (uint64_t)m_Image, m_Desc.DebugName);
			return true;
		}

		// A view of a part of the texture, made the first time it is asked for and kept as long as the texture
		VkImageView GetView(TextureSubresourceRange subresources, TextureDimension dimension, Format format, VkImageAspectFlags aspects)
		{
			if (!m_Image)
			{
				return VK_NULL_HANDLE;
			}
			if (subresources.NumMipLevels == TextureSubresourceRange::AllMipLevels)
			{
				subresources.NumMipLevels = m_Desc.MipLevels - subresources.BaseMipLevel;
			}
			if (subresources.NumArraySlices == TextureSubresourceRange::AllArraySlices)
			{
				subresources.NumArraySlices = (m_Desc.Dimension == TextureDimension::Texture3D ? 1u : m_Desc.ArraySize) - subresources.BaseArraySlice;
			}
			if (dimension == TextureDimension::Unknown)
			{
				dimension = m_Desc.Dimension;
			}
			if (format == Format::UNKNOWN)
			{
				format = m_Desc.Format;
			}
			if (aspects == 0)
			{
				aspects = GetAspects(format);
			}

			std::lock_guard<std::mutex> lock(m_ViewsMutex);
			for (const View& view : m_Views)
			{
				if (view.Subresources.BaseMipLevel == subresources.BaseMipLevel && view.Subresources.NumMipLevels == subresources.NumMipLevels &&
					view.Subresources.BaseArraySlice == subresources.BaseArraySlice && view.Subresources.NumArraySlices == subresources.NumArraySlices &&
					view.Dimension == dimension && view.Format == format && view.Aspects == aspects)
				{
					return view.Handle;
				}
			}
			VkImageViewCreateInfo viewInfo = {};
			viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
			viewInfo.image = m_Image;
			viewInfo.viewType = GetViewType(dimension);
			viewInfo.format = ConvertFormat(format);
			viewInfo.subresourceRange = { aspects, subresources.BaseMipLevel, subresources.NumMipLevels, subresources.BaseArraySlice, subresources.NumArraySlices };
			View view;
			view.Subresources = subresources;
			view.Dimension = dimension;
			view.Format = format;
			view.Aspects = aspects;
			if (vkCreateImageView(m_Device, &viewInfo, nullptr, &view.Handle) != VK_SUCCESS)
			{
				Log::GetLogger()->error("RHI Vulkan: a view of texture '{0}' not made", m_Desc.DebugName);
				return VK_NULL_HANDLE;
			}
			m_Views.push_back(view);
			return view.Handle;
		}

		void DestroyNative() override
		{
			for (const View& view : m_Views)
			{
				vkDestroyImageView(m_Device, view.Handle, nullptr);
			}
			m_Views.clear();
			if (m_Image)
			{
				vmaDestroyImage(H2M::VulkanAllocatorH2M::GetVMAAllocator(), m_Image, m_Allocation);
				m_Image = VK_NULL_HANDLE;
				m_Allocation = nullptr;
			}
		}

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		struct View
		{
			TextureSubresourceRange Subresources;
			TextureDimension Dimension;
			RHI::Format Format;
			VkImageAspectFlags Aspects;
			VkImageView Handle = VK_NULL_HANDLE;
		};

		TextureDesc m_Desc;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkImage m_Image = VK_NULL_HANDLE;
		VmaAllocation m_Allocation = nullptr;
		std::mutex m_ViewsMutex;
		std::vector<View> m_Views;
	};

	VkImageView GetVkImageView(Texture* texture, TextureSubresourceRange subresources, TextureDimension dimension, Format format, VkImageAspectFlags aspects)
	{
		return texture ? static_cast<VulkanTexture*>(texture)->GetView(subresources, dimension, format, aspects) : VK_NULL_HANDLE;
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

	class VulkanSampler final : public Sampler, public Destroyable
	{
	public:
		VulkanSampler(const SamplerDesc& desc) : m_Desc(desc) {}

		const SamplerDesc& GetDesc() const override { return m_Desc; }

		NativeObject GetNativeObject(ObjectType type) override
		{
			return type == ObjectType::VK_Sampler ? NativeObject((uint64_t)m_Sampler) : NativeObject();
		}

		bool Create(VkDevice device)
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

		void DestroyNative() override
		{
			if (m_Sampler)
			{
				vkDestroySampler(m_Device, m_Sampler, nullptr);
				m_Sampler = VK_NULL_HANDLE;
			}
		}

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		SamplerDesc m_Desc;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkSampler m_Sampler = VK_NULL_HANDLE;
	};

	// ---- Command lists

	class VulkanCommandList final : public CommandList
	{
	public:
		VulkanCommandList(VulkanDevice& device, const CommandListParameters& params) : m_Device(device), m_Params(params) {}
		~VulkanCommandList() override;

		void Open() override;
		void Close() override;
		const CommandListParameters& GetDesc() const override { return m_Params; }

		// The recorded work, and the staging buffers it reads: Device::ExecuteCommandLists
		VkCommandBuffer TakeCommandBuffer() { return std::exchange(m_CommandBuffer, VK_NULL_HANDLE); }
		void ReleaseStaging() { m_Staging.clear(); }

		void WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes) override;
		void ClearBufferUInt(Buffer* buffer, uint32_t clearValue) override;
		void CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes) override;

		void ClearTextureFloat(Texture*, TextureSubresourceRange, const Color&) override { NotYet("CommandList::ClearTextureFloat", "R1.2"); }
		void ClearDepthStencilTexture(Texture*, TextureSubresourceRange, bool, float, bool, uint8_t) override { NotYet("CommandList::ClearDepthStencilTexture", "R1.2"); }
		void ClearTextureUInt(Texture*, TextureSubresourceRange, uint32_t) override { NotYet("CommandList::ClearTextureUInt", "R1.2"); }
		void CopyTexture(Texture*, const TextureRegion&, Texture*, const TextureRegion&) override { NotYet("CommandList::CopyTexture", "R1.2"); }
		void CopyTexture(StagingTexture*, const TextureRegion&, Texture*, const TextureRegion&) override { NotYet("CommandList::CopyTexture", "R1.2"); }
		void CopyTexture(Texture*, const TextureRegion&, StagingTexture*, const TextureRegion&) override { NotYet("CommandList::CopyTexture", "R1.2"); }
		void WriteTexture(Texture*, uint32_t, uint32_t, const void*, size_t, size_t) override { NotYet("CommandList::WriteTexture", "R1.2"); }
		void ResolveTexture(Texture*, const TextureSubresourceRange&, Texture*, const TextureSubresourceRange&) override { NotYet("CommandList::ResolveTexture", "R1.2"); }
		void GenerateMips(Texture*) override { NotYet("CommandList::GenerateMips", "R1.2"); }

		void BuildBottomLevelAccelStruct(rt::AccelStruct*, const rt::GeometryDesc*, size_t, rt::AccelStructBuildFlags) override { NotYet("CommandList::BuildBottomLevelAccelStruct", "R4"); }
		void BuildTopLevelAccelStruct(rt::AccelStruct*, const rt::InstanceDesc*, size_t, rt::AccelStructBuildFlags) override { NotYet("CommandList::BuildTopLevelAccelStruct", "R4"); }

		void BeginRenderPass(const RenderPassDesc&) override { NotYet("CommandList::BeginRenderPass", "R2"); }
		void EndRenderPass() override { NotYet("CommandList::EndRenderPass", "R2"); }
		void SetGraphicsState(const GraphicsState&) override { NotYet("CommandList::SetGraphicsState", "R2"); }
		void Draw(const DrawArguments&) override { NotYet("CommandList::Draw", "R2"); }
		void DrawIndexed(const DrawArguments&) override { NotYet("CommandList::DrawIndexed", "R2"); }
		void DrawIndirect(uint32_t, uint32_t) override { NotYet("CommandList::DrawIndirect", "R2"); }
		void DrawIndexedIndirect(uint32_t, uint32_t) override { NotYet("CommandList::DrawIndexedIndirect", "R2"); }
		void SetComputeState(const ComputeState&) override { NotYet("CommandList::SetComputeState", "R2"); }
		void Dispatch(uint32_t, uint32_t, uint32_t) override { NotYet("CommandList::Dispatch", "R2"); }
		void DispatchIndirect(uint32_t) override { NotYet("CommandList::DispatchIndirect", "R2"); }
		void SetDrawConstants(const void*, size_t) override { NotYet("CommandList::SetDrawConstants", "R2"); }

		void SetEnableAutomaticBarriers(bool enable) override { m_AutomaticBarriers = enable; }
		void BeginTrackingTextureState(Texture*, TextureSubresourceRange, ResourceStates) override { NotYet("CommandList::BeginTrackingTextureState", "R2"); }
		void BeginTrackingBufferState(Buffer*, ResourceStates) override { NotYet("CommandList::BeginTrackingBufferState", "R2"); }
		void SetTextureState(Texture*, TextureSubresourceRange, ResourceStates) override { NotYet("CommandList::SetTextureState", "R2"); }
		void SetBufferState(Buffer*, ResourceStates) override { NotYet("CommandList::SetBufferState", "R2"); }
		void SetAccelStructState(rt::AccelStruct*, ResourceStates) override { NotYet("CommandList::SetAccelStructState", "R4"); }
		void SetResourceStatesForBindingSet(BindingSet*) override { NotYet("CommandList::SetResourceStatesForBindingSet", "R2"); }
		void SetPermanentTextureState(Texture*, ResourceStates) override { NotYet("CommandList::SetPermanentTextureState", "R2"); }
		void SetPermanentBufferState(Buffer*, ResourceStates) override { NotYet("CommandList::SetPermanentBufferState", "R2"); }
		void CommitBarriers() override {}
		ResourceStates GetTextureSubresourceState(Texture*, uint32_t, uint32_t) override { return ResourceStates::Unknown; }
		ResourceStates GetBufferState(Buffer*) override { return ResourceStates::Unknown; }

		void BeginTimerQuery(TimerQuery*) override { NotYet("CommandList::BeginTimerQuery", "R2"); }
		void EndTimerQuery(TimerQuery*) override { NotYet("CommandList::EndTimerQuery", "R2"); }
		void BeginMarker(const char*) override {}
		void EndMarker() override {}

	private:
		// The command buffer, begun at the first command that needs one (a list of writes into CPU visible buffers has none)
		VkCommandBuffer GetCommandBuffer();

		VulkanDevice& m_Device;
		CommandListParameters m_Params;
		VkCommandBuffer m_CommandBuffer = VK_NULL_HANDLE;
		std::vector<BufferHandle> m_Staging;  // the uploads' staging buffers, until the list has executed
		bool m_Open = false;
		bool m_Copied = false;                 // copies recorded: a barrier at Close makes them visible to later work
		bool m_AutomaticBarriers = false;
	};

	// ---- The device

	class VulkanDevice final : public Device
	{
	public:
		VulkanDevice(const DeviceDesc& desc) : m_Desc(desc)
		{
			m_H2MDevice = s_ContextDevice;
			m_Device = m_H2MDevice->GetVulkanDevice();
			m_PhysicalDevice = m_H2MDevice->GetPhysicalDevice()->GetVulkanPhysicalDevice();
			m_RayTracing = desc.EnableRayTracing && m_H2MDevice->IsRayTracingSupported();

			const VkPhysicalDeviceProperties& properties = m_H2MDevice->GetPhysicalDevice()->GetProperties();
			m_DeviceInfo.Name = properties.deviceName;
			// The driver's version, as its maker encodes it (NVIDIA: 10.8.8.6 bits; the others: Vulkan's 10.10.12)
			const uint32_t driver = properties.driverVersion;
			if (properties.vendorID == 0x10DE)
			{
				m_DeviceInfo.Driver = std::to_string((driver >> 22) & 0x3FF) + "." + std::to_string((driver >> 14) & 0xFF);
			}
			else
			{
				m_DeviceInfo.Driver = std::to_string(driver >> 22) + "." + std::to_string((driver >> 12) & 0x3FF) + "." + std::to_string(driver & 0xFFF);
			}
			m_DeviceInfo.GraphicsAPI = GraphicsAPI::VULKAN;
			m_DeviceInfo.NativeAPI = "Vulkan";
			m_DeviceInfo.Discrete = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;

			const VkPhysicalDeviceLimits& limits = properties.limits;
			m_Limits.MaxTextureDimension2D = limits.maxImageDimension2D;
			m_Limits.MaxTextureArrayLayers = limits.maxImageArrayLayers;
			m_Limits.MaxBindingLayouts = std::min(limits.maxBoundDescriptorSets, 8u);
			m_Limits.MaxSampledTexturesPerStage = limits.maxPerStageDescriptorSampledImages;
			m_Limits.MaxSamplersPerStage = limits.maxPerStageDescriptorSamplers;
			m_Limits.MaxStorageBuffersPerStage = limits.maxPerStageDescriptorStorageBuffers;
			m_Limits.MaxStorageTexturesPerStage = limits.maxPerStageDescriptorStorageImages;
			m_Limits.MaxConstantBuffersPerStage = limits.maxPerStageDescriptorUniformBuffers;
			m_Limits.MaxConstantBufferBindingSize = limits.maxUniformBufferRange;
			m_Limits.MaxStorageBufferBindingSize = limits.maxStorageBufferRange;
			m_Limits.ConstantBufferOffsetAlignment = (uint32_t)limits.minUniformBufferOffsetAlignment;
			m_Limits.StorageBufferOffsetAlignment = (uint32_t)limits.minStorageBufferOffsetAlignment;
			m_Limits.MaxRenderTargets = limits.maxColorAttachments;
			m_Limits.MaxComputeThreadGroupSizeX = limits.maxComputeWorkGroupSize[0];
			m_Limits.MaxComputeThreadGroupSizeY = limits.maxComputeWorkGroupSize[1];
			m_Limits.MaxComputeThreadGroupSizeZ = limits.maxComputeWorkGroupSize[2];
			m_Limits.MaxComputeThreadsPerGroup = limits.maxComputeWorkGroupInvocations;
			m_Limits.MaxComputeSharedMemorySize = limits.maxComputeSharedMemorySize;
			m_TimerQueries = limits.timestampComputeAndGraphics == VK_TRUE;

			const VkPhysicalDeviceFeatures& enabled = m_H2MDevice->GetEnabledFeatures();
			m_DepthClamp = enabled.depthClamp == VK_TRUE;
			m_Wireframe = enabled.fillModeNonSolid == VK_TRUE;
			m_MultiDrawIndirect = enabled.multiDrawIndirect == VK_TRUE;
			m_CompressionBC = enabled.textureCompressionBC == VK_TRUE;

			Log::GetLogger()->info("RHI: Vulkan device on {0} (driver {1}), ray tracing {2}", m_DeviceInfo.Name, m_DeviceInfo.Driver, m_RayTracing ? "on" : "off");
		}

		~VulkanDevice() override
		{
			WaitForIdle();
			std::lock_guard<std::mutex> lock(m_ReleasedMutex);
			for (const Released& released : m_Released)
			{
				Free(released.Object);
			}
			m_Released.clear();
			s_Device = nullptr;
			s_ContextDevice = nullptr;
		}

		GraphicsAPI GetGraphicsAPI() const override { return GraphicsAPI::VULKAN; }
		const DeviceInfo& GetDeviceInfo() const override { return m_DeviceInfo; }
		const Limits& GetLimits() const override { return m_Limits; }

		bool QueryFeatureSupport(Feature feature) const override
		{
			switch (feature)
			{
			case Feature::RayQuery:
			case Feature::RayTracingAccelStruct:
			case Feature::BindlessResources:     // (the engine enables descriptor indexing with ray tracing: VulkanDeviceH2M)
			case Feature::BufferDeviceAddress:
				return m_RayTracing;
			case Feature::TimerQueries: return m_TimerQueries;
			case Feature::TextureCompressionBC: return m_CompressionBC;
			case Feature::DepthClamp: return m_DepthClamp;
			case Feature::WireframeFill: return m_Wireframe;
			case Feature::DrawConstants: return true;
			case Feature::MultiDrawIndirect: return m_MultiDrawIndirect;
			default: return false;
			}
		}

		FormatSupport QueryFormatSupport(Format format) const override
		{
			const VkFormat vkFormat = ConvertFormat(format);
			if (vkFormat == VK_FORMAT_UNDEFINED)
			{
				return FormatSupport::None;
			}
			VkFormatProperties properties = {};
			vkGetPhysicalDeviceFormatProperties(m_PhysicalDevice, vkFormat, &properties);
			const VkFormatFeatureFlags optimal = properties.optimalTilingFeatures;
			const VkFormatFeatureFlags buffer = properties.bufferFeatures;
			FormatSupport support = FormatSupport::None;
			if (buffer & (VK_FORMAT_FEATURE_UNIFORM_TEXEL_BUFFER_BIT | VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT)) support |= FormatSupport::Buffer;
			if (format == Format::R16_UINT || format == Format::R32_UINT) support |= FormatSupport::IndexBuffer;
			if (buffer & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) support |= FormatSupport::VertexBuffer;
			if (optimal) support |= FormatSupport::Texture;
			if (optimal & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) support |= FormatSupport::DepthStencil;
			if (optimal & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) support |= FormatSupport::RenderTarget;
			if (optimal & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT) support |= FormatSupport::Blendable;
			if (optimal & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) support |= FormatSupport::ShaderLoad;
			if (optimal & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) support |= FormatSupport::ShaderSample;
			if (optimal & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) support |= FormatSupport::ShaderStorageLoad | FormatSupport::ShaderStorageStore;
			if (optimal & VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT) support |= FormatSupport::ShaderAtomic;
			return support;
		}

		NativeObject GetNativeObject(ObjectType type) override
		{
			switch (type)
			{
			case ObjectType::VK_Device: return NativeObject((void*)m_Device);
			case ObjectType::VK_PhysicalDevice: return NativeObject((void*)m_PhysicalDevice);
			case ObjectType::VK_Instance: return NativeObject((void*)H2M::VulkanContextH2M::GetInstance());
			case ObjectType::VK_Queue: return NativeObject((void*)m_H2MDevice->GetGraphicsQueue());
			default: return NativeObject();
			}
		}

		Swapchain* GetSwapchain() override { return nullptr; }          // (R2: the window's swapchain moves behind the RHI)
		ImGuiRenderer* GetImGuiRenderer() override { return nullptr; }  // (R2)

		uint32_t GetFramesInFlight() const override { return H2M::VulkanFrameSync::GetFramesInFlight(); }
		uint32_t GetFrameIndex() const override { return (uint32_t)(m_FrameNumber % GetFramesInFlight()); }
		uint64_t GetFrameNumber() const override { return m_FrameNumber; }

		void RunGarbageCollection() override
		{
			m_FrameNumber++;
			// Released this many frames ago: no frame in flight uses it (the frames' slots have all come round since)
			const uint64_t framesToWait = (uint64_t)GetFramesInFlight() + 2;
			std::vector<Resource*> freed;
			{
				std::lock_guard<std::mutex> lock(m_ReleasedMutex);
				size_t kept = 0;
				for (const Released& released : m_Released)
				{
					if (m_FrameNumber >= released.FrameNumber + framesToWait)
					{
						freed.push_back(released.Object);
					}
					else
					{
						m_Released[kept++] = released;
					}
				}
				m_Released.resize(kept);
			}
			for (Resource* resource : freed)
			{
				Free(resource);
			}
		}

		// A resource's last reference went (from any thread): freed by a later RunGarbageCollection
		void Release(Resource* resource)
		{
			std::lock_guard<std::mutex> lock(m_ReleasedMutex);
			m_Released.push_back({ resource, m_FrameNumber });
		}

		TextureHandle CreateTexture(const TextureDesc& desc) override
		{
			if (desc.Width == 0 || desc.Height == 0 || desc.MipLevels == 0 || desc.ArraySize == 0)
			{
				Log::GetLogger()->error("RHI Vulkan: texture '{0}' of {1} x {2}, {3} mips, {4} slices", desc.DebugName, desc.Width, desc.Height,
					desc.MipLevels, desc.ArraySize);
				return nullptr;
			}
			VulkanTexture* texture = new VulkanTexture(desc);
			TextureHandle handle(texture);
			return texture->Create(m_Device) ? handle : nullptr;
		}
		StagingTextureHandle CreateStagingTexture(const TextureDesc&, CpuAccess) override { NotYet("Device::CreateStagingTexture", "R1.2"); return nullptr; }
		void* MapStagingTexture(StagingTexture*, const TextureRegion&, CpuAccess, size_t*) override { NotYet("Device::MapStagingTexture", "R1.2"); return nullptr; }
		void UnmapStagingTexture(StagingTexture*) override {}

		BufferHandle CreateBuffer(const BufferDesc& desc) override
		{
			if (desc.ByteSize == 0)
			{
				Log::GetLogger()->error("RHI Vulkan: buffer '{0}' of 0 bytes", desc.DebugName);
				return nullptr;
			}
			VulkanBuffer* buffer = new VulkanBuffer(desc);
			BufferHandle handle(buffer);
			if (!buffer->Create(m_Device, m_RayTracing))
			{
				return nullptr;
			}
			return handle;
		}

		void* MapBuffer(Buffer* buffer, CpuAccess cpuAccess) override
		{
			if (!buffer || buffer->GetDesc().CpuAccess == CpuAccess::None || cpuAccess == CpuAccess::None)
			{
				Log::GetLogger()->error("RHI Vulkan: MapBuffer of a buffer the CPU has no access to ('{0}')", buffer ? buffer->GetDesc().DebugName : "");
				return nullptr;
			}
			return static_cast<VulkanBuffer*>(buffer)->GetMapped();
		}

		void UnmapBuffer(Buffer*) override {} // (mapped as long as it lives)

		ShaderHandle CreateShader(const ShaderDesc&, const void*, size_t) override { NotYet("Device::CreateShader", "R2"); return nullptr; }
		SamplerHandle CreateSampler(const SamplerDesc& desc) override
		{
			VulkanSampler* sampler = new VulkanSampler(desc);
			SamplerHandle handle(sampler);
			return sampler->Create(m_Device) ? handle : nullptr;
		}
		VertexInputLayoutHandle CreateVertexInputLayout(const VertexAttributeDesc*, uint32_t, Shader*) override { NotYet("Device::CreateVertexInputLayout", "R2"); return nullptr; }

		EventQueryHandle CreateEventQuery() override { NotYet("Device::CreateEventQuery", "R1.2"); return nullptr; }
		void SetEventQuery(EventQuery*, CommandQueue) override {}
		bool PollEventQuery(EventQuery*) override { return true; }
		void WaitEventQuery(EventQuery*) override {}
		void ResetEventQuery(EventQuery*) override {}
		TimerQueryHandle CreateTimerQuery() override { NotYet("Device::CreateTimerQuery", "R2"); return nullptr; }
		bool PollTimerQuery(TimerQuery*) override { return false; }
		float GetTimerQueryTime(TimerQuery*) override { return 0.0f; }
		void ResetTimerQuery(TimerQuery*) override {}

		GraphicsPipelineHandle CreateGraphicsPipeline(const GraphicsPipelineDesc&, const FramebufferInfo&) override { NotYet("Device::CreateGraphicsPipeline", "R2"); return nullptr; }
		ComputePipelineHandle CreateComputePipeline(const ComputePipelineDesc&) override { NotYet("Device::CreateComputePipeline", "R2"); return nullptr; }
		BindingLayoutHandle CreateBindingLayout(const BindingLayoutDesc&) override { NotYet("Device::CreateBindingLayout", "R2"); return nullptr; }
		BindingLayoutHandle CreateBindlessLayout(const BindlessLayoutDesc&) override { NotYet("Device::CreateBindlessLayout", "R3"); return nullptr; }
		BindingSetHandle CreateBindingSet(const BindingSetDesc&, BindingLayout*) override { NotYet("Device::CreateBindingSet", "R2"); return nullptr; }
		BindlessTableHandle CreateBindlessTable(BindingLayout*) override { NotYet("Device::CreateBindlessTable", "R3"); return nullptr; }
		void ResizeBindlessTable(BindlessTable*, uint32_t, bool) override {}
		bool WriteBindlessTable(BindlessTable*, const BindingSetItem&) override { return false; }

		rt::AccelStructHandle CreateAccelStruct(const rt::AccelStructDesc&) override { NotYet("Device::CreateAccelStruct", "R4"); return nullptr; }

		CommandListHandle CreateCommandList(const CommandListParameters& params) override
		{
			return CommandListHandle(new VulkanCommandList(*this, params));
		}

		uint64_t ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue executionQueue) override
		{
			(void)executionQueue; // one queue (the graphics queue) for now
			for (size_t i = 0; i < numCommandLists; i++)
			{
				VulkanCommandList* list = static_cast<VulkanCommandList*>(commandLists[i]);
				const VkCommandBuffer commandBuffer = list->TakeCommandBuffer();
				if (commandBuffer)
				{
					// Submitted and waited for, as the engine's uploads are now (R2: with the frame's own submit). The writes kept
					// for Present go first (FlushCommandBuffer: this work may read them)
					m_H2MDevice->FlushCommandBuffer(commandBuffer);
				}
				list->ReleaseStaging();
			}
			return ++m_SubmissionNumber;
		}

		void WaitForIdle() override
		{
			vkDeviceWaitIdle(m_Device);
		}

		// For the command lists
		VkCommandBuffer BeginCommandBuffer() { return m_H2MDevice->GetCommandBuffer(true); }
		void FreeCommandBuffer(VkCommandBuffer commandBuffer)
		{
			// A list closed and never executed: its recording ended (FlushCommandBuffer frees the executed ones)
			m_H2MDevice->FlushCommandBuffer(commandBuffer);
		}

	private:
		struct Released
		{
			Resource* Object;
			uint64_t FrameNumber;
		};

		// The Vulkan objects of a released resource, and the resource (each kind the garbage collection gets)
		static void Free(Resource* resource)
		{
			if (Destroyable* destroyable = dynamic_cast<Destroyable*>(resource))
			{
				destroyable->DestroyNative();
				delete destroyable;
				return;
			}
			Log::GetLogger()->error("RHI Vulkan: a released resource of a kind the garbage collection doesn't know (left)");
		}

		DeviceDesc m_Desc;
		H2M::RefH2M<H2M::VulkanDeviceH2M> m_H2MDevice;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkPhysicalDevice m_PhysicalDevice = VK_NULL_HANDLE;
		DeviceInfo m_DeviceInfo;
		Limits m_Limits;
		bool m_RayTracing = false;
		bool m_TimerQueries = false;
		bool m_DepthClamp = false;
		bool m_Wireframe = false;
		bool m_MultiDrawIndirect = false;
		bool m_CompressionBC = false;

		std::atomic<uint64_t> m_FrameNumber{ 0 };
		uint64_t m_SubmissionNumber = 0;
		std::mutex m_ReleasedMutex;
		std::vector<Released> m_Released;
	};

	static void ReleaseToDevice(Resource* resource, Destroyable* destroyable)
	{
		if (s_Device)
		{
			s_Device->Release(resource);
		}
		else
		{
			delete destroyable; // after DestroyDevice: its Vulkan objects are left to the process's end
		}
	}

	// ---- Command lists

	VulkanCommandList::~VulkanCommandList()
	{
		if (m_CommandBuffer && s_Device)
		{
			m_Device.FreeCommandBuffer(m_CommandBuffer);
		}
	}

	void VulkanCommandList::Open()
	{
		if (m_CommandBuffer)
		{
			// Opened again without being executed: its last recording runs now
			m_Device.FreeCommandBuffer(TakeCommandBuffer());
		}
		m_Staging.clear();
		m_Copied = false;
		m_Open = true;
	}

	void VulkanCommandList::Close()
	{
		if (m_CommandBuffer && m_Copied)
		{
			// The copies' writes before whatever reads the buffers after (the frame's work, submitted later)
			VkMemoryBarrier barrier = {};
			barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
			vkCmdPipelineBarrier(m_CommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
		}
		m_Open = false;
	}

	VkCommandBuffer VulkanCommandList::GetCommandBuffer()
	{
		if (!m_CommandBuffer)
		{
			m_CommandBuffer = m_Device.BeginCommandBuffer();
		}
		return m_CommandBuffer;
	}

	void VulkanCommandList::WriteBuffer(Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes)
	{
		if (!buffer || !data || byteSize == 0)
		{
			return;
		}
		VulkanBuffer* vulkanBuffer = static_cast<VulkanBuffer*>(buffer);
		if (destOffsetBytes + byteSize > buffer->GetDesc().ByteSize)
		{
			Log::GetLogger()->error("RHI Vulkan: WriteBuffer past the end of '{0}' ({1} + {2} > {3} bytes)", buffer->GetDesc().DebugName, destOffsetBytes,
				byteSize, buffer->GetDesc().ByteSize);
			return;
		}
		if (buffer->GetDesc().CpuAccess == CpuAccess::Write)
		{
			// Into its memory when no frame in flight reads it any more: at Present (VulkanFrameSync; at once with one frame in
			// flight)
			uint8_t* destination = (uint8_t*)vulkanBuffer->GetMapped() + destOffsetBytes;
			H2M::VulkanFrameSync::WriteMapped(vulkanBuffer->GetMemory(), destination, data, byteSize);
			return;
		}

		// A GPU-only buffer: through a staging buffer and a copy
		BufferDesc stagingDesc;
		stagingDesc.ByteSize = byteSize;
		stagingDesc.CpuAccess = CpuAccess::Write;
		stagingDesc.DebugName = "Staging for " + buffer->GetDesc().DebugName;
		BufferHandle staging = s_Device->CreateBuffer(stagingDesc);
		if (!staging)
		{
			return;
		}
		std::memcpy(static_cast<VulkanBuffer*>(staging.Get())->GetMapped(), data, byteSize);
		CopyBuffer(buffer, destOffsetBytes, staging.Get(), 0, byteSize);
		m_Staging.push_back(staging);
	}

	void VulkanCommandList::ClearBufferUInt(Buffer* buffer, uint32_t clearValue)
	{
		if (!buffer)
		{
			return;
		}
		vkCmdFillBuffer(GetCommandBuffer(), GetVkBuffer(buffer), 0, VK_WHOLE_SIZE, clearValue);
		m_Copied = true;
	}

	void VulkanCommandList::CopyBuffer(Buffer* dest, uint64_t destOffsetBytes, Buffer* src, uint64_t srcOffsetBytes, uint64_t dataSizeBytes)
	{
		if (!dest || !src || dataSizeBytes == 0)
		{
			return;
		}
		VkBufferCopy region = {};
		region.srcOffset = srcOffsetBytes;
		region.dstOffset = destOffsetBytes;
		region.size = dataSizeBytes;
		vkCmdCopyBuffer(GetCommandBuffer(), GetVkBuffer(src), GetVkBuffer(dest), 1, &region);
		m_Copied = true;
	}

	// ---- Making the device

	Device* CreateDevice(const DeviceDesc& desc)
	{
		if (!s_ContextDevice || !H2M::VulkanContextH2M::GetInstance())
		{
			Log::GetLogger()->error("RHI Vulkan: no Vulkan device (the window's context makes it first: UseContextDevice)");
			return nullptr;
		}
		// (RHI::DestroyDevice deletes it: its destructor frees what was released, and s_Device goes, so resources released
		// later are left to the process's end)
		VulkanDevice* device = new VulkanDevice(desc);
		s_Device = device;
		return device;
	}
}
