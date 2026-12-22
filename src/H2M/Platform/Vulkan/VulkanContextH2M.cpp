/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "VulkanContextH2M.h"
#include "RHI/RHIDevice.h"
#include "Core/Application.h"
#include "Project/Project.h"
#include "RHI/Vulkan/VulkanTarget.h"

#include "VulkanH2M.h"

#include <GLFW/glfw3.h>


namespace H2M
{

	static bool s_Validation = true;

	static VKAPI_ATTR VkBool32 VKAPI_CALL VulkanDebugReportCallback(VkDebugReportFlagsEXT flags, VkDebugReportObjectTypeEXT objectType, uint64_t object, size_t location, int32_t messageCode, const char* pLayerPrefix, const char* pMessage, void* pUserData)
	{
		(void)flags; (void)object; (void)location; (void)messageCode; (void)pUserData; (void)pLayerPrefix; // Unused arguments
		MORAVA_CORE_WARN("VulkanDebugCallback:\n  Object Type: {0}\n  Message: {1}", static_cast<int>(objectType), pMessage);
		return VK_FALSE;
	}

	VulkanContextH2M::VulkanContextH2M(Window* window)
		: m_Window(window)
	{
	}

	VulkanContextH2M::~VulkanContextH2M()
	{
		// The RHI's device first: every RHI resource released so far is freed (the GPU waited for); one released after it is
		// left to the process's end
		RHI::DestroyDevice(RHI::GetDevice());
		m_Device->Destroy();

		vkDestroyInstance(s_VulkanInstance, nullptr);
		s_VulkanInstance = nullptr;
	}

	void VulkanContextH2M::Init()
	{
		MORAVA_CORE_INFO("VulkanContextH2M::Init");

		MORAVA_CORE_ASSERT(glfwVulkanSupported(), "GLFW must support Vulkan!");

		/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Application Info
		/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		VkApplicationInfo appInfo = {};
		appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		appInfo.pApplicationName = "Hazel";
		appInfo.pEngineName = "Hazel";
		appInfo.apiVersion = MoravaVulkanVersion;

		/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Extensions and Validation
		/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// The surface extensions of this platform (Win32, X11, Wayland, Metal), as GLFW creates the surface
		uint32_t glfwExtensionCount = 0;
		// A shipped game doesn't validate: a customer's machine with the Vulkan SDK would load the layer otherwise
		const ApplicationCommandLine& commandLine = Application::Get()->GetCommandLine();
		if (Project::GetOpen() && Project::GetOpen()->Shipped && !commandLine.Validation)
		{
			s_Validation = false;
		}
		// --no-validation (or the editor's setting): frame rates as a built game's, the layer checks each draw (~5 us)
		if (commandLine.NoValidation && !commandLine.Validation)
		{
			s_Validation = false;
			MORAVA_CORE_INFO("Vulkan validation off (--no-validation or the editor's View > Vulkan Validation)");
		}

		const char** glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);
		std::vector<const char*> instanceExtensions(glfwExtensions, glfwExtensions + glfwExtensionCount);
		if (s_Validation)
		{
			instanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
			instanceExtensions.push_back(VK_EXT_DEBUG_REPORT_EXTENSION_NAME);
			instanceExtensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
		}

		// --validation-sync: also what the layer finds about barriers (a pass that reads what another still writes), the buffers
		// and images shaders reach through their sets included; off by default, it is slow
#ifdef VK_EXT_layer_settings
		const VkBool32 settingOn = VK_TRUE;
		const VkLayerSettingEXT layerSettings[] = {
			{ "VK_LAYER_KHRONOS_validation", "validate_sync", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &settingOn },
			{ "VK_LAYER_KHRONOS_validation", "syncval_shader_accesses_heuristic", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &settingOn },
		};
		VkLayerSettingsCreateInfoEXT layerSettingsInfo = {};
		layerSettingsInfo.sType = VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT;
		layerSettingsInfo.settingCount = 2;
		layerSettingsInfo.pSettings = layerSettings;
#endif

		// Portability drivers (MoltenVK on macOS: Vulkan on Metal, not fully conformant) are listed by the loader only when the
		// instance asks for them with this extension and flag; elsewhere the loader doesn't have the extension
		uint32_t availableExtensionCount = 0;
		vkEnumerateInstanceExtensionProperties(nullptr, &availableExtensionCount, nullptr);
		std::vector<VkExtensionProperties> availableExtensions(availableExtensionCount);
		vkEnumerateInstanceExtensionProperties(nullptr, &availableExtensionCount, availableExtensions.data());
		bool portabilityEnumeration = false;
		for (const VkExtensionProperties& extension : availableExtensions)
		{
			if (strcmp(extension.extensionName, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) == 0)
				portabilityEnumeration = true;
		}
		if (portabilityEnumeration)
			instanceExtensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);

		VkInstanceCreateInfo instanceCreateInfo = {};
		instanceCreateInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		instanceCreateInfo.pNext = nullptr;// &features;
		instanceCreateInfo.flags = portabilityEnumeration ? VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR : 0;
		instanceCreateInfo.pApplicationInfo = &appInfo;
		instanceCreateInfo.enabledExtensionCount = (uint32_t)instanceExtensions.size();
		instanceCreateInfo.ppEnabledExtensionNames = instanceExtensions.data();

		// Outside the if block: ppEnabledLayerNames keeps its address until vkCreateInstance (inside the block it pointed
		// to a variable already gone; MSVC and GCC left it intact, Apple Clang reused it: VK_ERROR_LAYER_NOT_PRESENT)
		const char* validationLayerName = "VK_LAYER_KHRONOS_validation"; // VK_LAYER_LUNARG_standard_validation

		// TODO: Extract all validation into separate class
		if (s_Validation)
		{
			// Check if this layer is available at instance level
			uint32_t instanceLayerCount;
			vkEnumerateInstanceLayerProperties(&instanceLayerCount, nullptr);
			std::vector<VkLayerProperties> instanceLayerProperties(instanceLayerCount);
			vkEnumerateInstanceLayerProperties(&instanceLayerCount, instanceLayerProperties.data());
			bool validationLayerPresent = false;
			MORAVA_CORE_TRACE("Vulkan Instance Layers:");
			for (const VkLayerProperties& layer : instanceLayerProperties)
			{
				MORAVA_CORE_TRACE("  {0}", layer.layerName);
				if (strcmp(layer.layerName, validationLayerName) == 0)
				{
					validationLayerPresent = true;
					break;
				}
			}
			if (validationLayerPresent)
			{
				instanceCreateInfo.ppEnabledLayerNames = &validationLayerName;
				instanceCreateInfo.enabledLayerCount = 1;
				if (commandLine.ValidationSync)
				{
#ifdef VK_EXT_layer_settings
					instanceExtensions.push_back(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME); // (the layer's own extension)
					instanceCreateInfo.enabledExtensionCount = (uint32_t)instanceExtensions.size();
					instanceCreateInfo.ppEnabledExtensionNames = instanceExtensions.data();
					instanceCreateInfo.pNext = &layerSettingsInfo;
					MORAVA_CORE_INFO("Vulkan synchronization validation on (--validation-sync)");
#else
					MORAVA_CORE_WARN("--validation-sync needs a newer Vulkan SDK (VK_EXT_layer_settings): only the usual validation");
#endif
				}
			}
			else
			{
				MORAVA_CORE_ERROR("Validation layer VK_LAYER_KHRONOS_validation not present, validation is disabled");
			}
		}

		/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Instance and Surface Creation
		/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		VK_CHECK_RESULT_H2M(vkCreateInstance(&instanceCreateInfo, nullptr, &s_VulkanInstance));

		if (s_Validation)
		{
			auto vkCreateDebugReportCallbackEXT = (PFN_vkCreateDebugReportCallbackEXT)vkGetInstanceProcAddr(s_VulkanInstance, "vkCreateDebugReportCallbackEXT");
			MORAVA_CORE_ASSERT(vkCreateDebugReportCallbackEXT != NULL, "");
			VkDebugReportCallbackCreateInfoEXT debug_report_ci = {};
			debug_report_ci.sType = VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT;
			debug_report_ci.flags = VK_DEBUG_REPORT_ERROR_BIT_EXT | VK_DEBUG_REPORT_WARNING_BIT_EXT | VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT;
			debug_report_ci.pfnCallback = VulkanDebugReportCallback;
			debug_report_ci.pUserData = NULL;
			VK_CHECK_RESULT_H2M(vkCreateDebugReportCallbackEXT(s_VulkanInstance, &debug_report_ci, nullptr, &m_DebugReportCallback));
		}

		m_PhysicalDevice = VulkanPhysicalDeviceH2M::Select();

		// Device creation fails on a feature the device doesn't have, so the optional ones are enabled only where supported:
		// MoltenVK (macOS) has no wideLines (line widths are clamped to lineWidthRange, 1..1 then) and no
		// pipelineStatisticsQuery (the profiler and the command buffers skip those queries)
		const VkPhysicalDeviceFeatures& supportedFeatures = m_PhysicalDevice->GetFeatures();
		VkPhysicalDeviceFeatures enabledFeatures;
		memset(&enabledFeatures, 0, sizeof(VkPhysicalDeviceFeatures));
		enabledFeatures.samplerAnisotropy = true;
		enabledFeatures.wideLines = supportedFeatures.wideLines;
		enabledFeatures.fillModeNonSolid = true;
		enabledFeatures.pipelineStatisticsQuery = supportedFeatures.pipelineStatisticsQuery;
		// Cube map arrays (samplerCubeArrayShadow): the point light shadow maps of EditorAppScene, when the GPU has them
		enabledFeatures.imageCubeArray = supportedFeatures.imageCubeArray;
		// Cooked textures (Assets/TextureCook); without it material maps load from their source files
		enabledFeatures.textureCompressionBC = supportedFeatures.textureCompressionBC;
		// The terrain whole under a map camera's cut (CameraComponent::CutTerrain); without it the terrain is cut as the rest
		enabledFeatures.depthClamp = supportedFeatures.depthClamp;
		MORAVA_CORE_INFO("Vulkan device features: wideLines {0}, pipelineStatisticsQuery {1}, imageCubeArray {2}",
			enabledFeatures.wideLines ? "enabled" : "not supported", enabledFeatures.pipelineStatisticsQuery ? "enabled" : "not supported",
			enabledFeatures.imageCubeArray ? "enabled" : "not supported");
		m_Device = Ref<VulkanDeviceH2M>::Create(m_PhysicalDevice, enabledFeatures);

		// Why is this here?
		m_Allocator = VulkanAllocatorH2M(m_Device, std::string("Default"));

		// InitPartTwoTemp();

		// Pipeline Cache
		VkPipelineCacheCreateInfo pipelineCacheCreateInfo = {};
		pipelineCacheCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
		VK_CHECK_RESULT_H2M(vkCreatePipelineCache(m_Device->GetVulkanDevice(), &pipelineCacheCreateInfo, nullptr, &m_PipelineCache));
	}

	void VulkanContextH2M::OnResize(uint32_t width, uint32_t height)
	{
		// The window resize event can arrive in the middle of a frame (the driver may dispatch window messages
		// during present), after an image was acquired from the current swapchain. Recreating the swapchain
		// then makes this frame submit to an image that was never acquired, so recreate it before the next acquire.
		m_ResizePending = true;
		m_PendingWidth = width;
		m_PendingHeight = height;
	}

	// The window's frame: the RHI swapchain's (docs/rendering/RHI_Plan.html, R2.3a)
	static RHI::Swapchain* GetSwapchain()
	{
		return RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr;
	}

	void VulkanContextH2M::BeginFrame()
	{
		RHI::Swapchain* swapchain = GetSwapchain();
		if (!swapchain)
		{
			return;
		}
		if (m_ResizePending)
		{
			m_ResizePending = false;
			swapchain->ResizeSwapchain(m_PendingWidth, m_PendingHeight);
		}
		swapchain->BeginFrame();
	}

	void VulkanContextH2M::SwapBuffers()
	{
		if (RHI::Swapchain* swapchain = GetSwapchain())
		{
			swapchain->Present();
		}
	}

}
