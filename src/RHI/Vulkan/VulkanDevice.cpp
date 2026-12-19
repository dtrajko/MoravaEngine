#include "RHI/Vulkan/VulkanDevice.h"
#include "RHI/Vulkan/VulkanCommandList.h"
#include "RHI/Vulkan/VulkanResources.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include "H2M/Platform/Vulkan/VulkanContextH2M.h"

#include "Core/Log.h"

#include <algorithm>
#include <string>


namespace RHI::Vulkan
{
	static VulkanDevice* s_Device = nullptr; // the device alive (null after DestroyDevice: resources released then are left)
	static H2M::RefH2M<H2M::VulkanDeviceH2M> s_ContextDevice; // UseContextDevice

	void UseContextDevice(H2M::VulkanDeviceH2M* device)
	{
		s_ContextDevice = H2M::RefH2M<H2M::VulkanDeviceH2M>(device);
	}

	VulkanDevice* GetBackendDevice()
	{
		return s_Device;
	}

	void NotYet(const char* what, const char* phase)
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

	void SetObjectName(VkDevice device, VkObjectType type, uint64_t handle, const std::string& name)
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

	void ReleaseToDevice(Resource* resource, Destroyable* destroyable)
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

	// ---- The device

	VulkanDevice::VulkanDevice(const DeviceDesc& desc, H2M::RefH2M<H2M::VulkanDeviceH2M> contextDevice) : m_Desc(desc)
	{
		m_H2MDevice = contextDevice;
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

	VulkanDevice::~VulkanDevice()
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

	bool VulkanDevice::QueryFeatureSupport(Feature feature) const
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

	FormatSupport VulkanDevice::QueryFormatSupport(Format format) const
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

	NativeObject VulkanDevice::GetNativeObject(ObjectType type)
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

	void VulkanDevice::RunGarbageCollection()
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

	void VulkanDevice::Release(Resource* resource)
	{
		std::lock_guard<std::mutex> lock(m_ReleasedMutex);
		m_Released.push_back({ resource, m_FrameNumber });
	}

	TextureHandle VulkanDevice::CreateTexture(const TextureDesc& desc)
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

	BufferHandle VulkanDevice::CreateBuffer(const BufferDesc& desc)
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

	void* VulkanDevice::MapBuffer(Buffer* buffer, CpuAccess cpuAccess)
	{
		if (!buffer || buffer->GetDesc().CpuAccess == CpuAccess::None || cpuAccess == CpuAccess::None)
		{
			Log::GetLogger()->error("RHI Vulkan: MapBuffer of a buffer the CPU has no access to ('{0}')", buffer ? buffer->GetDesc().DebugName : "");
			return nullptr;
		}
		return static_cast<VulkanBuffer*>(buffer)->GetMapped();
	}

	SamplerHandle VulkanDevice::CreateSampler(const SamplerDesc& desc)
	{
		VulkanSampler* sampler = new VulkanSampler(desc);
		SamplerHandle handle(sampler);
		return sampler->Create(m_Device) ? handle : nullptr;
	}

	CommandListHandle VulkanDevice::CreateCommandList(const CommandListParameters& params)
	{
		return CommandListHandle(new VulkanCommandList(*this, params));
	}

	uint64_t VulkanDevice::ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue executionQueue)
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

	void VulkanDevice::Free(Resource* resource)
	{
		if (Destroyable* destroyable = dynamic_cast<Destroyable*>(resource))
		{
			destroyable->DestroyNative();
			delete destroyable;
			return;
		}
		Log::GetLogger()->error("RHI Vulkan: a released resource of a kind the garbage collection doesn't know (left)");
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
		VulkanDevice* device = new VulkanDevice(desc, s_ContextDevice);
		s_Device = device;
		return device;
	}
}
