#pragma once

#include "RHICommandList.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>


/**
 * The device: what the GPU can do, the resources made on it, the command lists it executes, the window's swapchain and
 * the frames in flight (NVRHI's names; plan sections 3.1, 3.3 and 3.4). One device per run, of the graphics API chosen at
 * start (--rhi vulkan, --rhi webgpu, --rhi d3d12; Vulkan by default).
 *
 * A frame: Swapchain::BeginFrame (the next back buffer), record command lists, ExecuteCommandList, Swapchain::Present,
 * RunGarbageCollection (frees what was released and no frame in flight uses any more), WaitForFrameSlot (the next frame may
 * write its slot's buffers).
 */
namespace RHI
{
	// The most frames the CPU records ahead of the GPU (Device::GetFramesInFlight is 1 or this): per-frame resources come in
	// this many copies
	constexpr uint32_t MaxFramesInFlight = 2;

	// What the GPU and the backend can do beyond what all of them can (plan section 3.4); the renderer and the quality
	// tiers choose their passes by it (Device::QueryFeatureSupport). GpuFeatures.h says of each what it is used for, whether the
	// renderer needs it, and what it does without it
	enum class Feature : uint8_t
	{
		RayQuery,              // inline ray queries in shaders (Vulkan, DirectX 12 DXR 1.1)
		RayTracingAccelStruct, // acceleration structures (with RayQuery)
		BindlessResources,     // bindless tables of textures indexed in shaders (Vulkan, DirectX 12; not WebGPU)
		BufferDeviceAddress,   // (Vulkan: the one shader using buffer references)
		TimerQueries,          // GPU pass times (WebGPU: an optional feature)
		TextureCompressionBC,  // BC5, BC7 (desktop GPUs; not phones)
		TextureCompressionASTC, // ASTC without HDR (phones, Apple's GPUs; not the desktop's. Only the Vulkan backend has it)
		DepthClamp,            // RasterState::DepthClipEnable false (WebGPU: unclippedDepth)
		WireframeFill,         // RasterFillMode::Wireframe (not WebGPU)
		WideLines,             // GraphicsState::LineWidth above 1 (Vulkan's wideLines; not DirectX 12, WebGPU or MoltenVK)
		DrawConstants,         // native draw constants (push constants, root constants); without (WebGPU): from a constant buffer, inside the backend
		MultiDrawIndirect,
		TextureCubeArray,      // TextureDimension::TextureCubeArray (Vulkan's imageCubeArray; WebGPU core, not its compatibility mode)
		PipelineStatistics,    // PipelineStatisticsQuery (Vulkan's pipelineStatisticsQuery, DirectX 12; not WebGPU)
		StorageTextureReadWrite, // a shader reads and writes the same texture, in more formats than R32 (WebGPU: its second tier of formats)
		Float32Filter,         // R32, RG32 and RGBA32_FLOAT sampled with filters and blended (WebGPU: two optional features; many phones: not)
		ComputeQueue,
		CopyQueue,
		COUNT
	};

	// The limits the renderer must stay within (each backend's own; WebGPU's defaults are the lowest: plan section 8)
	struct Limits
	{
		uint32_t MaxTextureDimension2D = 8192;
		uint32_t MaxTextureArrayLayers = 256;
		uint32_t MaxBindingLayouts = 4;
		uint32_t MaxSampledTexturesPerStage = 16;
		uint32_t MaxSamplersPerStage = 16;
		uint32_t MaxStorageBuffersPerStage = 8;
		uint32_t MaxStorageTexturesPerStage = 4;
		uint32_t MaxConstantBuffersPerStage = 12;
		uint64_t MaxConstantBufferBindingSize = 65536;
		uint64_t MaxStorageBufferBindingSize = 134217728;
		uint32_t ConstantBufferOffsetAlignment = 256;
		uint32_t StorageBufferOffsetAlignment = 256;
		uint32_t MaxRenderTargets = 8;
		uint32_t MaxComputeThreadGroupSizeX = 256;   // threads in a thread group
		uint32_t MaxComputeThreadGroupSizeY = 256;
		uint32_t MaxComputeThreadGroupSizeZ = 64;
		uint32_t MaxComputeThreadsPerGroup = 256;
		uint32_t MaxComputeSharedMemorySize = 16384; // bytes of the thread group's shared memory
		float MaxLineWidth = 1.0f;                   // pixels (Feature::WideLines)
	};

	struct DeviceInfo
	{
		std::string Name;          // the GPU
		std::string Vendor;        // its maker: NVIDIA, AMD, Intel, Apple, ARM, Qualcomm (empty: another)
		std::string Driver;        // its version, as its maker counts: "610.88"; "610.88 (32.0.16.1088)" where Windows' number is known too
		RHI::GraphicsAPI GraphicsAPI = RHI::GraphicsAPI::VULKAN;
		std::string APIName;       // the API the renderer is made for: "Vulkan 1.2", "WebGPU"
		std::string NativeAPI;     // what WebGPU runs on (Vulkan, D3D12, Metal); the backend's own API otherwise (with its version: "Vulkan 1.3.280")
		bool Discrete = true;      // a graphics card (or a Mac's GPU, made for games as one)
	};

	// ---- The window's back buffers

	struct SwapchainDesc
	{
		uint32_t BackBufferWidth = 0;
		uint32_t BackBufferHeight = 0;
		RHI::Format BackBufferFormat = Format::BGRA8_UNORM;
		uint32_t BackBufferCount = 3;
		bool VSyncEnabled = true;  // false: no waiting, without tearing where the GPU can (mailbox), else with it
		bool PreRotation = false;  // who draws into the back buffers turns the picture itself (see Swapchain::GetQuarterTurns)
	};

	// How the back buffers go to the screen (what the device gave for SwapchainDesc::VSyncEnabled)
	enum class PresentMode : uint8_t
	{
		VSync,         // waits for the display's refresh (always there)
		VSyncRelaxed,  // waits, unless a frame is late: then at once, tearing
		Mailbox,       // no waiting, no tearing: the newest frame at the refresh
		Immediate,     // no waiting: may tear
	};

	// The present mode for a window that has these: the one asked for; else with VSync VSync (every window has it), without it
	// Mailbox, or Immediate where that is missing
	inline PresentMode ChoosePresentMode(const std::vector<PresentMode>& available, bool vsync, const std::optional<PresentMode>& asked)
	{
		const auto has = [&](PresentMode mode) { return std::find(available.begin(), available.end(), mode) != available.end(); };
		if (asked && has(*asked))
		{
			return *asked;
		}
		return vsync ? PresentMode::VSync : has(PresentMode::Mailbox) ? PresentMode::Mailbox : has(PresentMode::Immediate) ? PresentMode::Immediate : PresentMode::VSync;
	}

	class Swapchain : public Resource
	{
	public:
		virtual const SwapchainDesc& GetDesc() const = 0;
		// After the window's size changes (a minimized window, 0 x 0: no frames until it is back)
		virtual void ResizeSwapchain(uint32_t width, uint32_t height) = 0;
		// VSync on or off: the swapchain is made again, with the best present mode for it (see ChoosePresentMode)
		virtual void SetVSync(bool enabled) = 0;
		virtual RHI::PresentMode GetPresentMode() const = 0;
		// One present mode in particular, until SetVSync (to compare them: the editor's View menu). One the window doesn't
		// have (see GetPresentModes): the best for its VSync instead
		virtual void SetPresentMode(RHI::PresentMode mode) = 0;
		virtual const std::vector<RHI::PresentMode>& GetPresentModes() const = 0;
		// The next back buffer to render into. False: the swapchain was out of date and is being remade (skip the frame)
		virtual bool BeginFrame() = 0;
		virtual Texture* GetBackBuffer(uint32_t index) = 0;
		virtual uint32_t GetBackBufferCount() const = 0;
		virtual uint32_t GetCurrentBackBufferIndex() const = 0;  // the back buffer wants ResourceStates::Present at Present
		// How many quarter turns clockwise the picture is drawn into the back buffer (0 to 3). Only with SwapchainDesc::PreRotation,
		// and only for a screen that is turned (a phone on its side): its back buffers have the panel's own shape then, width and
		// height swapped for an odd number, while GetDesc's size stays the upright picture's. Else the system turns every frame
		virtual uint32_t GetQuarterTurns() const { return 0; }
		virtual void Present() = 0;
		// The window goes (an app that leaves the screen on Android; between two frames): what is made of it is freed, and
		// BeginFrame returns false until it, or another one, is back. A desktop's window stays: only the Vulkan backend has these
		virtual void ReleaseWindow() {}
		virtual bool SetWindow(void* window) { return true; }
	};

	// ---- Dear ImGui (Vulkan: ImGui's own backend for it; WebGPU, DirectX 12: drawn through the RHI, Editor/RHIImGuiRenderer)

	// How ImGui shows an image (ImGuiRenderer::GetTextureId): its channels as they are, without its alpha (opaque), or its
	// first channel as gray (a depth texture)
	enum class ImGuiImageChannels : uint8_t
	{
		RGBA,
		RGB,
		RedAsGray,
	};

	// The application makes ImGui's context, builds its windows (ImGui::NewFrame ... ImGui::Render) and calls these around
	// it; the renderer brings ImGui's platform backend for the window (GLFW) and draws its triangles
	class ImGuiRenderer
	{
	public:
		virtual ~ImGuiRenderer() = default;
		// window: the GLFWwindow* (DeviceDesc::WindowHandle). Shutdown before the ImGui context is destroyed
		virtual bool Init(void* window) = 0;
		virtual void Shutdown() = 0;
		virtual bool IsInitialized() const = 0;
		// The platform's and the renderer's new frame, before ImGui::NewFrame
		virtual void NewFrame() = 0;
		// ImGui's draw data (after ImGui::Render), recorded into a command list inside a render pass into the back buffer;
		// the list's state is cleared after it
		virtual void Render(CommandList* commandList) = 0;
		// A texture's mip and array slice as ImGui's ImTextureID (0: no UI, the player). Asked for every frame it is shown: an
		// image not asked for in more frames than are in flight is forgotten. The texture is in ShaderResource when the UI is
		// drawn. Sampler null: linear, clamped. (NVRHI's examples: a texture pointer as the ID; here a Vulkan descriptor set,
		// or the renderer's own list of images)
		virtual uint64_t GetTextureId(Texture* texture, Sampler* sampler = nullptr, uint32_t mipLevel = 0, uint32_t arraySlice = 0,
			ImGuiImageChannels channels = ImGuiImageChannels::RGBA) = 0;
	};

	class Device;
	// The ImGui renderer for the device's backend (made by the application that has a user interface: only it links ImGui)
	std::unique_ptr<ImGuiRenderer> CreateImGuiRenderer(Device* device);

	// ---- The device

	struct DeviceDesc
	{
		RHI::GraphicsAPI GraphicsAPI = GraphicsAPI::VULKAN;
		void* WindowHandle = nullptr;    // the GLFWwindow* the swapchain is made for (null: no window, tests and tools)
		SwapchainDesc Swapchain;         // its size and VSync (the format and the count: the backend's choice)
		uint32_t FramesInFlight = 2;
		bool SkipValidation = false;     // Dawn's own checks of each command left out too (a shipped game, --no-validation)
		bool EnableValidation = false;   // Vulkan's validation layers, Dawn's backend validation, D3D12's debug layer
		bool RecordLostWork = false;     // DirectX 12: what the GPU was doing is recorded, for the log if it is lost (EnableValidation: always)
		bool PreferDiscreteGpu = true;
		std::string PipelineCacheFolder; // compiled pipelines are kept here between runs (empty: not kept, as where the driver keeps them itself: Vulkan on a PC, DirectX 12)
	};

	class Device
	{
	public:
		virtual ~Device() = default;

	protected:
		// What the GPU and the backend have, whatever is switched off
		virtual bool HasFeature(Feature feature) const = 0;
		virtual FormatSupport GetFormatSupport(Format format) const = 0;

		ImGuiRenderer* m_ImGuiRenderer = nullptr; // (not owned)

	public:

		virtual RHI::GraphicsAPI GetGraphicsAPI() const = 0;
		virtual const DeviceInfo& GetDeviceInfo() const = 0;
		// What the renderer asks: the GPU has it, and it isn't switched off (--without; GpuFeatures.h)
		bool QueryFeatureSupport(Feature feature) const;
		virtual const RHI::Limits& GetLimits() const = 0;
		FormatSupport QueryFormatSupport(Format format) const;
		// The device's own native objects (ObjectType::VK_Device, VK_PhysicalDevice, VK_Instance, VK_Queue)
		virtual NativeObject GetNativeObject(ObjectType type) = 0;

		virtual Swapchain* GetSwapchain() = 0;  // null without a window
		// The application's ImGui renderer, attached to the device (CreateImGuiRenderer, SetImGuiRenderer): null without a user
		// interface (the player)
		ImGuiRenderer* GetImGuiRenderer() const { return m_ImGuiRenderer; }
		void SetImGuiRenderer(ImGuiRenderer* renderer) { m_ImGuiRenderer = renderer; }

		// ---- Frames in flight
		virtual uint32_t GetFramesInFlight() const = 0;
		virtual uint32_t GetFrameIndex() const = 0;   // 0 .. FramesInFlight - 1: the frame's slot (its own rings, sets)
		virtual uint64_t GetFrameNumber() const = 0;
		// Once a frame: frees the resources released whose frames are done on the GPU
		virtual void RunGarbageCollection() = 0;
		// Once a frame, after RunGarbageCollection and before anything is written for the frame: the CPU waits until the GPU has
		// finished the frame that used this slot last. So it is never more than GetFramesInFlight frames ahead, and the slot's
		// buffers are free. How long it waited (ms)
		virtual double WaitForFrameSlot() = 0;

		// ---- Textures
		virtual TextureHandle CreateTexture(const TextureDesc& desc) = 0;
		virtual StagingTextureHandle CreateStagingTexture(const TextureDesc& desc, CpuAccess cpuAccess) = 0;
		virtual void* MapStagingTexture(StagingTexture* texture, const TextureRegion& region, CpuAccess cpuAccess, size_t* outRowPitch) = 0;
		virtual void UnmapStagingTexture(StagingTexture* texture) = 0;

		// ---- Buffers
		virtual BufferHandle CreateBuffer(const BufferDesc& desc) = 0;
		// A CpuAccess::Read or Write buffer's memory (Vulkan: mapped as long as it lives, unmapping does nothing;
		// WebGPU: mapped for a while). The CPU writes it directly only where no frame in flight reads it (a buffer per
		// frame slot): else CommandList::WriteBuffer
		virtual void* MapBuffer(Buffer* buffer, CpuAccess cpuAccess) = 0;
		virtual void UnmapBuffer(Buffer* buffer) = 0;

		// ---- Shaders, samplers, vertex input
		virtual ShaderHandle CreateShader(const ShaderDesc& desc, const void* binary, size_t binarySize) = 0;
		virtual SamplerHandle CreateSampler(const SamplerDesc& desc) = 0;
		virtual VertexInputLayoutHandle CreateVertexInputLayout(const VertexAttributeDesc* attributes, uint32_t attributeCount, Shader* vertexShader) = 0;

		// ---- Queries
		virtual EventQueryHandle CreateEventQuery() = 0;
		virtual void SetEventQuery(EventQuery* query, CommandQueue queue) = 0;
		virtual bool PollEventQuery(EventQuery* query) = 0;
		virtual void WaitEventQuery(EventQuery* query) = 0;
		virtual void ResetEventQuery(EventQuery* query) = 0;
		virtual TimerQueryHandle CreateTimerQuery() = 0;
		virtual bool PollTimerQuery(TimerQuery* query) = 0;
		virtual float GetTimerQueryTime(TimerQuery* query) = 0;   // seconds
		virtual void ResetTimerQuery(TimerQuery* query) = 0;
		// (Not in NVRHI) Poll: false until the GPU has ended the query; then its statistics
		virtual PipelineStatisticsQueryHandle CreatePipelineStatisticsQuery() = 0;
		virtual bool PollPipelineStatisticsQuery(PipelineStatisticsQuery* query, PipelineStatistics& statistics) = 0;
		virtual void ResetPipelineStatisticsQuery(PipelineStatisticsQuery* query) = 0;

		// ---- Pipelines and binding
		virtual GraphicsPipelineHandle CreateGraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& framebufferInfo) = 0;
		virtual ComputePipelineHandle CreateComputePipeline(const ComputePipelineDesc& desc) = 0;
		virtual BindingLayoutHandle CreateBindingLayout(const BindingLayoutDesc& desc) = 0;
		virtual BindingLayoutHandle CreateBindlessLayout(const BindlessLayoutDesc& desc) = 0;
		virtual BindingSetHandle CreateBindingSet(const BindingSetDesc& desc, BindingLayout* layout) = 0;
		virtual BindlessTableHandle CreateBindlessTable(BindingLayout* layout) = 0;
		virtual void ResizeBindlessTable(BindlessTable* table, uint32_t newSize, bool keepContents = true) = 0;
		virtual bool WriteBindlessTable(BindlessTable* table, const BindingSetItem& item) = 0;

		// ---- Ray tracing (Feature::RayTracingAccelStruct)
		virtual rt::AccelStructHandle CreateAccelStruct(const rt::AccelStructDesc& desc) = 0;

		// ---- Command lists
		virtual CommandListHandle CreateCommandList(const CommandListParameters& params = CommandListParameters()) = 0;
		// The closed command lists' work to the queue (in order); returns its submission's number
		virtual uint64_t ExecuteCommandLists(CommandList* const* commandLists, size_t numCommandLists, CommandQueue executionQueue = CommandQueue::Graphics) = 0;
		uint64_t ExecuteCommandList(CommandList* commandList, CommandQueue executionQueue = CommandQueue::Graphics)
		{
			return ExecuteCommandLists(&commandList, 1, executionQueue);
		}
		// Every work executed done (loading a scene, closing)
		virtual void WaitForIdle() = 0;

		// A test (--crash-test gpu): the device is lost as if the driver had stopped the GPU (Vulkan has no way to do that:
		// there it is only said to be)
		virtual void LoseForTest() = 0;
	};

	// The device of the graphics API desc asks for. Null: that API isn't built in (MORAVA_WEBGPU off) or found no GPU (a
	// log says why). Vulkan: the device is the one the window's context made (VulkanContext); the swapchain is
	// the RHI's (R2.3a), made for desc.WindowHandle
	Device* CreateDevice(const DeviceDesc& desc);
	// Every resource released before is freed (the GPU waited for); one released after it is left to the process's end
	void DestroyDevice(Device* device);
	// The run's device (one per run), null before CreateDevice and after DestroyDevice
	Device* GetDevice();

	// Checks what the renderer's passes don't use yet on the run's device (RHISelfTest.cpp): a compute dispatch with draw
	// constants, buffer clears, writes and copies read back by the CPU, texture clears and copies, draws with a plain and a
	// flipped viewport read back, an event query, a timer query. Logs "RHI self-test failed: ..." (false) or what it checked; true without a device
	bool SelfTest();
}
