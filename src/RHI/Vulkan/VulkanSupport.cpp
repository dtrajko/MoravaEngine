#include "VulkanSupport.h"
#include "VulkanTarget.h"

#include "Core/Log.h"
#include "Platform/Vulkan/VulkanDevice.h"
#include "RHI/GpuFeatures.h"
#include "RHI/GpuSpeed.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include <algorithm>
#include <cstring>

#if defined(_WIN32)
#include <windows.h>
#endif


namespace VulkanSupport
{
	static bool s_PretendMissing = false;

	void PretendMissing() { s_PretendMissing = true; }

	static const char* const NoDriver = "This computer has no graphics card with a Vulkan driver, which is needed to draw.";

	static std::string GetVersionName(uint32_t version)
	{
		return "Vulkan " + std::to_string(VK_API_VERSION_MAJOR(version)) + "." + std::to_string(VK_API_VERSION_MINOR(version));
	}

	RHI::Limits GetLimits(VkPhysicalDevice device)
	{
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(device, &properties);
		const VkPhysicalDeviceLimits& limits = properties.limits;
		RHI::Limits result;
		result.MaxTextureDimension2D = limits.maxImageDimension2D;
		result.MaxTextureArrayLayers = limits.maxImageArrayLayers;
		result.MaxBindingLayouts = std::min(limits.maxBoundDescriptorSets, 8u);
		result.MaxSampledTexturesPerStage = limits.maxPerStageDescriptorSampledImages;
		result.MaxSamplersPerStage = limits.maxPerStageDescriptorSamplers;
		result.MaxStorageBuffersPerStage = limits.maxPerStageDescriptorStorageBuffers;
		result.MaxStorageTexturesPerStage = limits.maxPerStageDescriptorStorageImages;
		result.MaxConstantBuffersPerStage = limits.maxPerStageDescriptorUniformBuffers;
		result.MaxConstantBufferBindingSize = limits.maxUniformBufferRange;
		result.MaxStorageBufferBindingSize = limits.maxStorageBufferRange;
		result.ConstantBufferOffsetAlignment = (uint32_t)limits.minUniformBufferOffsetAlignment;
		result.StorageBufferOffsetAlignment = (uint32_t)limits.minStorageBufferOffsetAlignment;
		result.MaxRenderTargets = limits.maxColorAttachments;
		result.MaxComputeThreadGroupSizeX = limits.maxComputeWorkGroupSize[0];
		result.MaxComputeThreadGroupSizeY = limits.maxComputeWorkGroupSize[1];
		result.MaxComputeThreadGroupSizeZ = limits.maxComputeWorkGroupSize[2];
		result.MaxComputeThreadsPerGroup = limits.maxComputeWorkGroupInvocations;
		result.MaxComputeSharedMemorySize = limits.maxComputeSharedMemorySize;
		return result;
	}

	RHI::FormatSupport GetFormatSupport(VkPhysicalDevice device, RHI::Format format)
	{
		const VkFormat vkFormat = RHI::Vulkan::ConvertFormat(format);
		if (vkFormat == VK_FORMAT_UNDEFINED)
		{
			return RHI::FormatSupport::None;
		}
		VkFormatProperties properties = {};
		vkGetPhysicalDeviceFormatProperties(device, vkFormat, &properties);
		const VkFormatFeatureFlags optimal = properties.optimalTilingFeatures;
		const VkFormatFeatureFlags buffer = properties.bufferFeatures;
		RHI::FormatSupport support = RHI::FormatSupport::None;
		if (buffer & (VK_FORMAT_FEATURE_UNIFORM_TEXEL_BUFFER_BIT | VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT)) support |= RHI::FormatSupport::Buffer;
		if (format == RHI::Format::R16_UINT || format == RHI::Format::R32_UINT) support |= RHI::FormatSupport::IndexBuffer;
		if (buffer & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) support |= RHI::FormatSupport::VertexBuffer;
		if (optimal) support |= RHI::FormatSupport::Texture;
		if (optimal & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) support |= RHI::FormatSupport::DepthStencil;
		if (optimal & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) support |= RHI::FormatSupport::RenderTarget;
		if (optimal & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT) support |= RHI::FormatSupport::Blendable;
		if (optimal & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) support |= RHI::FormatSupport::ShaderLoad;
		if (optimal & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) support |= RHI::FormatSupport::ShaderSample;
		if (optimal & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) support |= RHI::FormatSupport::ShaderStorageLoad | RHI::FormatSupport::ShaderStorageStore;
		if (optimal & VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT) support |= RHI::FormatSupport::ShaderAtomic;
		return support;
	}

	bool HasFloat32Filter(VkPhysicalDevice device)
	{
		const RHI::FormatSupport needed = RHI::FormatSupport::ShaderSample | RHI::FormatSupport::Blendable;
		return (GetFormatSupport(device, RHI::Format::RGBA32_FLOAT) & needed) == needed;
	}

	// What the renderer can't run without is in Missing
	static RHI::GpuDescription Describe(VkPhysicalDevice device)
	{
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(device, &properties);
		RHI::GpuDescription gpu;
		gpu.Name = properties.deviceName;
		gpu.API = GetVersionName(properties.apiVersion);
		gpu.Driver = std::to_string(properties.driverVersion);
		switch (properties.deviceType)
		{
		case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: gpu.Kind = RHI::GpuKind::Discrete; break;
		case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: gpu.Kind = RHI::GpuKind::Integrated; break;
		case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: gpu.Kind = RHI::GpuKind::Virtual; break;
		case VK_PHYSICAL_DEVICE_TYPE_CPU: gpu.Kind = RHI::GpuKind::Software; break;
		default: break;
		}

		VkPhysicalDeviceMemoryProperties memory;
		vkGetPhysicalDeviceMemoryProperties(device, &memory);
		for (uint32_t i = 0; i < memory.memoryHeapCount; i++)
		{
			if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
			{
				gpu.Memory = std::max<uint64_t>(gpu.Memory, memory.memoryHeaps[i].size); // (the largest: some drivers list a small window into it too)
			}
		}

		uint32_t count = 0;
		vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
		std::vector<VkExtensionProperties> extensions(count);
		vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
		const auto has = [&](const char* name)
		{
			return std::any_of(extensions.begin(), extensions.end(), [&](const VkExtensionProperties& extension) { return strcmp(extension.extensionName, name) == 0; });
		};
		gpu.RayTracing = VulkanPhysicalDevice::HasRayTracing(device);

		if (properties.apiVersion < MoravaVulkanVersion)
		{
			gpu.Missing.push_back("it has " + gpu.API + ", and " + MoravaVulkanVersionName() + " is needed");
		}
		else
		{
			VkPhysicalDeviceDriverProperties driver = {};
			driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
			VkPhysicalDeviceProperties2 properties2 = {};
			properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
			properties2.pNext = &driver;
			vkGetPhysicalDeviceProperties2(device, &properties2);
			gpu.Layered = driver.driverID == VK_DRIVER_ID_MESA_DOZEN; // Vulkan on Direct3D 12 (Windows' compatibility pack, WSL)
		}
		VkPhysicalDeviceFeatures features;
		vkGetPhysicalDeviceFeatures(device, &features);
		RHI::GpuAbilities abilities;
		abilities.HasFeature = [&](RHI::Feature feature)
		{
			// (Of those the normal level needs only: GetFeatureTable)
			return feature == RHI::Feature::TextureCubeArray && features.imageCubeArray == VK_TRUE;
		};
		abilities.Limits = GetLimits(device);
		abilities.GetFormatSupport = [&](RHI::Format format) { return GetFormatSupport(device, format); };
		gpu.OnlyBasic = RHI::FindMissing(abilities, RHI::RendererLevel::Normal);
		const std::vector<std::string> missing = RHI::FindMissing(abilities, RHI::RendererLevel::Basic);
		gpu.Missing.insert(gpu.Missing.end(), missing.begin(), missing.end());
		if (!features.shaderStorageImageExtendedFormats)
		{
			gpu.Missing.push_back("its shaders can't write images of one or two channels (shaderStorageImageExtendedFormats)");
		}
		if (!has(VK_KHR_SWAPCHAIN_EXTENSION_NAME))
		{
			gpu.Missing.push_back("it can't show Vulkan's pictures on the screen (no swapchain)");
		}
		return gpu;
	}

	static std::vector<RHI::GpuDescription> DescribeAll(const std::vector<VkPhysicalDevice>& devices)
	{
		std::vector<RHI::GpuDescription> gpus;
		for (VkPhysicalDevice device : devices)
		{
			gpus.push_back(Describe(device));
		}
		RHI::AddGpuSpeeds(gpus);
		return gpus;
	}

	VkPhysicalDevice ChooseDevice(const std::vector<VkPhysicalDevice>& devices)
	{
		const std::vector<RHI::GpuDescription> gpus = DescribeAll(devices);
		const RHI::GpuChoice choice = RHI::ChooseGpu(gpus, RHI::GetAskedGpu());
		RHI::SetGpus(gpus, choice);
		return choice.Index >= 0 ? devices[choice.Index] : nullptr;
	}

	std::vector<RHI::GpuDescription> FindGpus(std::string& reason)
	{
		const std::vector<RHI::GpuDescription> gpus = ListGpus(reason);
		if (!gpus.empty() && RHI::ChooseGpu(gpus, std::string()).Index < 0)
		{
			// Every GPU: the player may know of one of them only
			reason = "No graphics card of this computer can do what is needed:";
			for (const RHI::GpuDescription& gpu : gpus)
			{
				reason += "\n" + gpu.Name + ": " + gpu.Missing[0] + ".";
			}
		}
		return gpus;
	}

	std::vector<RHI::GpuDescription> ListGpus(std::string& reason)
	{
		if (s_PretendMissing)
		{
			reason = "This computer has no Vulkan, which is needed to draw (--no-vulkan).";
			return {};
		}
#if defined(_WIN32)
		// The player delay-loads this library, so that it gets as far as here without it: Windows would stop it with a dialog
		// about a missing DLL. It stays loaded, for the calls that follow
		// (a damaged file would bring up Windows' own dialog, without this error mode)
		const UINT errorMode = SetErrorMode(SEM_FAILCRITICALERRORS);
		const HMODULE loader = LoadLibraryW(L"vulkan-1.dll");
		SetErrorMode(errorMode);
		if (!loader)
		{
			reason = "This computer has no Vulkan, which is needed to draw.";
			return {};
		}
#endif
		// MoltenVK is a "portability" implementation: the loader shows it only to an instance that asks for those
		uint32_t extensionCount = 0;
		vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr);
		std::vector<VkExtensionProperties> extensions(extensionCount);
		vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, extensions.data());
		bool portability = false;
		for (const VkExtensionProperties& extension : extensions)
		{
			portability = portability || strcmp(extension.extensionName, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) == 0;
		}
		const char* portabilityExtension = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;

		VkApplicationInfo application = {};
		application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		application.apiVersion = MoravaVulkanVersion;
		VkInstanceCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		info.pApplicationInfo = &application;
		info.flags = portability ? VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR : 0;
		info.enabledExtensionCount = portability ? 1 : 0;
		info.ppEnabledExtensionNames = portability ? &portabilityExtension : nullptr;

		VkInstance instance = VK_NULL_HANDLE;
		const VkResult result = vkCreateInstance(&info, nullptr, &instance);
		if (result == VK_ERROR_INCOMPATIBLE_DRIVER)
		{
			reason = NoDriver; // what the loader says when it has found no driver
			return {};
		}
		if (result != VK_SUCCESS)
		{
			Log::GetLogger()->error("Vulkan: vkCreateInstance returned {0}", (int)result);
			reason = "Vulkan could not be started on this computer.";
			return {};
		}

		uint32_t count = 0;
		vkEnumeratePhysicalDevices(instance, &count, nullptr);
		std::vector<VkPhysicalDevice> devices(count);
		vkEnumeratePhysicalDevices(instance, &count, devices.data());
		devices.resize(count);
		if (devices.empty())
		{
			reason = NoDriver;
		}
		const std::vector<RHI::GpuDescription> gpus = DescribeAll(devices);
		vkDestroyInstance(instance, nullptr);
		return gpus;
	}
}
