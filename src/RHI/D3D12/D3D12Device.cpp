#include "RHI/D3D12/D3D12CommandList.h"
#include "RHI/DeviceLost.h"
#include "RHI/GpuSpeed.h"

#include "RHI/D3D12/D3D12BuiltinShaders.h"
#include "RHI/GpuFeatures.h"

#include "Core/CpuStats.h"
#include "Core/Log.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <set>


namespace RHI::D3D12
{
	static D3D12Device* s_Device = nullptr;

	// (DirectX 12's binding tier 2 allows a million in the heap; the sets of a big scene take tens of thousands)
	static constexpr uint32_t ShaderDescriptors = 256 * 1024;
	// Uploads the GPU hasn't read yet, at most (loading a scene: the CPU waits for the oldest past it), and memory kept for the next ones
	static constexpr uint64_t MaxPendingChunkBytes = 256ull * 1024 * 1024;
	static constexpr uint64_t MaxFreeChunkBytes = 64ull * 1024 * 1024;
	static constexpr uint64_t LargestKeptChunk = 4ull * 1024 * 1024;

	D3D12Device* GetBackendDevice() { return s_Device; }

	void NotYet(const char* what, const char* phase)
	{
		static std::mutex s_Mutex;
		static std::set<std::string> s_Logged;
		std::lock_guard<std::mutex> lock(s_Mutex);
		if (s_Logged.insert(what).second)
		{
			Log::GetLogger()->error("RHI DirectX 12: {0}: not yet (docs/rendering/RHI_Plan.html, {1})", what, phase);
		}
	}

	// ---- The GPUs

	static const char* GetFeatureLevelName(D3D_FEATURE_LEVEL level)
	{
		switch (level)
		{
		case D3D_FEATURE_LEVEL_12_2: return "12_2";
		case D3D_FEATURE_LEVEL_12_1: return "12_1";
		case D3D_FEATURE_LEVEL_12_0: return "12_0";
		case D3D_FEATURE_LEVEL_11_1: return "11_1";
		default: return "11_0";
		}
	}

	static D3D_FEATURE_LEVEL GetFeatureLevel(ID3D12Device* device)
	{
		const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_2 };
		D3D12_FEATURE_DATA_FEATURE_LEVELS data = { (UINT)std::size(levels), levels, D3D_FEATURE_LEVEL_11_0 };
		if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &data, sizeof(data))))
		{
			data.NumFeatureLevels--; // (a Windows from before 12_2)
			device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &data, sizeof(data));
		}
		return data.MaxSupportedFeatureLevel;
	}

	static bool HasShaderModel(ID3D12Device* device, D3D_SHADER_MODEL model)
	{
		D3D12_FEATURE_DATA_SHADER_MODEL data = { model };
		return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &data, sizeof(data))) && data.HighestShaderModel >= model;
	}

	static GpuDescription Describe(IDXGIAdapter1* adapter, ComPtr<ID3D12Device>& device)
	{
		DXGI_ADAPTER_DESC1 desc = {};
		adapter->GetDesc1(&desc);
		GpuDescription gpu;
		gpu.Name = ToUtf8(desc.Description);
		gpu.API = "DirectX 12";
		gpu.Memory = desc.DedicatedVideoMemory;
		gpu.Kind = desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE ? GpuKind::Software : GpuKind::Discrete;
		LARGE_INTEGER driver = {};
		if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver)))
		{
			gpu.Driver = std::to_string(driver.QuadPart);
		}
		if (FAILED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))))
		{
			gpu.Missing.push_back("DirectX 12");
			return gpu;
		}
		D3D12_FEATURE_DATA_ARCHITECTURE architecture = {};
		if (gpu.Kind != GpuKind::Software && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &architecture, sizeof(architecture))) && architecture.UMA)
		{
			gpu.Kind = GpuKind::Integrated;
			gpu.Memory = std::max<uint64_t>(gpu.Memory, desc.SharedSystemMemory);
		}
		const D3D_FEATURE_LEVEL level = GetFeatureLevel(device.Get());
		gpu.API += std::string(" (feature level ") + GetFeatureLevelName(level) + ")";
		if (level < D3D_FEATURE_LEVEL_12_0)
		{
			gpu.Missing.push_back("DirectX 12's feature level 12_0");
		}
		if (!HasShaderModel(device.Get(), D3D_SHADER_MODEL_6_5))
		{
			gpu.Missing.push_back("shader model 6.5 (a newer driver may have it)");
		}
		ComPtr<ID3D12Device5> device5;
		D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
		if (FAILED(device.As(&device5)) || FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options))))
		{
			gpu.Missing.push_back("a newer Windows (10, version 1809)");
		}
		gpu.RayTracing = options.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1;
		return gpu;
	}

	// The GPUs found, and a device of each. An application looks for one before it opens its window and makes its device after that;
	// DirectX 12 has one device per GPU, and gives it out again as long as somebody has it: kept from the first look to the device's
	// making, the driver starts once instead of three times (0.15 s each)
	struct FoundGpus
	{
		std::vector<ComPtr<IDXGIAdapter1>> Adapters;
		std::vector<ComPtr<ID3D12Device>> Devices;
		std::vector<GpuDescription> Descriptions;
	};

	static FoundGpus LookForGpus()
	{
		FoundGpus found;
		ComPtr<IDXGIFactory4> factory;
		if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))))
		{
			return found;
		}
		ComPtr<IDXGIAdapter1> adapter;
		for (UINT i = 0; factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; i++)
		{
			ComPtr<ID3D12Device> device;
			found.Descriptions.push_back(Describe(adapter.Get(), device));
			found.Adapters.push_back(adapter);
			found.Devices.push_back(device);
		}
		return found;
	}

	static std::unique_ptr<FoundGpus>& GetKeptGpus()
	{
		// (Never destroyed at the process's end: DirectX 12's libraries may be gone by then)
		static std::unique_ptr<FoundGpus>* s_Kept = new std::unique_ptr<FoundGpus>();
		return *s_Kept;
	}

	static bool s_PretendMissing = false;

	void PretendMissing()
	{
		s_PretendMissing = true;
	}

	std::vector<GpuDescription> ListGpus()
	{
		if (s_PretendMissing)
		{
			return {};
		}
		if (s_Device)
		{
			return LookForGpus().Descriptions; // (its device is made already: nothing to keep them for)
		}
		GetKeptGpus() = std::make_unique<FoundGpus>(LookForGpus());
		return GetKeptGpus()->Descriptions;
	}

	// ---- The device

	Device* CreateDevice(const DeviceDesc& desc)
	{
		D3D12Device* device = new D3D12Device();
		if (device->Init(desc))
		{
			return device;
		}
		delete device;
		return nullptr;
	}

	uint64_t GetErrorCount(Device* device) { return static_cast<D3D12Device*>(device)->GetErrorCount(); }

	bool D3D12Device::Init(const DeviceDesc& desc)
	{
		if (desc.EnableValidation)
		{
			// (Before any device is made: turned on later, it would remove those there are)
			GetKeptGpus() = nullptr;
			ComPtr<ID3D12Debug> debug;
			if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
			{
				debug->EnableDebugLayer();
				// Asked for by the environment, as it makes each draw many times slower: the GPU checks too, what descriptors show
				// while a shader reads them, and the states of what they show
				ComPtr<ID3D12Debug1> debug1;
				size_t length = 0;
				if (getenv_s(&length, nullptr, 0, "MORAVA_D3D12_GPU_VALIDATION") == 0 && length > 0 && SUCCEEDED(debug.As(&debug1)))
				{
					debug1->SetEnableGPUBasedValidation(TRUE);
					Log::GetLogger()->info("RHI DirectX 12: GPU-based validation on (MORAVA_D3D12_GPU_VALIDATION)");
				}
			}
			else
			{
				Log::GetLogger()->warn("RHI DirectX 12: no debug layer (Windows' optional feature \"Graphics Tools\"): nothing is checked");
			}
		}
		// DirectX's record of what the GPU was doing when it is lost (LogLostWork): a setting for the devices made after it
		ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> record;
		if ((desc.EnableValidation || desc.RecordLostWork) && SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&record))))
		{
			record->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
			record->SetBreadcrumbContextEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
			record->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
		}
		const std::unique_ptr<FoundGpus> found = GetKeptGpus() ? std::move(GetKeptGpus()) : std::make_unique<FoundGpus>(LookForGpus());
		std::vector<GpuDescription> gpus = found->Descriptions;
		AddGpuSpeeds(gpus);
		const std::vector<ComPtr<IDXGIAdapter1>>& adapters = found->Adapters;
		const GpuChoice choice = ChooseGpu(gpus, GetAskedGpu());
		SetGpus(gpus, choice);
		if (choice.Index < 0)
		{
			Log::GetLogger()->error("RHI DirectX 12: no GPU found that can run the engine");
			return false;
		}
		IDXGIAdapter1* adapter = adapters[choice.Index].Get();
		if (!CreateNative(adapter, desc.EnableValidation))
		{
			return false;
		}
		s_Device = this;
		m_FramesInFlight = std::clamp(desc.FramesInFlight, 1u, MaxFramesInFlight);

		DXGI_ADAPTER_DESC1 adapterDesc = {};
		adapter->GetDesc1(&adapterDesc);
		m_Info.Name = gpus[choice.Index].Name;
		m_Info.Vendor = GetGpuVendor(adapterDesc.VendorId);
		LARGE_INTEGER driver = {};
		if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver)))
		{
			m_Info.Driver = GetDriverVersion(std::to_string(HIWORD(driver.HighPart)) + "." + std::to_string(LOWORD(driver.HighPart)) + "." +
				std::to_string(HIWORD(driver.LowPart)) + "." + std::to_string(LOWORD(driver.LowPart)), m_Info.Vendor);
		}
		m_Info.GraphicsAPI = RHI::GraphicsAPI::D3D12;
		m_Info.APIName = "DirectX 12";
		m_Info.NativeAPI = gpus[choice.Index].API;
		m_Info.Discrete = gpus[choice.Index].Kind == GpuKind::Discrete;

		m_RayTracing = !IsSwitchedOff(Feature::RayQuery) && gpus[choice.Index].RayTracing;

		m_Limits.MaxTextureDimension2D = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
		m_Limits.MaxTextureArrayLayers = D3D12_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION;
		m_Limits.MaxBindingLayouts = MaxBindingLayouts;
		// (Binding tier 2, which feature level 12_0 has: as many textures as the heap holds, tier 3 of the rest too)
		m_Limits.MaxSampledTexturesPerStage = ShaderDescriptors;
		m_Limits.MaxSamplersPerStage = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
		m_Limits.MaxStorageBuffersPerStage = D3D12_UAV_SLOT_COUNT;
		m_Limits.MaxStorageTexturesPerStage = D3D12_UAV_SLOT_COUNT;
		m_Limits.MaxConstantBuffersPerStage = D3D12_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
		m_Limits.MaxConstantBufferBindingSize = D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16;
		m_Limits.MaxStorageBufferBindingSize = 1ull << 31;
		m_Limits.ConstantBufferOffsetAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
		m_Limits.StorageBufferOffsetAlignment = D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT;
		m_Limits.MaxRenderTargets = D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT;
		m_Limits.MaxComputeThreadGroupSizeX = D3D12_CS_THREAD_GROUP_MAX_X;
		m_Limits.MaxComputeThreadGroupSizeY = D3D12_CS_THREAD_GROUP_MAX_Y;
		m_Limits.MaxComputeThreadGroupSizeZ = D3D12_CS_THREAD_GROUP_MAX_Z;
		m_Limits.MaxComputeThreadsPerGroup = D3D12_CS_THREAD_GROUP_MAX_THREADS_PER_GROUP;
		m_Limits.MaxComputeSharedMemorySize = D3D12_CS_TGSM_REGISTER_COUNT * 4;
		FillFormatSupport();

		D3D12_FEATURE_DATA_D3D12_OPTIONS18 options18 = {};
		m_HasReadOnlyPassFlags = SUCCEEDED(m_Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS18, &options18, sizeof(options18))) && options18.RenderPassesValid;
		m_Queue->GetTimestampFrequency(&m_TimestampFrequency);
		const bool isReady = m_ShaderHeap.Create(m_Device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, ShaderDescriptors, true) &&
			m_ViewHeap.Create(m_Device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4096, false) &&
			m_Targets.Create(m_Device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 4096, false) &&
			m_DepthTargets.Create(m_Device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1024, false) &&
			m_SamplerTables.Create(m_Device.Get()) &&
			m_Timers.Create(*this, D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 4096, sizeof(uint64_t), "timer queries") &&
			m_Statistics.Create(*this, D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS, 256, sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS), "pipeline statistics queries");
		if (!isReady)
		{
			return false;
		}
		Log::GetLogger()->info("RHI DirectX 12: {0}, {1} (driver {2}){3}", m_Info.Name, m_Info.NativeAPI, m_Info.Driver, m_Messages ? "; its debug layer checks" : "");
		if (desc.WindowHandle)
		{
			m_Swapchain = std::make_unique<D3D12Swapchain>(*this, desc.Swapchain);
			return m_Swapchain->Create(adapter, desc.WindowHandle);
		}
		return true;
	}

	bool D3D12Device::CreateNative(IDXGIAdapter1* adapter, bool validation)
	{
		HRESULT result = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&m_Device));
		if (FAILED(result))
		{
			Log::GetLogger()->error("RHI DirectX 12: no device: 0x{0:08x}", (uint32_t)result);
			return false;
		}
		if (validation && SUCCEEDED(m_Device.As(&m_Messages)))
		{
			// Targets aren't made for the one color they are cleared to: slower clears on some GPUs, not wrong ones
			D3D12_MESSAGE_ID denied[] = { D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE, D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE };
			D3D12_MESSAGE_SEVERITY quiet[] = { D3D12_MESSAGE_SEVERITY_INFO, D3D12_MESSAGE_SEVERITY_MESSAGE };
			D3D12_INFO_QUEUE_FILTER filter = {};
			filter.DenyList.NumIDs = (UINT)std::size(denied);
			filter.DenyList.pIDList = denied;
			filter.DenyList.NumSeverities = (UINT)std::size(quiet);
			filter.DenyList.pSeverityList = quiet;
			m_Messages->PushStorageFilter(&filter);
		}
		D3D12_COMMAND_QUEUE_DESC queueDesc = {};
		queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
		D3D12MA::ALLOCATOR_DESC allocatorDesc = {};
		allocatorDesc.pDevice = m_Device.Get();
		allocatorDesc.pAdapter = adapter;
		allocatorDesc.Flags = static_cast<D3D12MA::ALLOCATOR_FLAGS>(D3D12MA_RECOMMENDED_ALLOCATOR_FLAGS);
		if (FAILED(result = m_Device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_Queue))) ||
			FAILED(result = m_Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_Fence))) ||
			FAILED(result = D3D12MA::CreateAllocator(&allocatorDesc, &m_Allocator)))
		{
			Log::GetLogger()->error("RHI DirectX 12: the device's queue, fence or memory allocator not made: 0x{0:08x}", (uint32_t)result);
			return false;
		}
		return true;
	}

	D3D12Device::~D3D12Device()
	{
		if (m_Queue && m_Fence)
		{
			WaitForIdle();
		}
		m_PendingWrites.clear();
		m_Swapchain = nullptr;
		m_Timers.Destroy();
		m_Statistics.Destroy();
		m_FreeChunks.clear();
		m_FreeRecordings.clear();
		m_Compactions.Clear();
		m_AccelStructHeap.Clear();
		m_RootLayouts.Clear();
		PollMessages();
		if (s_Device == this)
		{
			s_Device = nullptr;
			// A resource somebody still holds is left to the process's end, and so is the memory it is in
			if (m_Allocator)
			{
				D3D12MA::TotalStatistics statistics = {};
				m_Allocator->CalculateStatistics(&statistics);
				if (statistics.Total.Stats.AllocationCount > 0)
				{
					Log::GetLogger()->info("RHI DirectX 12: {0} buffers and textures were still held when the device was destroyed", statistics.Total.Stats.AllocationCount);
					m_Allocator.Detach();
				}
			}
		}
	}

	// Why the device is gone, as DirectX says it
	static const char* GetRemovedReason(HRESULT reason)
	{
		switch (reason)
		{
			case DXGI_ERROR_DEVICE_HUNG:           return "hung: work that never ended or took longer than Windows allows (2 s)";
			case DXGI_ERROR_DEVICE_REMOVED:        return "removed: the GPU is gone, or its driver was updated or turned off";
			case DXGI_ERROR_DEVICE_RESET:          return "reset: a command was wrong";
			case DXGI_ERROR_DRIVER_INTERNAL_ERROR: return "a fault in the driver";
			case DXGI_ERROR_INVALID_CALL:          return "a call that isn't allowed";
			default:                               return "no known reason";
		}
	}

	// DirectX's record of a lost device (DRED): the command lists the GPU had begun and not finished, how far it came in each,
	// and what was at the address it couldn't read. It is on for debug layer runs and for a game started again after a lost GPU
	void D3D12Device::LogLostWork()
	{
		ComPtr<ID3D12DeviceRemovedExtendedData1> record;
		D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 breadcrumbs = {};
		D3D12_DRED_PAGE_FAULT_OUTPUT1 fault = {};
		if (FAILED(m_Device.As(&record)) || FAILED(record->GetAutoBreadcrumbsOutput1(&breadcrumbs)))
		{
			Log::GetLogger()->info("RHI DirectX 12: no record of what the GPU was doing");
			return;
		}
		int lists = 0;
		for (const D3D12_AUTO_BREADCRUMB_NODE1* node = breadcrumbs.pHeadAutoBreadcrumbNode; node && lists < 16; node = node->pNext)
		{
			const UINT32 done = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
			if (done == 0 || done >= node->BreadcrumbCount)
			{
				continue; // (not begun, or finished)
			}
			lists++;
			// The engine's passes around the place (BeginMarker): the last one begun
			std::string pass;
			for (UINT32 i = 0; i < node->BreadcrumbContextsCount; i++)
			{
				const D3D12_DRED_BREADCRUMB_CONTEXT& context = node->pBreadcrumbContexts[i];
				if (context.BreadcrumbIndex <= done && context.pContextString)
				{
					pass = ToUtf8(context.pContextString);
				}
			}
			Log::GetLogger()->critical("RHI DirectX 12: the GPU had begun '{0}': {1} of {2} commands done, the next one of kind {3} (D3D12_AUTO_BREADCRUMB_OP){4}",
				node->pCommandListDebugNameW ? ToUtf8(node->pCommandListDebugNameW) : std::string("a command list"), done, node->BreadcrumbCount,
				(int)node->pCommandHistory[done], pass.empty() ? std::string() : ", in '" + pass + "'");
		}
		if (SUCCEEDED(record->GetPageFaultAllocationOutput1(&fault)) && fault.PageFaultVA != 0)
		{
			Log::GetLogger()->critical("RHI DirectX 12: the GPU read or wrote at 0x{0:x}, where nothing is (any more)", fault.PageFaultVA);
			const auto list = [](const D3D12_DRED_ALLOCATION_NODE1* node, const char* what)
			{
				for (int count = 0; node && count < 16; node = node->pNext, count++)
				{
					Log::GetLogger()->critical("  {0}: '{1}' (kind {2})", what, node->ObjectNameW ? ToUtf8(node->ObjectNameW) : std::string("no name"), (int)node->AllocationType);
				}
			};
			list(fault.pHeadExistingAllocationNode, "there now");
			list(fault.pHeadRecentFreedAllocationNode, "freed not long ago");
		}
	}

	void D3D12Device::LoseForTest()
	{
		ComPtr<ID3D12Device5> device;
		if (SUCCEEDED(m_Device.As(&device)))
		{
			device->RemoveDevice();
		}
	}

	bool D3D12Device::CheckResult(HRESULT result, const char* what)
	{
		if (SUCCEEDED(result) || m_IsLost)
		{
			return SUCCEEDED(result);
		}
		PollMessages();
		const HRESULT reason = m_Device->GetDeviceRemovedReason();
		if (FAILED(reason))
		{
			m_IsLost = true;
			char text[160];
			snprintf(text, sizeof(text), "DirectX 12, %s: 0x%08x, %s", what, (uint32_t)reason, GetRemovedReason(reason));
			ReportDeviceLost(text);
			LogLostWork();
		}
		else
		{
			Log::GetLogger()->error("RHI DirectX 12: {0} failed: 0x{1:08x}", what, (uint32_t)result);
		}
		return false;
	}

	void D3D12Device::PollMessages()
	{
		if (!m_Messages)
		{
			return;
		}
		std::lock_guard<std::mutex> lock(m_MessagesMutex);
		const UINT64 count = m_Messages->GetNumStoredMessagesAllowedByRetrievalFilter();
		std::vector<uint8_t> bytes;
		for (UINT64 i = 0; i < count; i++)
		{
			SIZE_T size = 0;
			m_Messages->GetMessage(i, nullptr, &size);
			bytes.resize(size);
			D3D12_MESSAGE* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
			if (size == 0 || FAILED(m_Messages->GetMessage(i, message, &size)))
			{
				continue;
			}
			if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) // (corruption: 0)
			{
				m_Errors++;
				Log::GetLogger()->error("DirectX 12 ({0}): {1}", (int)message->ID, message->pDescription);
			}
			else
			{
				Log::GetLogger()->warn("DirectX 12 ({0}): {1}", (int)message->ID, message->pDescription);
			}
		}
		m_Messages->ClearStoredMessages();
	}

	bool D3D12Device::HasFeature(Feature feature) const
	{
		switch (feature)
		{
		case Feature::TimerQueries:
		case Feature::TextureCompressionBC:
		case Feature::DepthClamp:
		case Feature::WireframeFill:
		case Feature::DrawConstants:
		case Feature::MultiDrawIndirect:
		case Feature::TextureCubeArray:
		case Feature::PipelineStatistics:
		case Feature::BindlessResources:
		case Feature::StorageTextureReadWrite: // (feature level 12_0)
			return true;
		case Feature::Float32Filter:
			return (GetFormatSupport(Format::RGBA32_FLOAT) & (FormatSupport::ShaderSample | FormatSupport::Blendable)) == (FormatSupport::ShaderSample | FormatSupport::Blendable);
		case Feature::RayQuery:
		case Feature::RayTracingAccelStruct:
			return m_RayTracing;
		default:
			return false; // (wide lines and buffer addresses in shaders: DirectX 12 has none)
		}
	}

	void D3D12Device::FillFormatSupport()
	{
		m_FormatSupport.assign((size_t)Format::COUNT, FormatSupport::None);
		for (size_t i = 1; i < (size_t)Format::COUNT; i++)
		{
			const FormatMapping& mapping = ConvertFormat((Format)i);
			const bool isDepth = GetFormatInfo((Format)i).HasDepth;
			auto query = [&](DXGI_FORMAT format)
			{
				D3D12_FEATURE_DATA_FORMAT_SUPPORT data = { format };
				return SUCCEEDED(m_Device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &data, sizeof(data))) ? data : D3D12_FEATURE_DATA_FORMAT_SUPPORT{};
			};
			const D3D12_FEATURE_DATA_FORMAT_SUPPORT shader = query(mapping.Shader), target = query(mapping.Target), storage = query(GetStorageFormat((Format)i));
			FormatSupport& support = m_FormatSupport[i];
			auto add = [&](bool has, FormatSupport what) { support |= has ? what : FormatSupport::None; };
			add(shader.Support1 & D3D12_FORMAT_SUPPORT1_BUFFER, FormatSupport::Buffer);
			add(shader.Support1 & D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER, FormatSupport::VertexBuffer);
			add(shader.Support1 & D3D12_FORMAT_SUPPORT1_IA_INDEX_BUFFER, FormatSupport::IndexBuffer);
			add(target.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D, FormatSupport::Texture);
			add(shader.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_LOAD, FormatSupport::ShaderLoad);
			add(shader.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE, FormatSupport::ShaderSample);
			add(target.Support1 & D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL, FormatSupport::DepthStencil);
			add(!isDepth && (target.Support1 & D3D12_FORMAT_SUPPORT1_RENDER_TARGET), FormatSupport::RenderTarget);
			add(!isDepth && (target.Support1 & D3D12_FORMAT_SUPPORT1_BLENDABLE), FormatSupport::Blendable);
			if (!isDepth && (storage.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW))
			{
				add(storage.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD, FormatSupport::ShaderStorageLoad);
				add(storage.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE, FormatSupport::ShaderStorageStore);
				add(storage.Support2 & D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_ADD, FormatSupport::ShaderAtomic);
			}
		}
	}

	// ---- Submissions

	uint64_t D3D12Device::GetCompletedSubmission()
	{
		const uint64_t value = m_Fence->GetCompletedValue();
		if (value == ~0ull) // (the device is lost: nothing more is done, nothing is waited for)
		{
			CheckResult(DXGI_ERROR_DEVICE_REMOVED, "a fence");
		}
		return value;
	}

	void D3D12Device::WaitForSubmission(uint64_t submission)
	{
		if (GetCompletedSubmission() < submission)
		{
			CheckResult(m_Fence->SetEventOnCompletion(submission, nullptr), "waiting for the GPU"); // (null: returns when it is reached)
		}
	}

	void D3D12Device::SignalPresent()
	{
		std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
		m_LastSubmission++;
		CheckResult(m_Queue->Signal(m_Fence.Get(), m_LastSubmission), "a present's number");
	}

	RecordingPtr D3D12Device::AcquireRecording()
	{
		RecordingPtr recording;
		auto takeFree = [&]()
		{
			std::lock_guard<std::mutex> lock(m_PoolMutex);
			if (!m_FreeRecordings.empty())
			{
				recording = std::move(m_FreeRecordings.back());
				m_FreeRecordings.pop_back();
			}
			return recording != nullptr;
		};
		if (!takeFree())
		{
			Retire(); // (loading makes hundreds between two frames: the GPU is done with most of them by now)
			takeFree();
		}
		if (recording)
		{
			CheckResult(recording->Allocator->Reset(), "a command allocator's reset");
			CheckResult(recording->List->Reset(recording->Allocator.Get(), nullptr), "a command list's reset");
			return recording;
		}
		recording = std::make_unique<Recording>();
		if (!CheckResult(m_Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&recording->Allocator)), "a command allocator") ||
			!CheckResult(m_Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, recording->Allocator.Get(), nullptr, IID_PPV_ARGS(&recording->List)), "a command list"))
		{
			Log::GetLogger()->critical("RHI DirectX 12: no command list can be made: the application ends");
			std::exit(EXIT_FAILURE);
		}
		return recording;
	}

	UploadChunkPtr D3D12Device::AcquireChunk(uint64_t size, uint64_t preferred)
	{
		{
			// (The smallest that is enough)
			std::lock_guard<std::mutex> lock(m_PoolMutex);
			auto best = m_FreeChunks.end();
			for (auto it = m_FreeChunks.begin(); it != m_FreeChunks.end(); ++it)
			{
				if ((*it)->Size >= size && (best == m_FreeChunks.end() || (*it)->Size < (*best)->Size))
				{
					best = it;
				}
			}
			if (best != m_FreeChunks.end())
			{
				UploadChunkPtr chunk = std::move(*best);
				m_FreeChunks.erase(best);
				m_FreeChunkBytes -= chunk->Size;
				chunk->Used = 0;
				return chunk;
			}
		}
		UploadChunkPtr chunk = std::make_unique<UploadChunk>();
		chunk->Size = AlignUp<uint64_t>(std::max(size, preferred), 64 * 1024);
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = chunk->Size;
		desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		D3D12MA::ALLOCATION_DESC allocation = {};
		allocation.HeapType = D3D12_HEAP_TYPE_UPLOAD;
		const D3D12_RANGE nothing = {};
		if (!CheckResult(m_Allocator->CreateResource(&allocation, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, &chunk->Allocation, IID_PPV_ARGS(&chunk->Resource)), "upload memory") ||
			!CheckResult(chunk->Resource->Map(0, &nothing, reinterpret_cast<void**>(&chunk->Mapped)), "mapping upload memory"))
		{
			return nullptr;
		}
		SetName(chunk->Resource.Get(), "uploads");
		return chunk;
	}

	// Bytes for memory the GPU reads (CpuAccess::Write) go there after the last submission that reads it. Only a list that reads
	// such a buffer waits for that: a list of writes alone, in the middle of a frame, leaves them for it, and the CPU goes on while
	// the GPU draws the last frame
	void D3D12Device::MakeWrites(D3D12CommandList& list)
	{
		if (m_PendingWrites.empty() && list.m_Writes.empty())
		{
			return;
		}
		uint64_t last = 0;
		if (list.m_Recording)
		{
			auto require = [&](const D3D12Buffer* buffer)
			{
				if (buffer->LastUse > last && list.m_WrittenBuffers.count(const_cast<D3D12Buffer*>(buffer)) > 0)
				{
					last = buffer->LastUse;
				}
			};
			for (const PendingWrite& write : m_PendingWrites)
			{
				require(static_cast<const D3D12Buffer*>(write.Buffer.Get()));
			}
			for (const D3D12CommandList::MappedWrite& write : list.m_Writes)
			{
				require(write.Buffer);
			}
		}
		MakePendingWrites(last);
		const uint64_t completed = GetCompletedSubmission();
		for (const D3D12CommandList::MappedWrite& write : list.m_Writes)
		{
			const uint8_t* bytes = list.m_WrittenBytes.data() + write.Start;
			// (Not before an earlier one of the same buffer: the GPU may have finished with it since MakePendingWrites looked)
			const bool isBehind = std::any_of(m_PendingWrites.begin(), m_PendingWrites.end(), [&](const PendingWrite& pending) { return pending.Buffer.Get() == write.Buffer; });
			if (write.Buffer->LastUse <= completed && !isBehind)
			{
				std::memcpy(write.Buffer->GetMapped() + write.Offset, bytes, write.Size);
			}
			else
			{
				m_PendingWrites.push_back({ BufferHandle(write.Buffer), write.Offset, std::vector<uint8_t>(bytes, bytes + write.Size) });
			}
		}
		list.m_Writes.clear();
		list.m_WrittenBytes.clear();
	}

	void D3D12Device::MakePendingWrites(uint64_t submission)
	{
		if (GetCompletedSubmission() < submission)
		{
			const auto start = std::chrono::steady_clock::now();
			WaitForSubmission(submission);
			CpuStats::Add(CpuStats::StageGpuWait, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), CpuStats::ParentDraw);
		}
		const uint64_t completed = GetCompletedSubmission();
		const auto isMade = [completed](const PendingWrite& write)
		{
			const D3D12Buffer* buffer = static_cast<const D3D12Buffer*>(write.Buffer.Get());
			if (buffer->LastUse > completed)
			{
				return false;
			}
			std::memcpy(buffer->GetMapped() + write.Offset, write.Bytes.data(), write.Bytes.size());
			return true;
		};
		// (In the order they came: a loop, as std::remove_if doesn't promise one)
		size_t left = 0;
		for (size_t i = 0; i < m_PendingWrites.size(); i++)
		{
			if (!isMade(m_PendingWrites[i]))
			{
				if (left != i)
				{
					m_PendingWrites[left] = std::move(m_PendingWrites[i]);
				}
				left++;
			}
		}
		m_PendingWrites.resize(left);
	}

	uint64_t D3D12Device::Execute(D3D12CommandList& list)
	{
		std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
		MakeWrites(list);
		if (list.m_Recording)
		{
			// The barriers from the state each texture is in to the one the list first needs it in
			std::vector<D3D12_RESOURCE_BARRIER> barriers;
			for (auto& [texture, tracked] : list.m_Textures)
			{
				if (m_Swapchain)
				{
					m_Swapchain->OnExecuted(texture);
				}
				const size_t first = barriers.size();
				size_t changed = 0;
				bool isUniform = true, writesAgain = false;
				const uint32_t planes = texture->GetPlanes(), perPlane = (uint32_t)tracked.First.size();
				for (uint32_t i = 0; i < perPlane; i++)
				{
					const D3D12_RESOURCE_STATES before = texture->States[i], after = tracked.First[i];
					if (after == UnknownState)
					{
						continue;
					}
					texture->States[i] = tracked.Current[i];
					if (before == after)
					{
						writesAgain = writesAgain || after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
						continue;
					}
					for (uint32_t plane = 0; plane < planes; plane++)
					{
						D3D12_RESOURCE_BARRIER& barrier = barriers.emplace_back();
						barrier = {};
						barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
						barrier.Transition = { texture->Get(), i + plane * perPlane, before, after };
					}
					isUniform = isUniform && barriers[first].Transition.StateBefore == before && barriers[first].Transition.StateAfter == after;
					changed++;
				}
				if (isUniform && changed == perPlane && barriers.size() - first > 1)
				{
					barriers.resize(first + 1);
					barriers[first].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
				}
				if (writesAgain)
				{
					D3D12_RESOURCE_BARRIER& barrier = barriers.emplace_back();
					barrier = {};
					barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
					barrier.UAV.pResource = texture->Get();
				}
			}
			std::vector<ID3D12CommandList*> native;
			if (!barriers.empty())
			{
				RecordingPtr before = AcquireRecording();
				before->List->ResourceBarrier((UINT)barriers.size(), barriers.data());
				CheckResult(before->List->Close(), "a command list of barriers");
				native.push_back(before->List.Get());
				list.m_Held.Recordings.push_back(std::move(before));
			}
			const bool isGood = CheckResult(list.m_Recording->List->Close(), ("command list '" + list.m_Params.DebugName + "'").c_str());
			native.push_back(list.m_Recording->List.Get());
			list.m_Held.Recordings.push_back(std::move(list.m_Recording));
			if (isGood)
			{
				m_Queue->ExecuteCommandLists((UINT)native.size(), native.data());
			}
			m_LastSubmission++;
			CheckResult(m_Queue->Signal(m_Fence.Get(), m_LastSubmission), "a submission");
			for (D3D12Buffer* buffer : list.m_WrittenBuffers)
			{
				buffer->LastUse = m_LastSubmission;
			}
			for (std::vector<QueryState*>* queries : { &list.m_Timers, &list.m_Statistics })
			{
				for (QueryState* query : *queries)
				{
					query->Submission = m_LastSubmission;
				}
			}
			for (const AccelStructSizesPtr& sizes : list.m_CompactedSizes)
			{
				sizes->Submission = m_LastSubmission;
			}
			for (const UploadChunkPtr& chunk : list.m_Held.Chunks)
			{
				m_PendingChunkBytes += chunk->Size;
			}
		}
		// (Without commands: its references may still be of a recording before it)
		m_Submissions.push_back({ m_LastSubmission, std::exchange(list.m_Held, HeldResources()) });
		list.m_Recording = nullptr;
		list.m_Kept.clear();
		list.m_WrittenBuffers.clear();
		list.m_Timers.clear();
		list.m_Statistics.clear();
		list.m_CompactedSizes.clear();
		while (m_PendingChunkBytes > MaxPendingChunkBytes && !m_Submissions.empty())
		{
			WaitForSubmission(m_Submissions.front().Number);
			Retire();
		}
		PollMessages();
		return m_LastSubmission;
	}

	uint64_t D3D12Device::ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue)
	{
		std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
		for (size_t i = 0; i < numCommandLists; i++)
		{
			D3D12CommandList* list = static_cast<D3D12CommandList*>(commandLists[i]);
			if (list->m_Open)
			{
				Log::GetLogger()->error("RHI DirectX 12: command list '{0}' executed before it is closed", list->m_Params.DebugName);
				list->Close();
			}
			// (Each on its own: the buffers are in COMMON again only between executions, and each list counts on it)
			Execute(*list);
		}
		return m_LastSubmission;
	}

	// What the GPU is done with: used again, or freed
	void D3D12Device::Retire()
	{
		const uint64_t completed = GetCompletedSubmission();
		std::vector<Submission> done;
		{
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			while (!m_Submissions.empty() && m_Submissions.front().Number <= completed)
			{
				if (!m_Submissions.front().Held.Recordings.empty())
				{
					for (const UploadChunkPtr& chunk : m_Submissions.front().Held.Chunks)
					{
						m_PendingChunkBytes -= chunk->Size;
					}
				}
				done.push_back(std::move(m_Submissions.front()));
				m_Submissions.pop_front();
			}
		}
		for (Submission& submission : done)
		{
			for (uint32_t descriptor : submission.Held.ShaderDescriptors)
			{
				m_ShaderHeap.Free(descriptor);
			}
			for (uint32_t descriptor : submission.Held.ViewDescriptors)
			{
				m_ViewHeap.Free(descriptor);
			}
			std::lock_guard<std::mutex> lock(m_PoolMutex);
			for (RecordingPtr& recording : submission.Held.Recordings)
			{
				m_FreeRecordings.push_back(std::move(recording));
			}
			for (UploadChunkPtr& chunk : submission.Held.Chunks)
			{
				if (chunk->Size <= LargestKeptChunk && m_FreeChunkBytes + chunk->Size <= MaxFreeChunkBytes)
				{
					m_FreeChunkBytes += chunk->Size;
					m_FreeChunks.push_back(std::move(chunk));
				}
			}
		}
	}

	void D3D12Device::RunGarbageCollection()
	{
		{
			// (What was submitted since the last call, the present too, is the last frame's)
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			m_SlotSubmissions[GetFrameIndex()] = m_LastSubmission;
			m_FrameNumber++;
		}
		Retire();
		PollMessages();
	}

	double D3D12Device::WaitForFrameSlot()
	{
		const uint64_t submission = m_SlotSubmissions[GetFrameIndex()];
		if (GetCompletedSubmission() >= submission)
		{
			return 0.0;
		}
		const auto start = std::chrono::steady_clock::now();
		WaitForSubmission(submission);
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}

	void D3D12Device::WaitForIdle()
	{
		uint64_t last = 0;
		{
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			last = m_LastSubmission;
		}
		WaitForSubmission(last);
		{
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			MakePendingWrites(0);
		}
		Retire();
		PollMessages();
	}

	// ---- Resources

	TextureHandle D3D12Device::CreateTexture(const TextureDesc& desc)
	{
		if (desc.Width == 0 || desc.Height == 0 || desc.MipLevels == 0 || desc.ArraySize == 0 || desc.Format == Format::UNKNOWN)
		{
			Log::GetLogger()->error("RHI DirectX 12: texture '{0}' of {1} x {2}, {3} mips, {4} slices, format {5}", desc.DebugName, desc.Width, desc.Height, desc.MipLevels, desc.ArraySize,
				GetFormatInfo(desc.Format).Name);
			return nullptr;
		}
		D3D12Texture* texture = new D3D12Texture(desc);
		TextureHandle handle(texture);
		return texture->Create(*this) ? handle : nullptr;
	}

	StagingTextureHandle D3D12Device::CreateStagingTexture(const TextureDesc& desc, CpuAccess cpuAccess)
	{
		if (desc.Width == 0 || desc.Height == 0 || desc.MipLevels == 0 || desc.ArraySize == 0 || cpuAccess == CpuAccess::None)
		{
			Log::GetLogger()->error("RHI DirectX 12: staging texture '{0}' without a size or CPU access", desc.DebugName);
			return nullptr;
		}
		D3D12StagingTexture* texture = new D3D12StagingTexture(desc);
		StagingTextureHandle handle(texture);
		return texture->Create(*this, cpuAccess) ? handle : nullptr;
	}

	void* D3D12Device::MapStagingTexture(StagingTexture* texture, const TextureRegion& region, CpuAccess cpuAccess, size_t* outRowPitch)
	{
		D3D12StagingTexture* staging = static_cast<D3D12StagingTexture*>(texture);
		const D3D12_PLACED_SUBRESOURCE_FOOTPRINT* place = staging ? staging->GetPlace(region.MipLevel, region.ArraySlice) : nullptr;
		if (!place)
		{
			Log::GetLogger()->error("RHI DirectX 12: MapStagingTexture outside staging texture '{0}'", staging ? staging->GetDesc().DebugName : "");
			return nullptr;
		}
		const FormatInfo& info = GetFormatInfo(staging->GetDesc().Format);
		const uint32_t block = std::max<uint32_t>(info.BlockSize, 1u);
		uint8_t* mapped = static_cast<uint8_t*>(MapBuffer(staging->GetBuffer(), cpuAccess));
		if (outRowPitch)
		{
			*outRowPitch = place->Footprint.RowPitch;
		}
		const uint64_t slicePitch = (uint64_t)place->Footprint.RowPitch * ((place->Footprint.Height + block - 1) / block);
		return mapped ? mapped + place->Offset + region.Z * slicePitch + (uint64_t)(region.Y / block) * place->Footprint.RowPitch + (uint64_t)(region.X / block) * info.BytesPerBlock : nullptr;
	}

	BufferHandle D3D12Device::CreateBuffer(const BufferDesc& desc)
	{
		if (desc.ByteSize == 0)
		{
			Log::GetLogger()->error("RHI DirectX 12: buffer '{0}' of 0 bytes", desc.DebugName);
			return nullptr;
		}
		D3D12Buffer* buffer = new D3D12Buffer(desc);
		BufferHandle handle(buffer);
		return buffer->Create(*this) ? handle : nullptr;
	}

	void* D3D12Device::MapBuffer(Buffer* buffer, CpuAccess cpuAccess)
	{
		uint8_t* mapped = buffer ? static_cast<D3D12Buffer*>(buffer)->GetMapped() : nullptr;
		if (!mapped || cpuAccess == CpuAccess::None)
		{
			Log::GetLogger()->error("RHI DirectX 12: MapBuffer of a buffer the CPU has no access to ('{0}')", buffer ? buffer->GetDesc().DebugName : "");
			return nullptr;
		}
		if (cpuAccess == CpuAccess::Write)
		{
			// (The caller's bytes come after the ones written before)
			std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
			if (std::any_of(m_PendingWrites.begin(), m_PendingWrites.end(), [&](const PendingWrite& write) { return write.Buffer.Get() == buffer; }))
			{
				MakePendingWrites(static_cast<D3D12Buffer*>(buffer)->LastUse);
			}
		}
		return mapped;
	}

	ShaderHandle D3D12Device::CreateShader(const ShaderDesc& desc, const void* binary, size_t binarySize)
	{
		if (!binary || binarySize < 4 || std::memcmp(binary, "DXBC", 4) != 0)
		{
			Log::GetLogger()->error("RHI DirectX 12: shader '{0}' isn't DXIL", desc.DebugName);
			return nullptr;
		}
		return new D3D12Shader(desc, binary, binarySize);
	}

	SamplerHandle D3D12Device::CreateSampler(const SamplerDesc& desc) { return new D3D12Sampler(desc); }

	VertexInputLayoutHandle D3D12Device::CreateVertexInputLayout(const VertexAttributeDesc* attributes, uint32_t attributeCount, Shader*)
	{
		return new D3D12VertexInputLayout(attributes, attributeCount);
	}

	// ---- Queries

	EventQueryHandle D3D12Device::CreateEventQuery() { return new D3D12EventQuery(); }

	void D3D12Device::SetEventQuery(EventQuery* query, CommandQueue)
	{
		std::lock_guard<std::recursive_mutex> lock(m_SubmitMutex);
		D3D12EventQuery* event = static_cast<D3D12EventQuery*>(query);
		event->IsSet = true;
		event->Submission = m_LastSubmission;
	}

	bool D3D12Device::PollEventQuery(EventQuery* query)
	{
		const D3D12EventQuery* event = static_cast<const D3D12EventQuery*>(query);
		return event->IsSet && GetCompletedSubmission() >= event->Submission;
	}

	void D3D12Device::WaitEventQuery(EventQuery* query)
	{
		const D3D12EventQuery* event = static_cast<const D3D12EventQuery*>(query);
		if (event->IsSet)
		{
			WaitForSubmission(event->Submission);
		}
	}

	void D3D12Device::ResetEventQuery(EventQuery* query) { static_cast<D3D12EventQuery*>(query)->IsSet = false; }

	TimerQueryHandle D3D12Device::CreateTimerQuery()
	{
		D3D12TimerQuery* query = new D3D12TimerQuery();
		TimerQueryHandle handle(query);
		query->State.First = m_Timers.Allocate(2);
		if (query->State.First == RangeAllocator::None)
		{
			Log::GetLogger()->error("RHI DirectX 12: no more timer queries");
			return nullptr;
		}
		return handle;
	}

	static bool IsDone(D3D12Device& device, const QueryState& state) { return state.Ended && state.Submission != 0 && device.GetCompletedSubmission() >= state.Submission; }

	static void Reset(QueryState& state)
	{
		state.Started = state.Ended = false;
		state.Submission = 0;
	}

	bool D3D12Device::PollTimerQuery(TimerQuery* query) { return IsDone(*this, static_cast<D3D12TimerQuery*>(query)->State); }

	float D3D12Device::GetTimerQueryTime(TimerQuery* query)
	{
		uint64_t times[2] = {};
		std::memcpy(times, m_Timers.GetResult(static_cast<D3D12TimerQuery*>(query)->State.First), sizeof(times));
		return times[1] > times[0] ? (float)((double)(times[1] - times[0]) / (double)m_TimestampFrequency) : 0.0f;
	}

	void D3D12Device::ResetTimerQuery(TimerQuery* query) { Reset(static_cast<D3D12TimerQuery*>(query)->State); }

	PipelineStatisticsQueryHandle D3D12Device::CreatePipelineStatisticsQuery()
	{
		D3D12PipelineStatisticsQuery* query = new D3D12PipelineStatisticsQuery();
		PipelineStatisticsQueryHandle handle(query);
		query->State.First = m_Statistics.Allocate(1);
		if (query->State.First == RangeAllocator::None)
		{
			Log::GetLogger()->error("RHI DirectX 12: no more pipeline statistics queries");
			return nullptr;
		}
		return handle;
	}

	bool D3D12Device::PollPipelineStatisticsQuery(PipelineStatisticsQuery* query, PipelineStatistics& statistics)
	{
		const QueryState& state = static_cast<D3D12PipelineStatisticsQuery*>(query)->State;
		if (!IsDone(*this, state))
		{
			return false;
		}
		D3D12_QUERY_DATA_PIPELINE_STATISTICS data = {};
		std::memcpy(&data, m_Statistics.GetResult(state.First), sizeof(data));
		statistics.InputVertices = data.IAVertices;
		statistics.InputPrimitives = data.IAPrimitives;
		statistics.VertexShaderInvocations = data.VSInvocations;
		statistics.ClippingInvocations = data.CInvocations;
		statistics.ClippingPrimitives = data.CPrimitives;
		statistics.FragmentShaderInvocations = data.PSInvocations;
		return true;
	}

	void D3D12Device::ResetPipelineStatisticsQuery(PipelineStatisticsQuery* query) { Reset(static_cast<D3D12PipelineStatisticsQuery*>(query)->State); }

	// ---- Pipelines and binding

	GraphicsPipelineHandle D3D12Device::CreateGraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& framebufferInfo)
	{
		D3D12GraphicsPipeline* pipeline = new D3D12GraphicsPipeline(desc, framebufferInfo);
		GraphicsPipelineHandle handle(pipeline);
		return pipeline->Create(*this) ? handle : nullptr;
	}

	ComputePipelineHandle D3D12Device::CreateComputePipeline(const ComputePipelineDesc& desc)
	{
		D3D12ComputePipeline* pipeline = new D3D12ComputePipeline(desc);
		ComputePipelineHandle handle(pipeline);
		return pipeline->Create(*this) ? handle : nullptr;
	}

	BindingLayoutHandle D3D12Device::CreateBindingLayout(const BindingLayoutDesc& desc) { return new D3D12BindingLayout(desc); }

	BindingSetHandle D3D12Device::CreateBindingSet(const BindingSetDesc& desc, BindingLayout* layout)
	{
		if (!layout || static_cast<D3D12BindingLayout*>(layout)->IsBindless())
		{
			Log::GetLogger()->error("RHI DirectX 12: a binding set without its layout (a bindless one makes a table: CreateBindlessTable)");
			return nullptr;
		}
		D3D12BindingSet* set = new D3D12BindingSet(desc, static_cast<D3D12BindingLayout*>(layout));
		BindingSetHandle handle(set);
		return set->Create(*this) ? handle : nullptr;
	}

	BindingLayoutHandle D3D12Device::CreateBindlessLayout(const BindlessLayoutDesc& desc)
	{
		if (desc.Type != ResourceType::Texture || desc.MaxCapacity == 0)
		{
			Log::GetLogger()->error("RHI DirectX 12: a bindless layout of something else than textures, or of none");
			return nullptr;
		}
		return new D3D12BindingLayout(desc);
	}

	BindlessTableHandle D3D12Device::CreateBindlessTable(BindingLayout* layout)
	{
		if (!layout || !static_cast<D3D12BindingLayout*>(layout)->IsBindless())
		{
			Log::GetLogger()->error("RHI DirectX 12: a bindless table without its bindless layout");
			return nullptr;
		}
		D3D12BindlessTable* table = new D3D12BindlessTable(static_cast<D3D12BindingLayout*>(layout));
		BindlessTableHandle handle(table);
		return table->Create(*this) ? handle : nullptr;
	}

	void D3D12Device::ResizeBindlessTable(BindlessTable* table, uint32_t newSize, bool)
	{
		if (table && newSize > table->GetCapacity())
		{
			Log::GetLogger()->error("RHI DirectX 12: a bindless table of {0} resized to {1}: its layout's MaxCapacity is its size", table->GetCapacity(), newSize);
		}
	}

	bool D3D12Device::WriteBindlessTable(BindlessTable* table, const BindingSetItem& item)
	{
		return table && static_cast<D3D12BindlessTable*>(table)->Write(*this, item);
	}

	rt::AccelStructHandle D3D12Device::CreateAccelStruct(const rt::AccelStructDesc& desc)
	{
		if (!m_RayTracing)
		{
			Log::GetLogger()->error("RHI DirectX 12: acceleration structure '{0}' without Feature::RayTracingAccelStruct", desc.DebugName);
			return nullptr;
		}
		D3D12AccelStruct* accelStruct = new D3D12AccelStruct(desc);
		rt::AccelStructHandle handle(accelStruct);
		return accelStruct->Create(*this) ? handle : nullptr;
	}

	CommandListHandle D3D12Device::CreateCommandList(const CommandListParameters& params) { return new D3D12CommandList(*this, params); }

	// ---- What the backend draws and reads itself

	ID3D12PipelineState* D3D12Device::GetMipPipeline(DXGI_FORMAT target)
	{
		std::lock_guard<std::mutex> lock(m_BuiltinMutex);
		if (!m_MipRootSignature)
		{
			const D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 };
			D3D12_ROOT_PARAMETER parameter = {};
			parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
			parameter.DescriptorTable = { 1, &range };
			parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
			D3D12_STATIC_SAMPLER_DESC sampler = {};
			sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
			sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
			sampler.MaxLOD = D3D12_FLOAT32_MAX;
			sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
			const D3D12_ROOT_SIGNATURE_DESC desc = { 1, &parameter, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE };
			ComPtr<ID3DBlob> serialized;
			if (!CheckResult(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr), "the mip chain's root signature") ||
				!CheckResult(m_Device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&m_MipRootSignature)), "the mip chain's root signature"))
			{
				return nullptr;
			}
		}
		ComPtr<ID3D12PipelineState>& pipeline = m_MipPipelines[target];
		if (!pipeline)
		{
			D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
			desc.pRootSignature = m_MipRootSignature.Get();
			desc.VS = { s_Mips_VS, sizeof(s_Mips_VS) };
			desc.PS = { s_Mips_PS, sizeof(s_Mips_PS) };
			desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
			desc.SampleMask = ~0u;
			desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
			desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
			desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
			desc.NumRenderTargets = 1;
			desc.RTVFormats[0] = target;
			desc.SampleDesc.Count = 1;
			CheckResult(m_Device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline)), "the mip chain's pipeline");
		}
		return pipeline.Get();
	}

	ID3D12CommandSignature* D3D12Device::GetIndirectSignature(IndirectKind kind)
	{
		std::lock_guard<std::mutex> lock(m_BuiltinMutex);
		ComPtr<ID3D12CommandSignature>& signature = m_IndirectSignatures[kind];
		if (!signature)
		{
			D3D12_INDIRECT_ARGUMENT_DESC argument = {};
			argument.Type = kind == IndirectKind::Draw ? D3D12_INDIRECT_ARGUMENT_TYPE_DRAW : kind == IndirectKind::DrawIndexed ? D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED :
				D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
			// (The RHI's arguments are laid out as the GPU reads them)
			static_assert(sizeof(DrawIndirectArguments) == sizeof(D3D12_DRAW_ARGUMENTS) && sizeof(DrawIndexedIndirectArguments) == sizeof(D3D12_DRAW_INDEXED_ARGUMENTS) &&
				sizeof(DispatchIndirectArguments) == sizeof(D3D12_DISPATCH_ARGUMENTS));
			D3D12_COMMAND_SIGNATURE_DESC desc = {};
			desc.ByteStride = kind == IndirectKind::Draw ? sizeof(D3D12_DRAW_ARGUMENTS) : kind == IndirectKind::DrawIndexed ? sizeof(D3D12_DRAW_INDEXED_ARGUMENTS) : sizeof(D3D12_DISPATCH_ARGUMENTS);
			desc.NumArgumentDescs = 1;
			desc.pArgumentDescs = &argument;
			CheckResult(m_Device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&signature)), "a command signature");
		}
		return signature.Get();
	}
}
