#include "RHI/Vulkan/VulkanDevice.h"
#include "RHI/Vulkan/VulkanTarget.h"
#include "RHI/Vulkan/VulkanCommandList.h"
#include "RHI/Vulkan/VulkanResources.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include "Platform/Vulkan/VulkanAllocator.h"
#include "Platform/Vulkan/VulkanContext.h"

#include "Core/CpuStats.h"
#include "Core/Log.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <string>

// The RHI frees only what the GPU is done with (RunGarbageCollection): its calls need no wait before them
#include "Platform/Vulkan/VulkanSyncShimUndef.h"


namespace RHI::Vulkan
{
	static VulkanDevice* s_Device = nullptr; // the device alive (null after DestroyDevice: resources released then are left)
	static ::Ref<::VulkanDevice> s_ContextDevice; // UseContextDevice

	// Staging buffers the GPU hasn't read yet, at most (loading a scene: the CPU waits for the GPU's oldest uploads past it)
	static constexpr uint64_t MaxPendingStagingBytes = 256ull * 1024 * 1024;

	void UseContextDevice(::VulkanDevice* device)
	{
		s_ContextDevice = ::Ref<::VulkanDevice>(device);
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
			::VulkanContext::GetInstance(), "vkSetDebugUtilsObjectNameEXT");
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

	void DestroyStaging(const StagingBuffer& staging)
	{
		vmaDestroyBuffer(::VulkanAllocator::GetVMAAllocator(), staging.Buffer, staging.Allocation);
	}

	// ---- The device

	VulkanDevice::VulkanDevice(const DeviceDesc& desc, ::Ref<::VulkanDevice> contextDevice) : m_Desc(desc)
	{
		m_ContextDevice = contextDevice;
		m_Device = m_ContextDevice->GetVulkanDevice();
		m_PhysicalDevice = m_ContextDevice->GetPhysicalDevice()->GetVulkanPhysicalDevice();
		m_Queue = m_ContextDevice->GetGraphicsQueue();
		m_RayTracing = desc.EnableRayTracing && m_ContextDevice->IsRayTracingSupported();

		const VkPhysicalDeviceProperties& properties = m_ContextDevice->GetPhysicalDevice()->GetProperties();
		m_DeviceInfo.Name = properties.deviceName;
		switch (properties.vendorID)
		{
		case 0x10DE: m_DeviceInfo.Vendor = "NVIDIA"; break;
		case 0x1002: m_DeviceInfo.Vendor = "AMD"; break;
		case 0x8086: m_DeviceInfo.Vendor = "Intel"; break;
		case 0x106B: m_DeviceInfo.Vendor = "Apple"; break;
		case 0x13B5: m_DeviceInfo.Vendor = "ARM"; break;
		case 0x5143: m_DeviceInfo.Vendor = "Qualcomm"; break;
		default: break;
		}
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
		m_DeviceInfo.APIName = MoravaVulkanVersionName();
		m_DeviceInfo.NativeAPI = "Vulkan " + std::to_string(VK_API_VERSION_MAJOR(properties.apiVersion)) + "." +
			std::to_string(VK_API_VERSION_MINOR(properties.apiVersion)) + "." + std::to_string(VK_API_VERSION_PATCH(properties.apiVersion));
		// (A Mac's GPU is in its processor, but made for games as a graphics card is)
		m_DeviceInfo.Discrete = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU || properties.vendorID == 0x106B;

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
		m_TimestampPeriod = limits.timestampPeriod;
		{
			// The graphics queue's valid timestamp bits (the higher ones are garbage)
			uint32_t familyCount = 0;
			vkGetPhysicalDeviceQueueFamilyProperties(m_PhysicalDevice, &familyCount, nullptr);
			std::vector<VkQueueFamilyProperties> families(familyCount);
			vkGetPhysicalDeviceQueueFamilyProperties(m_PhysicalDevice, &familyCount, families.data());
			const int32_t graphics = m_ContextDevice->GetPhysicalDevice()->GetQueueFamilyIndices().Graphics;
			const uint32_t validBits = graphics >= 0 && graphics < (int32_t)familyCount ? families[graphics].timestampValidBits : 64;
			m_TimestampMask = validBits >= 64 ? ~0ull : ((1ull << validBits) - 1ull);
		}
		// (Timer queries are reset by the CPU: Vulkan 1.2's hostQueryReset)
		m_TimerQueries = limits.timestampComputeAndGraphics == VK_TRUE && m_ContextDevice->IsHostQueryResetEnabled();

		const VkPhysicalDeviceFeatures& enabled = m_ContextDevice->GetEnabledFeatures();
		m_DepthClamp = enabled.depthClamp == VK_TRUE;
		m_Wireframe = enabled.fillModeNonSolid == VK_TRUE;
		m_WideLines = enabled.wideLines == VK_TRUE;
		m_Limits.MaxLineWidth = m_WideLines ? std::max(limits.lineWidthRange[1], 1.0f) : 1.0f;
		m_MultiDrawIndirect = enabled.multiDrawIndirect == VK_TRUE;
		m_CubeArrays = enabled.imageCubeArray == VK_TRUE;
		m_PipelineStatistics = enabled.pipelineStatisticsQuery == VK_TRUE && m_ContextDevice->IsHostQueryResetEnabled();
		m_CompressionBC = enabled.textureCompressionBC == VK_TRUE;

		m_StoreOpNone = m_ContextDevice->IsStoreOpNoneEnabled();
		if (m_RayTracing)
		{
			VkPhysicalDeviceAccelerationStructurePropertiesKHR structureProperties = {};
			structureProperties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
			VkPhysicalDeviceProperties2 properties2 = {};
			properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
			properties2.pNext = &structureProperties;
			vkGetPhysicalDeviceProperties2(m_PhysicalDevice, &properties2);
			m_ScratchAlignment = std::max<uint64_t>(structureProperties.minAccelerationStructureScratchOffsetAlignment, 1);
			if (!LoadAccelStructFunctions(m_Device))
			{
				Log::GetLogger()->error("RHI Vulkan: the device has the ray tracing extensions but not their functions. Ray tracing stays off.");
				m_RayTracing = false;
			}
		}
		// (A compaction asks for a structure's size with a query the CPU resets)
		m_Compactions.Init(m_Device, m_RayTracing && m_ContextDevice->IsHostQueryResetEnabled());

		m_RenderPasses.Init(m_Device);

		VkDescriptorSetLayoutCreateInfo emptyLayout = {};
		emptyLayout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		vkCreateDescriptorSetLayout(m_Device, &emptyLayout, nullptr, &m_EmptySetLayout);

		// The command lists' command buffers, each freed once the GPU has run it
		VkCommandPoolCreateInfo poolInfo = {};
		poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		poolInfo.queueFamilyIndex = (uint32_t)m_ContextDevice->GetPhysicalDevice()->GetQueueFamilyIndices().Graphics;
		poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
		vkCreateCommandPool(m_Device, &poolInfo, nullptr, &m_CommandPool);

		// The submissions' numbers: each signals its number when the GPU has finished it
		if (m_ContextDevice->IsTimelineSemaphoreEnabled())
		{
			VkSemaphoreTypeCreateInfo typeInfo = {};
			typeInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
			typeInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
			typeInfo.initialValue = 0;
			VkSemaphoreCreateInfo semaphoreInfo = {};
			semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
			semaphoreInfo.pNext = &typeInfo;
			vkCreateSemaphore(m_Device, &semaphoreInfo, nullptr, &m_Timeline);
			SetObjectName(m_Device, VK_OBJECT_TYPE_SEMAPHORE, (uint64_t)m_Timeline, "RHI submissions");
		}
		else
		{
			Log::GetLogger()->warn("RHI Vulkan: no timeline semaphores (a Vulkan 1.2 device has them): every submission is waited for");
		}

		Log::GetLogger()->info("RHI: Vulkan device on {0} (driver {1}), ray tracing {2}", m_DeviceInfo.Name, m_DeviceInfo.Driver, m_RayTracing ? "on" : "off");
	}

	VulkanDevice::~VulkanDevice()
	{
		WaitForIdle();
		m_Compactions.Clear();
		m_Swapchain = nullptr; // (its back buffers released: freed below)
		// Freeing a resource may release others (a binding set's textures): until none is left
		for (;;)
		{
			std::vector<Released> released;
			{
				std::lock_guard<std::mutex> lock(m_ReleasedMutex);
				released.swap(m_Released);
			}
			if (released.empty())
			{
				break;
			}
			for (const Released& r : released)
			{
				Free(r.Object);
			}
		}
		m_RenderPasses.Destroy();
		vkDestroyDescriptorSetLayout(m_Device, m_EmptySetLayout, nullptr);
		vkDestroyCommandPool(m_Device, m_CommandPool, nullptr);
		if (m_Timeline)
		{
			vkDestroySemaphore(m_Device, m_Timeline, nullptr);
		}
		s_Device = nullptr;
		s_ContextDevice = nullptr;
	}

	static_assert(MaxFramesInFlight == ::VulkanFrameSync::MaxFramesInFlight, "the RHI's frames in flight are the frame sync's");

	uint32_t VulkanDevice::GetGraphicsQueueFamily() const
	{
		return (uint32_t)m_ContextDevice->GetPhysicalDevice()->GetQueueFamilyIndices().Graphics;
	}

	bool VulkanDevice::QueryFeatureSupport(Feature feature) const
	{
		switch (feature)
		{
		case Feature::RayQuery:
		case Feature::RayTracingAccelStruct:
		case Feature::BindlessResources:     // (the engine enables descriptor indexing with ray tracing: VulkanDevice)
		case Feature::BufferDeviceAddress:
			return m_RayTracing;
		case Feature::TimerQueries: return m_TimerQueries;
		case Feature::TextureCompressionBC: return m_CompressionBC;
		case Feature::DepthClamp: return m_DepthClamp;
		case Feature::WireframeFill: return m_Wireframe;
		case Feature::WideLines: return m_WideLines;
		case Feature::DrawConstants: return true;
		case Feature::MultiDrawIndirect: return m_MultiDrawIndirect;
		case Feature::TextureCubeArray: return m_CubeArrays;
		case Feature::PipelineStatistics: return m_PipelineStatistics;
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
		case ObjectType::VK_Instance: return NativeObject((void*)::VulkanContext::GetInstance());
		case ObjectType::VK_Queue: return NativeObject((void*)m_Queue);
		default: return NativeObject();
		}
	}

	// ---- Freeing: by frames (released resources, the frame's command lists) and by submissions (executed lists)

	void VulkanDevice::RunGarbageCollection()
	{
		if (!m_Swapchain)
		{
			// (no window: a frame is a garbage collection; with one, Present ends the frame)
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			m_SlotSubmissions[GetFrameIndex()] = m_LastSubmission;
			m_FrameNumber++;
		}
		RetireSubmissions();

		// What was released since the last collection gets the last submission so far: the frame that may have used it
		// (recorded before its release, raw Vulkan commands included) is submitted by now. Freed once the GPU is past it
		const uint64_t completed = GetCompletedSubmission();
		uint64_t last = 0;
		{
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			last = m_LastSubmission;
		}
		std::vector<Resource*> freed;
		{
			std::lock_guard<std::mutex> lock(m_ReleasedMutex);
			size_t kept = 0;
			for (Released& released : m_Released)
			{
				if (released.Submission == Unassigned)
				{
					released.Submission = last;
				}
				if (released.Submission <= completed)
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

	double VulkanDevice::WaitForFrameSlot()
	{
		// Mostly done already: with a window, the last frame's submission waited for the frame before it (Submit)
		const uint64_t submission = m_SlotSubmissions[GetFrameIndex()];
		if (GetCompletedSubmission() >= submission)
		{
			return 0.0;
		}
		const auto start = std::chrono::steady_clock::now();
		VkSemaphoreWaitInfo waitInfo = {};
		waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
		waitInfo.semaphoreCount = 1;
		waitInfo.pSemaphores = &m_Timeline;
		waitInfo.pValues = &submission;
		vkWaitSemaphores(m_Device, &waitInfo, UINT64_MAX);
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}

	void VulkanDevice::Release(Resource* resource)
	{
		std::lock_guard<std::mutex> lock(m_ReleasedMutex);
		m_Released.push_back({ resource, Unassigned });
	}

	void VulkanDevice::FreeHeld(HeldResources& held)
	{
		if (!held.CommandBuffers.empty())
		{
			std::lock_guard<std::mutex> lock(m_CommandPoolMutex);
			vkFreeCommandBuffers(m_Device, m_CommandPool, (uint32_t)held.CommandBuffers.size(), held.CommandBuffers.data());
		}
		for (const StagingBuffer& staging : held.Staging)
		{
			DestroyStaging(staging);
		}
		held = HeldResources(); // (the references go: a resource whose last one this was is released)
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

	// ---- Submissions

	VkCommandBuffer VulkanDevice::AllocateCommandBuffer()
	{
		VkCommandBufferAllocateInfo allocateInfo = {};
		allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocateInfo.commandPool = m_CommandPool;
		allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocateInfo.commandBufferCount = 1;
		VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
		{
			std::lock_guard<std::mutex> lock(m_CommandPoolMutex);
			vkAllocateCommandBuffers(m_Device, &allocateInfo, &commandBuffer);
		}
		VkCommandBufferBeginInfo beginInfo = {};
		beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		vkBeginCommandBuffer(commandBuffer, &beginInfo);
		return commandBuffer;
	}

	CommandListHandle VulkanDevice::CreateCommandList(const CommandListParameters& params)
	{
		return CommandListHandle(new VulkanCommandList(*this, params));
	}

	uint64_t VulkanDevice::ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue executionQueue)
	{
		(void)executionQueue; // one queue (the graphics queue) for now
		HeldResources all;
		for (size_t i = 0; i < numCommandLists; i++)
		{
			VulkanCommandList* list = static_cast<VulkanCommandList*>(commandLists[i]);
			HeldResources held = list->TakeRecording();
			all.CommandBuffers.insert(all.CommandBuffers.end(), held.CommandBuffers.begin(), held.CommandBuffers.end());
			all.Staging.insert(all.Staging.end(), held.Staging.begin(), held.Staging.end());
			std::move(held.References.begin(), held.References.end(), std::back_inserter(all.References));
		}
		return Submit(std::move(all));
	}

	uint64_t VulkanDevice::Submit(HeldResources held)
	{
		std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
		if (held.CommandBuffers.empty())
		{
			return m_LastSubmission; // (nothing for the GPU: what it used goes now; a frame in flight is kept by frames)
		}
		// The frame's submission (it uses the acquired back buffer): after the acquire. Frames in flight: the last frame done
		// and the writes kept for it made first (the CPU wrote them while that frame was on the GPU)
		const VkSemaphore acquire = m_Swapchain ? m_Swapchain->TakeAcquireWait(held) : VK_NULL_HANDLE;
		const VkPipelineStageFlags acquireStages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
		if (acquire)
		{
			CpuStats::Add(CpuStats::StageGpuWait, ::VulkanFrameSync::WaitForLastFrame(), CpuStats::ParentDraw);
			::VulkanFrameSync::FlushWrites();
		}
		const uint64_t number = ++m_LastSubmission;
		VkTimelineSemaphoreSubmitInfo timelineInfo = {};
		timelineInfo.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
		timelineInfo.signalSemaphoreValueCount = 1;
		timelineInfo.pSignalSemaphoreValues = &number;
		VkSubmitInfo submitInfo = {};
		submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submitInfo.commandBufferCount = (uint32_t)held.CommandBuffers.size();
		submitInfo.pCommandBuffers = held.CommandBuffers.data();
		if (acquire)
		{
			submitInfo.waitSemaphoreCount = 1;
			submitInfo.pWaitSemaphores = &acquire;
			submitInfo.pWaitDstStageMask = &acquireStages;
		}
		if (m_Timeline)
		{
			submitInfo.pNext = &timelineInfo;
			submitInfo.signalSemaphoreCount = 1;
			submitInfo.pSignalSemaphores = &m_Timeline;
		}
		// No CPU waiting: the GPU runs it after the work submitted before it; what it used is freed once it is done
		const VkResult result = vkQueueSubmit(m_Queue, 1, &submitInfo, VK_NULL_HANDLE);
		if (result != VK_SUCCESS)
		{
			Log::GetLogger()->error("RHI Vulkan: a submission failed: VkResult {0}", (int)result);
		}
		if (!m_Timeline)
		{
			vkQueueWaitIdle(m_Queue);
			FreeHeld(held);
			return number;
		}
		for (const StagingBuffer& staging : held.Staging)
		{
			m_PendingStagingBytes += staging.ByteSize;
		}
		m_Submissions.push_back({ number, std::move(held) });
		RetireSubmissions();
		while (m_PendingStagingBytes > MaxPendingStagingBytes && !m_Submissions.empty())
		{
			RetireSubmissions(true);
		}
		return number;
	}

	uint64_t VulkanDevice::GetCompletedSubmission() const
	{
		if (!m_Timeline)
		{
			return m_LastSubmission;
		}
		uint64_t value = 0;
		vkGetSemaphoreCounterValue(m_Device, m_Timeline, &value);
		return value;
	}

	void VulkanDevice::RetireSubmissions(bool waitForOldest)
	{
		std::vector<Submission> done;
		{
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			if (waitForOldest && !m_Submissions.empty() && m_Timeline)
			{
				const uint64_t oldest = m_Submissions.front().Number;
				VkSemaphoreWaitInfo waitInfo = {};
				waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
				waitInfo.semaphoreCount = 1;
				waitInfo.pSemaphores = &m_Timeline;
				waitInfo.pValues = &oldest;
				vkWaitSemaphores(m_Device, &waitInfo, UINT64_MAX);
			}
			const uint64_t completed = GetCompletedSubmission();
			while (!m_Submissions.empty() && m_Submissions.front().Number <= completed)
			{
				for (const StagingBuffer& staging : m_Submissions.front().Held.Staging)
				{
					m_PendingStagingBytes -= std::min(m_PendingStagingBytes, staging.ByteSize);
				}
				done.push_back(std::move(m_Submissions.front()));
				m_Submissions.pop_front();
			}
		}
		for (Submission& submission : done)
		{
			FreeHeld(submission.Held);
		}
	}

	void VulkanDevice::WaitForIdle()
	{
		vkDeviceWaitIdle(m_Device);
		RetireSubmissions();
	}

	uint32_t VulkanDevice::GetQueueFamily() const
	{
		return (uint32_t)m_ContextDevice->GetPhysicalDevice()->GetQueueFamilyIndices().Graphics;
	}

	void VulkanDevice::SubmitFrameEnd(VkSemaphore signal)
	{
		uint64_t number = 0;
		{
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			number = ++m_LastSubmission;
			VkSemaphore semaphores[2] = { signal, m_Timeline };
			const uint64_t values[2] = { 0, number };
			VkTimelineSemaphoreSubmitInfo timelineInfo = {};
			timelineInfo.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
			timelineInfo.signalSemaphoreValueCount = m_Timeline ? 2 : 1;
			timelineInfo.pSignalSemaphoreValues = values;
			VkSubmitInfo submitInfo = {};
			submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
			submitInfo.pNext = m_Timeline ? &timelineInfo : nullptr;
			submitInfo.signalSemaphoreCount = m_Timeline ? 2 : 1;
			submitInfo.pSignalSemaphores = semaphores;
			const VkResult result = vkQueueSubmit(m_Queue, 1, &submitInfo, VK_NULL_HANDLE);
			if (result != VK_SUCCESS)
			{
				Log::GetLogger()->error("RHI Vulkan: the frame's end not submitted: VkResult {0}", (int)result);
			}
		}
		// The frame in flight: the next one's submission waits for it (VulkanFrameSync: the writes kept for the next)
		if (m_Timeline)
		{
			::VulkanFrameSync::SetInFlight(m_Timeline, number);
		}
		else
		{
			vkQueueWaitIdle(m_Queue);
		}
		::VulkanFrameSync::CountFrame();
		m_SlotSubmissions[GetFrameIndex()] = number;
		m_FrameNumber++;
		// One frame in flight: the CPU waits for each frame before the next (--frames-in-flight 1)
		if (GetFramesInFlight() == 1)
		{
			::VulkanFrameSync::WaitForLastFrame();
		}
	}

	bool VulkanDevice::CreateSwapchain(void* window, const SwapchainDesc& desc)
	{
		::VulkanFrameSync::SetDevice(m_Device);
		RefCountPtr<VulkanSwapchain> swapchain(new VulkanSwapchain(*this, (GLFWwindow*)window, desc));
		if (!swapchain->Create())
		{
			return false;
		}
		m_Swapchain = swapchain;
		return true;
	}

	// ---- Resources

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

	StagingTextureHandle VulkanDevice::CreateStagingTexture(const TextureDesc& desc, CpuAccess cpuAccess)
	{
		if (desc.Width == 0 || desc.Height == 0 || desc.MipLevels == 0 || desc.ArraySize == 0 || cpuAccess == CpuAccess::None)
		{
			Log::GetLogger()->error("RHI Vulkan: staging texture '{0}' of {1} x {2}, {3} mips, {4} slices, no CPU access", desc.DebugName, desc.Width,
				desc.Height, desc.MipLevels, desc.ArraySize);
			return nullptr;
		}
		VulkanStagingTexture* texture = new VulkanStagingTexture(desc);
		StagingTextureHandle handle(texture);
		return texture->Create(*this, cpuAccess) ? handle : nullptr;
	}

	void* VulkanDevice::MapStagingTexture(StagingTexture* texture, const TextureRegion& region, CpuAccess cpuAccess, size_t* outRowPitch)
	{
		VulkanStagingTexture* staging = static_cast<VulkanStagingTexture*>(texture);
		uint64_t offset = 0;
		size_t rowPitch = 0, slicePitch = 0;
		if (!staging || !staging->Locate(region, offset, rowPitch, slicePitch))
		{
			Log::GetLogger()->error("RHI Vulkan: MapStagingTexture outside staging texture '{0}'", staging ? staging->GetDesc().DebugName : "");
			return nullptr;
		}
		uint8_t* mapped = (uint8_t*)MapBuffer(staging->GetBuffer(), cpuAccess);
		if (outRowPitch)
		{
			*outRowPitch = rowPitch;
		}
		return mapped ? mapped + offset : nullptr;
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

	ShaderHandle VulkanDevice::CreateShader(const ShaderDesc& desc, const void* binary, size_t binarySize)
	{
		VulkanShader* shader = new VulkanShader(desc);
		ShaderHandle handle(shader);
		return shader->Create(m_Device, binary, binarySize) ? handle : nullptr;
	}

	VertexInputLayoutHandle VulkanDevice::CreateVertexInputLayout(const VertexAttributeDesc* attributes, uint32_t attributeCount, Shader*)
	{
		return VertexInputLayoutHandle(new VulkanVertexInputLayout(attributes, attributeCount));
	}

	// ---- Queries

	EventQueryHandle VulkanDevice::CreateEventQuery()
	{
		return EventQueryHandle(new VulkanEventQuery());
	}

	void VulkanDevice::SetEventQuery(EventQuery* query, CommandQueue)
	{
		if (query)
		{
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			static_cast<VulkanEventQuery*>(query)->Submission = m_LastSubmission;
		}
	}

	bool VulkanDevice::PollEventQuery(EventQuery* query)
	{
		return !query || GetCompletedSubmission() >= static_cast<VulkanEventQuery*>(query)->Submission;
	}

	void VulkanDevice::WaitEventQuery(EventQuery* query)
	{
		if (!query || !m_Timeline)
		{
			return;
		}
		const uint64_t value = static_cast<VulkanEventQuery*>(query)->Submission;
		VkSemaphoreWaitInfo waitInfo = {};
		waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
		waitInfo.semaphoreCount = 1;
		waitInfo.pSemaphores = &m_Timeline;
		waitInfo.pValues = &value;
		vkWaitSemaphores(m_Device, &waitInfo, UINT64_MAX);
	}

	void VulkanDevice::ResetEventQuery(EventQuery* query)
	{
		if (query)
		{
			static_cast<VulkanEventQuery*>(query)->Submission = 0;
		}
	}

	TimerQueryHandle VulkanDevice::CreateTimerQuery()
	{
		if (!m_TimerQueries)
		{
			Log::GetLogger()->error("RHI Vulkan: timer queries aren't supported (Feature::TimerQueries)");
			return nullptr;
		}
		VulkanTimerQuery* query = new VulkanTimerQuery();
		TimerQueryHandle handle(query);
		return query->Create(m_Device) ? handle : nullptr;
	}

	bool VulkanDevice::PollTimerQuery(TimerQuery* query)
	{
		VulkanTimerQuery* timer = static_cast<VulkanTimerQuery*>(query);
		if (!timer || !timer->Ended)
		{
			return false;
		}
		if (timer->Resolved)
		{
			return true;
		}
		uint64_t timestamps[2] = {};
		if (vkGetQueryPoolResults(m_Device, timer->GetPool(), 0, 2, sizeof(timestamps), timestamps, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
		{
			return false; // (VK_NOT_READY: the GPU hasn't got there)
		}
		timestamps[0] &= m_TimestampMask;
		timestamps[1] &= m_TimestampMask;
		timer->Seconds = timestamps[1] > timestamps[0] ? (float)((double)(timestamps[1] - timestamps[0]) * m_TimestampPeriod * 1.0e-9) : 0.0f;
		timer->Resolved = true;
		return true;
	}

	float VulkanDevice::GetTimerQueryTime(TimerQuery* query)
	{
		return PollTimerQuery(query) ? static_cast<VulkanTimerQuery*>(query)->Seconds : 0.0f;
	}

	void VulkanDevice::ResetTimerQuery(TimerQuery* query)
	{
		if (query)
		{
			static_cast<VulkanTimerQuery*>(query)->Reset();
		}
	}

	PipelineStatisticsQueryHandle VulkanDevice::CreatePipelineStatisticsQuery()
	{
		if (!m_PipelineStatistics)
		{
			Log::GetLogger()->error("RHI Vulkan: pipeline statistics aren't supported (Feature::PipelineStatistics)");
			return nullptr;
		}
		VulkanPipelineStatisticsQuery* query = new VulkanPipelineStatisticsQuery();
		PipelineStatisticsQueryHandle handle(query);
		return query->Create(m_Device) ? handle : nullptr;
	}

	bool VulkanDevice::PollPipelineStatisticsQuery(PipelineStatisticsQuery* query, PipelineStatistics& statistics)
	{
		VulkanPipelineStatisticsQuery* stats = static_cast<VulkanPipelineStatisticsQuery*>(query);
		if (!stats || !stats->Ended)
		{
			return false;
		}
		if (!stats->Resolved)
		{
			static_assert(sizeof(PipelineStatistics) == 6 * sizeof(uint64_t), "PipelineStatistics: the six counts, as Vulkan writes them");
			if (vkGetQueryPoolResults(m_Device, stats->GetPool(), 0, 1, sizeof(PipelineStatistics), &stats->Statistics, sizeof(PipelineStatistics),
				VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
			{
				return false; // (VK_NOT_READY)
			}
			stats->Resolved = true;
		}
		statistics = stats->Statistics;
		return true;
	}

	void VulkanDevice::ResetPipelineStatisticsQuery(PipelineStatisticsQuery* query)
	{
		if (query)
		{
			static_cast<VulkanPipelineStatisticsQuery*>(query)->Reset();
		}
	}

	// ---- Pipelines and binding

	GraphicsPipelineHandle VulkanDevice::CreateGraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& framebufferInfo)
	{
		const RasterState& raster = desc.RenderState.RasterState;
		if ((!raster.DepthClipEnable && !m_DepthClamp) || (raster.FillMode == RasterFillMode::Wireframe && !m_Wireframe))
		{
			Log::GetLogger()->error("RHI Vulkan: a graphics pipeline with depth clamping or wireframe the device doesn't have (Feature::DepthClamp, WireframeFill)");
			return nullptr;
		}
		VulkanGraphicsPipeline* pipeline = new VulkanGraphicsPipeline(desc, framebufferInfo);
		GraphicsPipelineHandle handle(pipeline);
		return pipeline->Create(m_Device, m_RenderPasses.GetCompatibleRenderPass(framebufferInfo), m_EmptySetLayout) ? handle : nullptr;
	}

	ComputePipelineHandle VulkanDevice::CreateComputePipeline(const ComputePipelineDesc& desc)
	{
		VulkanComputePipeline* pipeline = new VulkanComputePipeline(desc);
		ComputePipelineHandle handle(pipeline);
		return pipeline->Create(m_Device, m_EmptySetLayout) ? handle : nullptr;
	}

	BindingLayoutHandle VulkanDevice::CreateBindingLayout(const BindingLayoutDesc& desc)
	{
		VulkanBindingLayout* layout = new VulkanBindingLayout(desc);
		BindingLayoutHandle handle(layout);
		return layout->Create(m_Device, m_RayTracing) ? handle : nullptr;
	}

	BindingSetHandle VulkanDevice::CreateBindingSet(const BindingSetDesc& desc, BindingLayout* layout)
	{
		VulkanBindingSet* set = new VulkanBindingSet(desc, layout);
		BindingSetHandle handle(set);
		return set->Create(m_Device) ? handle : nullptr;
	}

	BindingLayoutHandle VulkanDevice::CreateBindlessLayout(const BindlessLayoutDesc& desc)
	{
		if (!QueryFeatureSupport(Feature::BindlessResources))
		{
			Log::GetLogger()->error("RHI Vulkan: a bindless layout without Feature::BindlessResources");
			return nullptr;
		}
		VulkanBindingLayout* layout = new VulkanBindingLayout(desc);
		BindingLayoutHandle handle(layout);
		return layout->Create(m_Device, m_RayTracing) ? handle : nullptr;
	}

	BindlessTableHandle VulkanDevice::CreateBindlessTable(BindingLayout* layout)
	{
		VulkanBindlessTable* table = new VulkanBindlessTable(layout);
		BindlessTableHandle handle(table);
		return table->Create(m_Device) ? handle : nullptr;
	}

	void VulkanDevice::ResizeBindlessTable(BindlessTable* table, uint32_t newSize, bool)
	{
		if (table && newSize > table->GetCapacity())
		{
			Log::GetLogger()->error("RHI Vulkan: a bindless table of {0} resized to {1}: its layout's MaxCapacity is its size", table->GetCapacity(), newSize);
		}
	}

	bool VulkanDevice::WriteBindlessTable(BindlessTable* table, const BindingSetItem& item)
	{
		return table && static_cast<VulkanBindlessTable*>(table)->Write(item);
	}

	rt::AccelStructHandle VulkanDevice::CreateAccelStruct(const rt::AccelStructDesc& desc)
	{
		if (!m_RayTracing)
		{
			Log::GetLogger()->error("RHI Vulkan: acceleration structure '{0}' without Feature::RayTracingAccelStruct", desc.DebugName);
			return nullptr;
		}
		VulkanAccelStruct* as = new VulkanAccelStruct(desc);
		rt::AccelStructHandle handle(as);
		return as->Create(m_Device) ? handle : nullptr;
	}

	VkRenderPass GetCompatibleRenderPass(const FramebufferInfo& info)
	{
		return s_Device ? s_Device->GetRenderPasses().GetCompatibleRenderPass(info) : VK_NULL_HANDLE;
	}

	// ---- Making the device

	Device* CreateDevice(const DeviceDesc& desc)
	{
		if (!s_ContextDevice || !::VulkanContext::GetInstance())
		{
			Log::GetLogger()->error("RHI Vulkan: no Vulkan device (the window's context makes it first: UseContextDevice)");
			return nullptr;
		}
		// (RHI::DestroyDevice deletes it: its destructor frees what was released, and s_Device goes, so resources released
		// later are left to the process's end)
		VulkanDevice* device = new VulkanDevice(desc, s_ContextDevice);
		s_Device = device;
		if (desc.WindowHandle && !device->CreateSwapchain(desc.WindowHandle, desc.Swapchain))
		{
			Log::GetLogger()->error("RHI Vulkan: no swapchain for the window (the window shows nothing)");
		}
		return device;
	}
}
