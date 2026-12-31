#include "RHI/WebGPU/WebGPUCommandList.h"
#include "RHI/DeviceLost.h"
#include "RHI/GpuSpeed.h"
#include "RHI/GpuFeatures.h"

#include "Core/Log.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>
#include <thread>

#if !defined(__EMSCRIPTEN__)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

extern "C" __declspec(dllimport) WGPUInstance MoravaDawnCreateInstance(int backendValidation); // (Dawn/DawnLibrary.h)
extern "C" __declspec(dllimport) size_t MoravaDawnListAdapters(WGPUInstance instance, const WGPURequestAdapterOptions* options, WGPUAdapter* out, size_t capacity);
#endif


namespace RHI::WebGPU
{
	static std::string s_NativeAPI;
	static bool s_PreferDirect3D12 = false;

	void SetNativeAPI(const std::string& name) { s_NativeAPI = name; }

	void SetPreferDirect3D12(bool prefer) { s_PreferDirect3D12 = prefer; }

	Device* CreateDevice(const DeviceDesc& desc)
	{
		WebGPUDevice* device = new WebGPUDevice();
		if (device->Init(desc))
		{
			return device;
		}
		delete device;
		return nullptr;
	}

	static RHI::Limits ConvertLimits(const wgpu::Limits& limits)
	{
		RHI::Limits result;
		result.MaxTextureDimension2D = limits.maxTextureDimension2D;
		result.MaxTextureArrayLayers = limits.maxTextureArrayLayers;
		result.MaxBindingLayouts = std::min(limits.maxBindGroups, MaxBindingLayouts);
		result.MaxSampledTexturesPerStage = limits.maxSampledTexturesPerShaderStage;
		result.MaxSamplersPerStage = limits.maxSamplersPerShaderStage;
		result.MaxStorageBuffersPerStage = limits.maxStorageBuffersPerShaderStage;
		result.MaxStorageTexturesPerStage = limits.maxStorageTexturesPerShaderStage;
		result.MaxConstantBuffersPerStage = limits.maxUniformBuffersPerShaderStage;
		result.MaxConstantBufferBindingSize = limits.maxUniformBufferBindingSize;
		result.MaxStorageBufferBindingSize = limits.maxStorageBufferBindingSize;
		result.ConstantBufferOffsetAlignment = limits.minUniformBufferOffsetAlignment;
		result.StorageBufferOffsetAlignment = limits.minStorageBufferOffsetAlignment;
		result.MaxRenderTargets = limits.maxColorAttachments;
		result.MaxComputeThreadGroupSizeX = limits.maxComputeWorkgroupSizeX;
		result.MaxComputeThreadGroupSizeY = limits.maxComputeWorkgroupSizeY;
		result.MaxComputeThreadGroupSizeZ = limits.maxComputeWorkgroupSizeZ;
		result.MaxComputeThreadsPerGroup = limits.maxComputeInvocationsPerWorkgroup;
		result.MaxComputeSharedMemorySize = limits.maxComputeWorkgroupStorageSize;
		return result;
	}

	// Before there is a device, or with it: has says which of WebGPU's features are there
	static FormatSupport FindFormatSupport(Format format, const std::function<bool(wgpu::FeatureName)>& has)
	{
		using S = FormatSupport;
		const S sampled = S::Texture | S::ShaderLoad | S::ShaderSample;
		const S target = S::RenderTarget | S::Blendable;
		const S load = S::ShaderStorageLoad, store = S::ShaderStorageStore;
		const bool tier1 = has(wgpu::FeatureName::TextureFormatsTier1), tier2 = has(wgpu::FeatureName::TextureFormatsTier2);
		const S storeTier1 = tier1 ? store : S::None, loadTier2 = tier2 ? load : S::None;
		const S filter32 = has(wgpu::FeatureName::Float32Filterable) ? S::ShaderSample : S::None;
		const S blend32 = has(wgpu::FeatureName::Float32Blendable) ? S::Blendable : S::None;
		S result = S::None;
		switch (format)
		{
		case Format::R8_UNORM: result = sampled | target | storeTier1 | loadTier2; break;
		case Format::RG8_UNORM: result = sampled | target | storeTier1; break;
		case Format::RGBA8_UNORM: result = sampled | target | store | loadTier2; break;
		case Format::SRGBA8_UNORM: case Format::SBGRA8_UNORM: result = sampled | target; break;
		case Format::BGRA8_UNORM: result = sampled | target | (has(wgpu::FeatureName::BGRA8UnormStorage) ? store : S::None); break;
		case Format::RGBA8_UINT: case Format::RGBA16_UINT: case Format::RGBA32_UINT: case Format::RGBA32_SINT:
			result = S::Texture | S::ShaderLoad | S::RenderTarget | store | loadTier2; break;
		case Format::R16_UINT: result = S::Texture | S::ShaderLoad | S::RenderTarget | S::IndexBuffer | storeTier1 | loadTier2; break;
		case Format::R16_FLOAT: result = sampled | target | storeTier1 | loadTier2; break;
		case Format::RG16_FLOAT: result = sampled | target | storeTier1; break;   // (never read and written at once)
		case Format::RGBA16_FLOAT: result = sampled | target | store | loadTier2; break;
		case Format::R32_UINT: result = S::Texture | S::ShaderLoad | S::RenderTarget | S::IndexBuffer | store | load | S::ShaderAtomic; break;
		case Format::R32_SINT: result = S::Texture | S::ShaderLoad | S::RenderTarget | store | load | S::ShaderAtomic; break;
		case Format::R32_FLOAT: result = S::Texture | S::ShaderLoad | S::RenderTarget | filter32 | blend32 | store | load; break;
		case Format::RG32_SINT: result = S::Texture | S::ShaderLoad | S::RenderTarget | store; break;
		case Format::RG32_FLOAT: result = S::Texture | S::ShaderLoad | S::RenderTarget | filter32 | blend32 | store; break;
		case Format::RGBA32_FLOAT: result = S::Texture | S::ShaderLoad | S::RenderTarget | filter32 | blend32 | store | loadTier2; break;
		case Format::R10G10B10A2_UNORM: result = sampled | target | storeTier1; break;
		case Format::R11G11B10_FLOAT: result = sampled | (has(wgpu::FeatureName::RG11B10UfloatRenderable) ? target : S::None) | storeTier1; break;
		case Format::D16: case Format::D24S8: case Format::D32: result = S::Texture | S::ShaderLoad | S::DepthStencil; break;
		case Format::D32S8: result = has(wgpu::FeatureName::Depth32FloatStencil8) ? S::Texture | S::ShaderLoad | S::DepthStencil : S::None; break;
		case Format::BC5_UNORM: case Format::BC7_UNORM: case Format::BC7_UNORM_SRGB:
			result = has(wgpu::FeatureName::TextureCompressionBC) ? sampled : S::None; break;
		default: break;
		}
		return ConvertVertexFormat(format) != wgpu::VertexFormat{} ? result | S::Buffer | S::VertexBuffer : result;
	}

#if !defined(__EMSCRIPTEN__)
	static wgpu::Instance CreateDawnInstance(bool validation)
	{
		if (!LoadLibraryW(L"MoravaDawn.dll"))   // (loaded when it is first called: a call without it would end the process)
		{
			Log::GetLogger()->error("RHI WebGPU: MoravaDawn.dll isn't beside the program");
			return nullptr;
		}
		return wgpu::Instance::Acquire(MoravaDawnCreateInstance(validation ? 1 : 0));
	}

	static GpuDescription Describe(const wgpu::Adapter& adapter)
	{
		wgpu::AdapterInfo info = {};
		wgpu::AdapterPropertiesMemoryHeaps memory = {};
		if (adapter.HasFeature(wgpu::FeatureName::AdapterPropertiesMemoryHeaps))
		{
			info.nextInChain = &memory;
		}
		adapter.GetInfo(&info);
		GpuDescription gpu;
		gpu.Name = std::string(std::string_view(info.device));
		gpu.Driver = std::string(std::string_view(info.description));
		gpu.API = std::string("WebGPU on ") + (info.backendType == wgpu::BackendType::D3D12 ? "D3D12" : info.backendType == wgpu::BackendType::Vulkan ? "Vulkan" : "another API");
		gpu.Kind = info.adapterType == wgpu::AdapterType::DiscreteGPU ? GpuKind::Discrete : info.adapterType == wgpu::AdapterType::IntegratedGPU ? GpuKind::Integrated :
			info.adapterType == wgpu::AdapterType::CPU ? GpuKind::Software : GpuKind::Other;
		for (size_t i = 0; i < memory.heapCount; i++)
		{
			if (memory.heapInfo[i].properties & wgpu::HeapProperty::DeviceLocal)
			{
				gpu.Memory = std::max<uint64_t>(gpu.Memory, memory.heapInfo[i].size);
			}
		}
		GpuAbilities abilities;
		abilities.HasFeature = [](Feature feature) { return feature == Feature::TextureCubeArray; }; // (every WebGPU GPU, but not its compatibility mode)
		wgpu::Limits limits = {};
		adapter.GetLimits(&limits);
		abilities.Limits = ConvertLimits(limits);
		abilities.GetFormatSupport = [&](Format format) { return FindFormatSupport(format, [&](wgpu::FeatureName feature) { return adapter.HasFeature(feature); }); };
		gpu.OnlyBasic = FindMissing(abilities, RendererLevel::Normal);
		gpu.Missing = FindMissing(abilities, RendererLevel::Basic);
		return gpu;
	}

	// The GPUs of the first of these APIs that has one which can run the engine, and which of them to use
	static std::vector<wgpu::Adapter> FindAdapters(const wgpu::Instance& instance, wgpu::Surface surface, std::vector<GpuDescription>& gpus, GpuChoice& choice)
	{
		// Vulkan first: the least overhead on Windows (plan, R0), and the same driver as the Vulkan backend's. A finished game
		// tries Direct3D 12 first: it is a part of Windows, and for good Vulkan drivers there is the engine's own Vulkan backend
		std::vector<wgpu::BackendType> backends;
		if (s_NativeAPI == "d3d12" || (s_NativeAPI.empty() && s_PreferDirect3D12)) backends.push_back(wgpu::BackendType::D3D12);
		if (s_NativeAPI == "vulkan" || s_NativeAPI.empty()) backends.push_back(wgpu::BackendType::Vulkan);
		if (s_NativeAPI.empty() && !s_PreferDirect3D12) backends.push_back(wgpu::BackendType::D3D12);
		std::vector<wgpu::Adapter> adapters;
		choice = GpuChoice();
		for (wgpu::BackendType backend : backends)
		{
			wgpu::RequestAdapterOptions options = {};
			options.backendType = backend;
			options.compatibleSurface = surface;
			WGPUAdapter found[16] = {};
			const size_t count = MoravaDawnListAdapters(instance.Get(), reinterpret_cast<const WGPURequestAdapterOptions*>(&options), found, std::size(found));
			std::vector<wgpu::Adapter> here;
			std::vector<GpuDescription> gpusHere;
			for (size_t i = 0; i < std::min(count, std::size(found)); i++)
			{
				here.push_back(wgpu::Adapter::Acquire(found[i]));
				gpusHere.push_back(Describe(here.back()));
			}
			AddGpuSpeeds(gpusHere);
			const GpuChoice choiceHere = ChooseGpu(gpusHere, GetAskedGpu());
			const bool software = choiceHere.Index >= 0 && gpusHere[choiceHere.Index].Kind == GpuKind::Software;
			if (choice.Index < 0 || (choiceHere.Index >= 0 && !software))
			{
				adapters = std::move(here);
				gpus = std::move(gpusHere);
				choice = choiceHere;
			}
			// The processor drawing (every Windows has that on Direct3D 12) only when no API has a GPU, or when it was asked for
			if (choice.Index >= 0 && (!software || (!GetAskedGpu().empty() && choice.AskedProblem.empty())))
			{
				break;
			}
		}
		return adapters;
	}

	std::vector<GpuDescription> ListGpus()
	{
		std::vector<GpuDescription> gpus;
		if (const wgpu::Instance instance = CreateDawnInstance(false))
		{
			GpuChoice choice;
			FindAdapters(instance, nullptr, gpus, choice);
		}
		return gpus;
	}
#else
	std::vector<GpuDescription> ListGpus() { return {}; } // (a browser doesn't tell)
#endif

	uint64_t GetErrorCount(Device* device) { return static_cast<WebGPUDevice*>(device)->GetErrorCount(); }

	static std::string ToString(wgpu::StringView text) { return std::string(std::string_view(text)); }

	// The driver's version in Dawn's description of it: "D3D12 driver version 32.0.16.1088", or with Vulkan the driver's name,
	// its own text and the encoded version: "NVIDIA: 610.88 610.88.0.0"
	static std::string GetDriverVersion(const std::string& description, bool d3d12, const std::string& vendor)
	{
		const std::string before = d3d12 ? "driver version " : ": ";
		const size_t at = description.find(before);
		if (at == std::string::npos)
		{
			return description;
		}
		std::string version = description.substr(at + before.size());
		if (!d3d12)
		{
			const size_t last = version.rfind(' ');
			return last == std::string::npos ? version : version.substr(0, last);
		}
		return RHI::GetDriverVersion(version, vendor);
	}

	bool WebGPUDevice::Init(const DeviceDesc& desc)
	{
#if defined(__EMSCRIPTEN__)
		m_Instance = wgpu::CreateInstance();
#else
		m_Instance = CreateDawnInstance(desc.EnableValidation);
#endif
		if (!m_Instance)
		{
			Log::GetLogger()->error("RHI WebGPU: no WebGPU instance");
			return false;
		}

		if (desc.WindowHandle)
		{
			m_Swapchain = std::make_unique<WebGPUSwapchain>(*this, desc.Swapchain);
			if (!m_Swapchain->CreateSurface(m_Instance, desc.WindowHandle))
			{
				return false;
			}
		}

#if defined(__EMSCRIPTEN__)
		wgpu::RequestAdapterOptions options = {};
		options.compatibleSurface = m_Swapchain ? m_Swapchain->GetSurface() : nullptr;
		options.powerPreference = desc.PreferDiscreteGpu ? wgpu::PowerPreference::HighPerformance : wgpu::PowerPreference::Undefined;
		Wait(m_Instance.RequestAdapter(&options, wgpu::CallbackMode::AllowProcessEvents,
			[this](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView message)
			{
				m_Adapter = status == wgpu::RequestAdapterStatus::Success ? adapter : nullptr;
				if (!m_Adapter)
				{
					Log::GetLogger()->warn("RHI WebGPU: no adapter: {0}", ToString(message));
				}
			}));
#else
		std::vector<GpuDescription> gpus;
		GpuChoice choice;
		const std::vector<wgpu::Adapter> adapters = FindAdapters(m_Instance, m_Swapchain ? m_Swapchain->GetSurface() : nullptr, gpus, choice);
		SetGpus(gpus, choice);
		m_Adapter = choice.Index >= 0 ? adapters[choice.Index] : nullptr;
#endif
		if (!m_Adapter)
		{
			Log::GetLogger()->error("RHI WebGPU: no GPU found{0}", s_NativeAPI.empty() ? "" : " for " + s_NativeAPI);
			return false;
		}

		// Every feature the renderer can use that the GPU has, and all of its limits; not those switched off (--without), so that
		// WebGPU's own checks find what uses them all the same
		const auto IsSwitchedOff = [](wgpu::FeatureName feature)
		{
			switch (feature)
			{
			case wgpu::FeatureName::TimestampQuery: return RHI::IsSwitchedOff(Feature::TimerQueries);
			case wgpu::FeatureName::TextureCompressionBC: return RHI::IsSwitchedOff(Feature::TextureCompressionBC);
			case wgpu::FeatureName::DepthClipControl: return RHI::IsSwitchedOff(Feature::DepthClamp);
			case wgpu::FeatureName::TextureFormatsTier2: return RHI::IsSwitchedOff(Feature::StorageTextureReadWrite);
			case wgpu::FeatureName::Float32Filterable: case wgpu::FeatureName::Float32Blendable: return RHI::IsSwitchedOff(Feature::Float32Filter);
			default: return false;
			}
		};
		std::vector<wgpu::FeatureName> features;
		for (wgpu::FeatureName feature : { wgpu::FeatureName::TimestampQuery, wgpu::FeatureName::TextureCompressionBC, wgpu::FeatureName::DepthClipControl,
			wgpu::FeatureName::Depth32FloatStencil8, wgpu::FeatureName::RG11B10UfloatRenderable, wgpu::FeatureName::BGRA8UnormStorage,
			wgpu::FeatureName::Float32Filterable, wgpu::FeatureName::Float32Blendable, wgpu::FeatureName::IndirectFirstInstance,
			wgpu::FeatureName::TextureFormatsTier1, wgpu::FeatureName::TextureFormatsTier2 })
		{
			if (m_Adapter.HasFeature(feature) && !IsSwitchedOff(feature))
			{
				features.push_back(feature);
			}
		}
		wgpu::Limits limits = {}; // (WebGPU's guaranteed minimum)
		if (!IsBasicLevel() || !gpus[choice.Index].OnlyBasic.empty())
		{
			m_Adapter.GetLimits(&limits);
		}
		else
		{
			// --basic on a GPU that can do more: WebGPU's own checks then find what the Basic level uses too much of
			Log::GetLogger()->info("RHI WebGPU: the device has WebGPU's guaranteed limits only (the Basic level)");
		}
		wgpu::DeviceDescriptor deviceDesc = {};
		deviceDesc.requiredFeatureCount = features.size();
		deviceDesc.requiredFeatures = features.data();
		deviceDesc.requiredLimits = &limits;
#if !defined(__EMSCRIPTEN__)
		// Timestamps as the GPU writes them (rounded to 0.1 ms by default: a protection for browsers)
		const char* exactTimestamps = "timestamp_quantization";
		wgpu::DawnTogglesDescriptor toggles = {};
		toggles.disabledToggleCount = 1;
		toggles.disabledToggles = &exactTimestamps;
		const char* skipValidation = "skip_validation";
		if (desc.SkipValidation)
		{
			toggles.enabledToggleCount = 1;
			toggles.enabledToggles = &skipValidation;
			Log::GetLogger()->info("RHI WebGPU: Dawn's validation off (--no-validation, or a shipped game)");
		}
		deviceDesc.nextInChain = &toggles;
		// (The C structure: the C++ one's helpers don't compile with these two callbacks)
		WGPUDawnCacheDeviceDescriptor cache = WGPU_DAWN_CACHE_DEVICE_DESCRIPTOR_INIT;
		if (!desc.PipelineCacheFolder.empty())
		{
			m_PipelineCache = std::make_unique<PipelineCache>(desc.PipelineCacheFolder);
			cache.dawnLoadCacheDataCallbackInfo.callback = [](size_t keySize, const uint8_t* key, size_t valueSize, uint8_t* value, void* self, void*)
				{ return static_cast<PipelineCache*>(self)->Load(key, keySize, value, valueSize); };
			cache.dawnLoadCacheDataCallbackInfo.userdata1 = m_PipelineCache.get();
			cache.dawnStoreCacheDataCallbackInfo.callback = [](size_t keySize, const uint8_t* key, size_t valueSize, const uint8_t* value, void* self, void*)
				{ static_cast<PipelineCache*>(self)->Store(key, keySize, value, valueSize); };
			cache.dawnStoreCacheDataCallbackInfo.userdata1 = m_PipelineCache.get();
			toggles.nextInChain = reinterpret_cast<wgpu::ChainedStruct*>(&cache);
		}
#endif
		deviceDesc.SetUncapturedErrorCallback([](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView message, WebGPUDevice* self)
		{
			self->AddError();
			Log::GetLogger()->error("WebGPU: {0}", ToString(message));
		}, this);
		deviceDesc.SetDeviceLostCallback(wgpu::CallbackMode::AllowProcessEvents, [](const wgpu::Device&, wgpu::DeviceLostReason reason, wgpu::StringView message)
		{
			if (reason != wgpu::DeviceLostReason::Destroyed && reason != wgpu::DeviceLostReason::CallbackCancelled)
			{
				ReportDeviceLost("WebGPU: " + std::string(ToString(message)));
			}
		});
		Wait(m_Adapter.RequestDevice(&deviceDesc, wgpu::CallbackMode::AllowProcessEvents,
			[this](wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView message)
			{
				m_Device = status == wgpu::RequestDeviceStatus::Success ? device : nullptr;
				if (!m_Device)
				{
					Log::GetLogger()->error("RHI WebGPU: no device: {0}", ToString(message));
				}
			}));
		if (!m_Device)
		{
			return false;
		}
		m_Queue = m_Device.GetQueue();
		m_FramesInFlight = std::clamp(desc.FramesInFlight, 1u, MaxFramesInFlight);

		m_Limits = ConvertLimits(limits);

		wgpu::AdapterInfo info = {};
		m_Adapter.GetInfo(&info);
		m_Info.Name = ToString(info.device);
		m_Info.Vendor = GetGpuVendor(info.vendorID);
		m_Info.Driver = GetDriverVersion(ToString(info.description), info.backendType == wgpu::BackendType::D3D12, m_Info.Vendor);
		m_Info.GraphicsAPI = GraphicsAPI::WEBGPU;
		m_Info.APIName = "WebGPU";
		m_Info.NativeAPI = info.backendType == wgpu::BackendType::Vulkan ? "Vulkan" : info.backendType == wgpu::BackendType::D3D12 ? "D3D12" :
			info.backendType == wgpu::BackendType::Metal ? "Metal" : info.backendType == wgpu::BackendType::WebGPU ? "the browser" : "another API";
		m_Info.Discrete = info.adapterType == wgpu::AdapterType::DiscreteGPU || m_Info.Vendor == "Apple";
		Log::GetLogger()->info("RHI WebGPU: {0} on {1} (driver {2}); {3} sampled textures a stage", m_Info.Name, m_Info.NativeAPI, m_Info.Driver, m_Limits.MaxSampledTexturesPerStage);

		wgpu::SamplerDescriptor linear = {};
		linear.minFilter = linear.magFilter = wgpu::FilterMode::Linear;
		m_LinearSampler = m_Device.CreateSampler(&linear);
		return !m_Swapchain || m_Swapchain->Create(m_Adapter);
	}

	WebGPUDevice::~WebGPUDevice()
	{
		if (m_Device)
		{
			WaitForIdle();
		}
		m_Swapchain = nullptr;   // (before the device it is configured with)
	}

	void WebGPUDevice::Wait(wgpu::Future future)
	{
#if defined(__EMSCRIPTEN__)
		(void)future;   // a browser can't wait: the answer comes in a later frame (W4 asks for the device before the engine starts)
#else
		if (future.id != 0)
		{
			m_Instance.WaitAny(future, UINT64_MAX);
		}
#endif
	}

	bool WebGPUDevice::HasFeature(Feature feature) const
	{
		switch (feature)
		{
		case Feature::TimerQueries: return Has(wgpu::FeatureName::TimestampQuery);
		case Feature::TextureCompressionBC: return Has(wgpu::FeatureName::TextureCompressionBC);
		case Feature::DepthClamp: return Has(wgpu::FeatureName::DepthClipControl);
		case Feature::TextureCubeArray: return true;
		case Feature::StorageTextureReadWrite: return Has(wgpu::FeatureName::TextureFormatsTier2);
		case Feature::Float32Filter: return Has(wgpu::FeatureName::Float32Filterable) && Has(wgpu::FeatureName::Float32Blendable);
		default: return false;   // (DrawConstants: from a constant buffer, inside the backend)
		}
	}

	FormatSupport WebGPUDevice::GetFormatSupport(Format format) const
	{
		return FindFormatSupport(format, [this](wgpu::FeatureName feature) { return Has(feature); });
	}

	// ---- Frames

	void WebGPUDevice::RunGarbageCollection()
	{
		m_FrameDone[GetFrameIndex()] = m_Queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowProcessEvents, [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {});
		m_FrameNumber++;
	}

	double WebGPUDevice::WaitForFrameSlot()
	{
		const auto start = std::chrono::steady_clock::now();
		Wait(m_FrameDone[GetFrameIndex()]);   // the frame that had this slot last
		const double waitedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		m_FrameDone[GetFrameIndex()] = {};
		Poll();
		return waitedMs;
	}

	void WebGPUDevice::LoseForTest()
	{
#if defined(__EMSCRIPTEN__)
		ReportDeviceLost("a test"); // (a browser can't be asked for it)
#else
		m_Device.ForceLoss(wgpu::DeviceLostReason::Unknown, "a test");
#endif
	}

	void WebGPUDevice::WaitForIdle()
	{
		Wait(m_Queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowProcessEvents, [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {}));
		Poll();
	}

	// ---- Resources

	TextureHandle WebGPUDevice::CreateTexture(const TextureDesc& desc)
	{
		if (desc.Width == 0 || desc.Height == 0 || desc.MipLevels == 0 || desc.ArraySize == 0)
		{
			Log::GetLogger()->error("RHI WebGPU: texture '{0}' of {1} x {2}, {3} mips, {4} slices", desc.DebugName, desc.Width, desc.Height, desc.MipLevels, desc.ArraySize);
			return nullptr;
		}
		WebGPUTexture* texture = new WebGPUTexture(desc);
		TextureHandle handle(texture);
		return texture->Create(*this) ? handle : nullptr;
	}

	StagingTextureHandle WebGPUDevice::CreateStagingTexture(const TextureDesc& desc, CpuAccess cpuAccess)
	{
		if (desc.Width == 0 || desc.Height == 0 || desc.MipLevels == 0 || desc.ArraySize == 0 || cpuAccess == CpuAccess::None)
		{
			Log::GetLogger()->error("RHI WebGPU: staging texture '{0}' without a size or CPU access", desc.DebugName);
			return nullptr;
		}
		WebGPUStagingTexture* texture = new WebGPUStagingTexture(desc);
		StagingTextureHandle handle(texture);
		return texture->Create(*this, cpuAccess) ? handle : nullptr;
	}

	void* WebGPUDevice::MapStagingTexture(StagingTexture* texture, const TextureRegion& region, CpuAccess cpuAccess, size_t* outRowPitch)
	{
		WebGPUStagingTexture* staging = static_cast<WebGPUStagingTexture*>(texture);
		WebGPUStagingTexture::Place place;
		if (!staging || !staging->Locate(region.MipLevel, region.ArraySlice, place))
		{
			Log::GetLogger()->error("RHI WebGPU: MapStagingTexture outside staging texture '{0}'", staging ? staging->GetDesc().DebugName : "");
			return nullptr;
		}
		const FormatInfo& info = GetFormatInfo(staging->GetDesc().Format);
		uint8_t* mapped = (uint8_t*)MapBuffer(staging->GetBuffer(), cpuAccess);
		if (outRowPitch)
		{
			*outRowPitch = place.RowPitch;
		}
		return mapped ? mapped + place.Offset + (uint64_t)region.Z * place.RowPitch * place.Rows + (uint64_t)(region.Y / info.BlockSize) * place.RowPitch +
			(uint64_t)(region.X / info.BlockSize) * info.BytesPerBlock : nullptr;
	}

	void WebGPUDevice::UnmapStagingTexture(StagingTexture* texture)
	{
		if (texture)
		{
			UnmapBuffer(static_cast<WebGPUStagingTexture*>(texture)->GetBuffer());
		}
	}

	BufferHandle WebGPUDevice::CreateBuffer(const BufferDesc& desc)
	{
		if (desc.ByteSize == 0)
		{
			Log::GetLogger()->error("RHI WebGPU: buffer '{0}' of 0 bytes", desc.DebugName);
			return nullptr;
		}
		WebGPUBuffer* buffer = new WebGPUBuffer(desc);
		BufferHandle handle(buffer);
		return buffer->Create(*this) ? handle : nullptr;
	}

	void* WebGPUDevice::MapBuffer(Buffer* buffer, CpuAccess cpuAccess)
	{
		WebGPUBuffer* native = static_cast<WebGPUBuffer*>(buffer);
		if (!native || native->Shadow.empty() || cpuAccess == CpuAccess::None)
		{
			Log::GetLogger()->error("RHI WebGPU: MapBuffer of a buffer the CPU has no access to ('{0}')", buffer ? buffer->GetDesc().DebugName : "");
			return nullptr;
		}
		if (cpuAccess == CpuAccess::Read && native->PendingReadbacks > 0)
		{
			Wait(native->LastReadback);   // (already here if its event query was asked first)
		}
		if (cpuAccess == CpuAccess::Write && native->GetDesc().CpuAccess == CpuAccess::Write)
		{
			native->MappedIn = m_Mapped;
			m_Mapped->insert(native);
		}
		return native->Shadow.data();
	}

	void WebGPUDevice::UnmapBuffer(Buffer* buffer)
	{
		WebGPUBuffer* native = static_cast<WebGPUBuffer*>(buffer);
		if (native && native->GetDesc().CpuAccess == CpuAccess::Write)
		{
			SendMapped(*native);
			m_Mapped->erase(native);
		}
	}

	// A mapped buffer's bytes to the GPU's buffer. One that stays mapped (written every frame, a buffer a frame slot) is
	// compared with what was sent before, in blocks: most of its frames change nothing or a small part
	void WebGPUDevice::SendMapped(WebGPUBuffer& buffer)
	{
		const std::vector<uint8_t>& data = buffer.Shadow;
		if (buffer.Sent.empty())
		{
			m_Queue.WriteBuffer(buffer.Get(), 0, data.data(), data.size());
			return;
		}
		constexpr size_t Block = 1024;
		for (size_t offset = 0; offset < data.size();)
		{
			size_t end = offset;
			while (end < data.size() && memcmp(data.data() + end, buffer.Sent.data() + end, std::min(Block, data.size() - end)) != 0)
			{
				end = std::min(end + Block, data.size());
			}
			if (end > offset)
			{
				m_Queue.WriteBuffer(buffer.Get(), offset, data.data() + offset, end - offset);
				memcpy(buffer.Sent.data() + offset, data.data() + offset, end - offset);
			}
			offset = end + Block;   // (the block at end is the same, or the data ends)
		}
	}

	ShaderHandle WebGPUDevice::CreateShader(const ShaderDesc& desc, const void* binary, size_t binarySize)
	{
		WebGPUShader* shader = new WebGPUShader(desc);
		ShaderHandle handle(shader);
		return shader->Create(*this, std::string_view((const char*)binary, binarySize)) ? handle : nullptr;
	}

	SamplerHandle WebGPUDevice::CreateSampler(const SamplerDesc& desc)
	{
		WebGPUSampler* sampler = new WebGPUSampler(desc);
		SamplerHandle handle(sampler);
		return sampler->Create(*this) ? handle : nullptr;
	}

	VertexInputLayoutHandle WebGPUDevice::CreateVertexInputLayout(const VertexAttributeDesc* attributes, uint32_t attributeCount, Shader*)
	{
		return new WebGPUVertexInputLayout(attributes, attributeCount);
	}

	// ---- Queries

	EventQueryHandle WebGPUDevice::CreateEventQuery() { return new WebGPUEventQuery(); }

	void WebGPUDevice::SetEventQuery(EventQuery* query, CommandQueue)
	{
		WebGPUEventQuery* event = static_cast<WebGPUEventQuery*>(query);
		event->Done = std::make_shared<bool>(false);
		event->Submission = m_Submissions;
		event->Future = m_Queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowProcessEvents, [done = event->Done](wgpu::QueueWorkDoneStatus, wgpu::StringView) { *done = true; });
	}

	bool WebGPUDevice::PollEventQuery(EventQuery* query)
	{
		Poll();
		const WebGPUEventQuery* event = static_cast<const WebGPUEventQuery*>(query);
		// (and what the CPU reads of that work has arrived: MapBuffer has nothing to wait for then)
		return event->Done && *event->Done && (m_ReadbacksOnTheirWay.empty() || *m_ReadbacksOnTheirWay.begin() > event->Submission);
	}

	void WebGPUDevice::WaitEventQuery(EventQuery* query)
	{
		const WebGPUEventQuery* event = static_cast<const WebGPUEventQuery*>(query);
		if (event->Done && !*event->Done)
		{
			Wait(event->Future);
		}
#if !defined(__EMSCRIPTEN__)
		while (event->Done && !PollEventQuery(query))
		{
			std::this_thread::yield();   // (the readbacks: a moment behind)
		}
#endif
	}

	void WebGPUDevice::ResetEventQuery(EventQuery* query) { static_cast<WebGPUEventQuery*>(query)->Done = nullptr; }

	TimerQueryHandle WebGPUDevice::CreateTimerQuery()
	{
		if (!QueryFeatureSupport(Feature::TimerQueries))
		{
			return nullptr;
		}
		WebGPUTimerQuery* query = new WebGPUTimerQuery();
		TimerQueryHandle handle(query);
		wgpu::QuerySetDescriptor desc = {};
		desc.type = wgpu::QueryType::Timestamp;
		desc.count = 2;
		BufferDesc bufferDesc;
		bufferDesc.ByteSize = 2 * sizeof(uint64_t);
		bufferDesc.CpuAccess = CpuAccess::Read;
		bufferDesc.DebugName = "timer query";
		WebGPUBuffer* buffer = new WebGPUBuffer(bufferDesc);
		query->Result = buffer;
		return Checked([&] { query->Queries = m_Device.CreateQuerySet(&desc); }) && buffer->Create(*this, wgpu::BufferUsage::QueryResolve) ? handle : nullptr;
	}

	bool WebGPUDevice::PollTimerQuery(TimerQuery* query)
	{
		Poll();
		const WebGPUTimerQuery* timer = static_cast<const WebGPUTimerQuery*>(query);
		return timer->Ended && static_cast<const WebGPUBuffer*>(timer->Result.Get())->PendingReadbacks == 0;
	}

	float WebGPUDevice::GetTimerQueryTime(TimerQuery* query)
	{
		uint64_t times[2] = {};
		memcpy(times, static_cast<const WebGPUBuffer*>(static_cast<const WebGPUTimerQuery*>(query)->Result.Get())->Shadow.data(), sizeof(times));
		return times[1] > times[0] ? (float)((double)(times[1] - times[0]) * 1e-9) : 0.0f;
	}

	void WebGPUDevice::ResetTimerQuery(TimerQuery* query)
	{
		WebGPUTimerQuery* timer = static_cast<WebGPUTimerQuery*>(query);
		timer->Begun = timer->Ended = false;
	}

	// ---- Pipelines and binding

	GraphicsPipelineHandle WebGPUDevice::CreateGraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& framebufferInfo)
	{
		WebGPUGraphicsPipeline* pipeline = new WebGPUGraphicsPipeline(desc, framebufferInfo);
		GraphicsPipelineHandle handle(pipeline);
		return pipeline->Create(*this) ? handle : nullptr;
	}

	ComputePipelineHandle WebGPUDevice::CreateComputePipeline(const ComputePipelineDesc& desc)
	{
		WebGPUComputePipeline* pipeline = new WebGPUComputePipeline(desc);
		ComputePipelineHandle handle(pipeline);
		return pipeline->Create(*this) ? handle : nullptr;
	}

	BindingLayoutHandle WebGPUDevice::CreateBindingLayout(const BindingLayoutDesc& desc) { return new WebGPUBindingLayout(desc); }

	BindingLayoutHandle WebGPUDevice::CreateBindlessLayout(const BindlessLayoutDesc&)
	{
		Log::GetLogger()->error("RHI WebGPU: no bindless tables (Feature::BindlessResources)");
		return nullptr;
	}

	BindingSetHandle WebGPUDevice::CreateBindingSet(const BindingSetDesc& desc, BindingLayout* layout)
	{
		return layout ? new WebGPUBindingSet(desc, layout) : nullptr;
	}

	static bool SameEntry(const wgpu::BindGroupLayoutEntry& a, const wgpu::BindGroupLayoutEntry& b)
	{
		return a.binding == b.binding && a.visibility == b.visibility && a.buffer.type == b.buffer.type && a.buffer.hasDynamicOffset == b.buffer.hasDynamicOffset &&
			a.sampler.type == b.sampler.type && a.texture.sampleType == b.texture.sampleType && a.texture.viewDimension == b.texture.viewDimension &&
			a.texture.multisampled == b.texture.multisampled && a.storageTexture.access == b.storageTexture.access &&
			a.storageTexture.format == b.storageTexture.format && a.storageTexture.viewDimension == b.storageTexture.viewDimension;
	}

	const GroupLayout* WebGPUDevice::GetGroupLayout(const std::vector<wgpu::BindGroupLayoutEntry>& entries)
	{
		for (const std::unique_ptr<GroupLayout>& layout : m_GroupLayouts)
		{
			if (std::equal(entries.begin(), entries.end(), layout->Entries.begin(), layout->Entries.end(), SameEntry))
			{
				return layout.get();
			}
		}
		std::unique_ptr<GroupLayout> layout = std::make_unique<GroupLayout>();
		layout->Id = (uint32_t)m_GroupLayouts.size() + 1;
		layout->Entries = entries;
		for (const wgpu::BindGroupLayoutEntry& entry : entries)
		{
			layout->HasDrawConstants = layout->HasDrawConstants || entry.buffer.hasDynamicOffset;
		}
		wgpu::BindGroupLayoutDescriptor desc = {};
		desc.entryCount = entries.size();
		desc.entries = entries.data();
		layout->Layout = m_Device.CreateBindGroupLayout(&desc);
		m_GroupLayouts.push_back(std::move(layout));
		return m_GroupLayouts.back().get();
	}

	const wgpu::BindGroup& WebGPUDevice::GetConstantsGroup(const GroupLayout& layout, const UploadChunk& chunk)
	{
		wgpu::BindGroup& group = m_ConstantsGroups[{ layout.Id, chunk.Id }];
		if (!group)
		{
			wgpu::BindGroupEntry entry = {};
			entry.binding = DrawConstantsBinding;
			entry.buffer = chunk.Buffer;
			entry.size = MaxDrawConstantsSize;
			wgpu::BindGroupDescriptor desc = {};
			desc.layout = layout.Layout;
			desc.entryCount = 1;
			desc.entries = &entry;
			group = m_Device.CreateBindGroup(&desc);
		}
		return group;
	}

	const wgpu::RenderPipeline& WebGPUDevice::GetMipPipeline(wgpu::TextureFormat format)
	{
		wgpu::RenderPipeline& pipeline = m_MipPipelines[format];
		if (pipeline)
		{
			return pipeline;
		}
		if (!m_MipShader)
		{
			wgpu::ShaderSourceWGSL source = {};
			source.code = R"(
@group(0) @binding(0) var source : texture_2d<f32>;
@group(0) @binding(1) var linear : sampler;
struct Output { @builtin(position) position : vec4f, @location(0) uv : vec2f }
@vertex fn vertex(@builtin(vertex_index) i : u32) -> Output
{
	let uv = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
	return Output(vec4f(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0), uv);
}
@fragment fn fragment(input : Output) -> @location(0) vec4f { return textureSampleLevel(source, linear, input.uv, 0.0); }
)";
			wgpu::ShaderModuleDescriptor desc = {};
			desc.nextInChain = &source;
			desc.label = "mip chain";
			m_MipShader = m_Device.CreateShaderModule(&desc);
		}
		wgpu::ColorTargetState target = {};
		target.format = format;
		wgpu::FragmentState fragment = {};
		fragment.module = m_MipShader;
		fragment.targetCount = 1;
		fragment.targets = &target;
		wgpu::RenderPipelineDescriptor desc = {};
		desc.label = "mip chain";
		desc.vertex.module = m_MipShader;
		desc.fragment = &fragment;
		pipeline = m_Device.CreateRenderPipeline(&desc);
		return pipeline;
	}

	// ---- Command lists

	UploadChunkPtr WebGPUDevice::AcquireChunk(uint64_t size)
	{
		constexpr uint64_t ChunkSize = 1024 * 1024;   // (4,096 draws' constants)
		if (size > ChunkSize)
		{
			UploadChunkPtr chunk = std::make_unique<UploadChunk>();
			chunk->Id = m_NextChunkId++;
			chunk->Size = (size + 255) & ~255ull;
			wgpu::BufferDescriptor desc = {};
			desc.label = "large upload";
			desc.size = chunk->Size;
			desc.usage = wgpu::BufferUsage::MapWrite | wgpu::BufferUsage::CopySrc;
			desc.mappedAtCreation = true;
			chunk->Buffer = m_Device.CreateBuffer(&desc);
			chunk->Mapped = chunk->Buffer ? (uint8_t*)chunk->Buffer.GetMappedRange(0, (size_t)chunk->Size) : nullptr;
			if (chunk->Mapped)
			{
				return chunk;
			}
			Log::GetLogger()->warn("RHI WebGPU: no mapped memory for an upload of {0} bytes: copied by the queue", size);
		}
		for (size_t i = 0; i < m_FreeChunks.size(); i++)
		{
			if (m_FreeChunks[i]->Size >= size)
			{
				UploadChunkPtr chunk = std::move(m_FreeChunks[i]);
				m_FreeChunks.erase(m_FreeChunks.begin() + i);
				chunk->Used = 0;
				return chunk;
			}
		}
		UploadChunkPtr chunk = std::make_unique<UploadChunk>();
		chunk->Id = m_NextChunkId++;
		chunk->Size = std::max((size + 255) & ~255ull, ChunkSize);
		chunk->Data.resize((size_t)chunk->Size);
		wgpu::BufferDescriptor desc = {};
		desc.label = "uploads";
		desc.size = chunk->Size;
		desc.usage = wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::Uniform;
		chunk->Buffer = m_Device.CreateBuffer(&desc);
		return chunk;
	}

	void WebGPUDevice::ReleaseChunk(UploadChunkPtr chunk)
	{
		constexpr uint64_t LargestKept = 1024 * 1024;   // (a big texture's upload: its memory isn't kept, and it never holds constants others wait for)
		if (!chunk->Mapped && chunk->Size <= LargestKept)
		{
			m_FreeChunks.push_back(std::move(chunk));
			return;
		}
		for (auto it = m_ConstantsGroups.begin(); it != m_ConstantsGroups.end();)
		{
			it = it->first.second == chunk->Id ? m_ConstantsGroups.erase(it) : std::next(it);
		}
	}

	wgpu::Buffer WebGPUDevice::AcquireStaging(uint64_t size)
	{
		for (size_t i = 0; i < m_FreeStaging.size(); i++)
		{
			if (m_FreeStaging[i].first == size)
			{
				wgpu::Buffer buffer = m_FreeStaging[i].second;
				m_FreeStaging.erase(m_FreeStaging.begin() + i);
				return buffer;
			}
		}
		wgpu::BufferDescriptor desc = {};
		desc.label = "readback";
		desc.size = size;
		desc.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
		return m_Device.CreateBuffer(&desc);
	}

	CommandListHandle WebGPUDevice::CreateCommandList(const CommandListParameters& params) { return new WebGPUCommandList(*this, params); }

	uint64_t WebGPUDevice::ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue)
	{
		for (WebGPUBuffer* mapped : *m_Mapped)
		{
			SendMapped(*mapped);
			if (mapped->Sent.empty())
			{
				mapped->Sent = mapped->Shadow;
			}
		}
		std::vector<wgpu::CommandBuffer> buffers;
		for (size_t i = 0; i < numCommandLists; i++)
		{
			WebGPUCommandList* list = static_cast<WebGPUCommandList*>(commandLists[i]);
			for (const UploadChunkPtr& chunk : list->Chunks)
			{
				if (chunk->Mapped)
				{
					chunk->Buffer.Unmap(); // (written in place)
				}
				else if (chunk->Used > 0)
				{
					m_Queue.WriteBuffer(chunk->Buffer, 0, chunk->Data.data(), (size_t)((chunk->Used + 3) & ~3ull));
				}
			}
			if (list->Commands)
			{
				buffers.push_back(std::move(list->Commands));
			}
			list->Commands = nullptr;
		}
		m_Queue.Submit(buffers.size(), buffers.data());
		const uint64_t submission = ++m_Submissions;
		for (size_t i = 0; i < numCommandLists; i++)
		{
			WebGPUCommandList* list = static_cast<WebGPUCommandList*>(commandLists[i]);
			for (UploadChunkPtr& chunk : list->Chunks)
			{
				ReleaseChunk(std::move(chunk));
			}
			list->Chunks.clear();
			for (Readback& readback : list->Readbacks)
			{
				WebGPUBuffer* dest = static_cast<WebGPUBuffer*>(readback.Dest.Get());
				m_ReadbacksOnTheirWay.insert(submission);
				dest->LastReadback = readback.Staging.MapAsync(wgpu::MapMode::Read, 0, (size_t)readback.Size, wgpu::CallbackMode::AllowProcessEvents,
					[this, readback, submission](wgpu::MapAsyncStatus status, wgpu::StringView)
					{
						WebGPUBuffer* dest = static_cast<WebGPUBuffer*>(readback.Dest.Get());
						dest->PendingReadbacks--;
						m_ReadbacksOnTheirWay.erase(m_ReadbacksOnTheirWay.find(submission));
						if (status == wgpu::MapAsyncStatus::Success)
						{
							memcpy(dest->Shadow.data(), readback.Staging.GetConstMappedRange(0, (size_t)readback.Size), (size_t)readback.Size);
							readback.Staging.Unmap();
							m_FreeStaging.emplace_back(readback.Size, readback.Staging);
						}
					});
			}
			list->Readbacks.clear();
		}
		return submission;
	}
}
