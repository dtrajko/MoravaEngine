#pragma once

#include "RHICommandList.h"


/**
 * The device: what the GPU can do, the objects made on it, the queue the work goes to, the window's swapchain and the
 * frames in flight (DRAFT, phase R0; plan sections 3.1, 3.3 and 3.4). One device per run, of the backend chosen at start
 * (--rhi vulkan, --rhi webgpu; Vulkan by default).
 *
 * A frame: BeginFrame (waits until the frame FramesInFlight ago is done on the GPU, then frees what was released since),
 * AcquireNextImage, record CommandLists, Queue::Submit, Present, EndFrame.
 */
namespace RHI
{
	// What the GPU and the backend can do, beyond what all of them can (plan section 3.4); the renderer and the quality
	// tiers choose their passes by it
	struct Capabilities
	{
		bool RayQuery = false;               // acceleration structures and inline ray queries (Vulkan, DirectX 12 DXR 1.1)
		bool BindlessTextures = false;       // arrays of textures, indexed non-uniformly, partly bound (Vulkan, DirectX 12)
		bool BufferDeviceAddress = false;    // (Vulkan: the one shader using buffer references)
		bool TimestampQueries = false;       // GPU pass times (WebGPU: an optional feature)
		bool TextureCompressionBC = false;   // BC5, BC7 (desktop GPUs; not phones)
		bool Float32Filterable = false;      // linear filtering of 32-bit float textures
		bool DepthClamp = false;             // (WebGPU: unclippedDepth)
		bool WireframeFill = false;          // PolygonMode::Line (not WebGPU)
		bool DrawConstantsNative = true;     // push constants or root constants or WebGPU immediates; false: the uniform ring
		bool MultiDrawIndirect = false;
	};

	// The limits the renderer must stay within (each backend's own; WebGPU's defaults are the lowest: plan section 8)
	struct Limits
	{
		uint32_t MaxTextureDimension2D = 8192;
		uint32_t MaxTextureArrayLayers = 256;
		uint32_t MaxBindGroups = 4;
		uint32_t MaxSampledTexturesPerStage = 16;
		uint32_t MaxSamplersPerStage = 16;
		uint32_t MaxStorageBuffersPerStage = 8;
		uint32_t MaxStorageTexturesPerStage = 4;
		uint32_t MaxUniformBuffersPerStage = 12;
		uint64_t MaxUniformBufferBindingSize = 65536;
		uint64_t MaxStorageBufferBindingSize = 134217728;
		uint32_t MinUniformBufferOffsetAlignment = 256;
		uint32_t MinStorageBufferOffsetAlignment = 256;
		uint32_t MaxColorAttachments = 8;
		uint32_t MaxComputeWorkgroupSizeX = 256;
		uint32_t MaxComputeWorkgroupSizeY = 256;
		uint32_t MaxComputeWorkgroupSizeZ = 64;
		uint32_t MaxComputeInvocationsPerWorkgroup = 256;
		uint32_t MaxComputeWorkgroupStorageSize = 16384;
	};

	struct AdapterInfo
	{
		const char* Name = "";     // the GPU
		const char* Driver = "";
		RHI::Backend Backend = Backend::Vulkan;
		const char* NativeApi = ""; // what WebGPU runs on (Vulkan, D3D12, Metal); the backend's own name otherwise
		bool Discrete = true;
	};

	// ---- The window's images

	enum class PresentMode : uint8_t
	{
		Fifo,       // vertical sync
		Mailbox,    // no tearing, no waiting (where the GPU has it; otherwise Immediate)
		Immediate,  // tearing (the frame rate tests)
	};

	struct SwapchainDesc
	{
		uint32_t Width = 0;
		uint32_t Height = 0;
		RHI::Format Format = Format::BGRA8Unorm;
		PresentMode Present = PresentMode::Fifo;
	};

	class Swapchain : public Object
	{
	public:
		virtual const SwapchainDesc& GetDesc() const = 0;
		// After the window's size changes (a minimized window, 0 x 0: no frames until it is back)
		virtual void Resize(uint32_t width, uint32_t height) = 0;
		// The frame's image to render into (ResourceState::Undefined at first; Present wants it in ResourceState::Present).
		// Null: the swapchain was out of date and is being remade (skip the frame)
		virtual Texture* AcquireNextImage() = 0;
		virtual void Present() = 0;
	};

	// ---- The queue

	class Queue
	{
	public:
		virtual ~Queue() = default;
		virtual void Submit(CommandList* const* lists, uint32_t count) = 0;
		void Submit(CommandList* list) { Submit(&list, 1); }
		// Data to a buffer or a texture before the next submit's work, through the backend's staging ring (WebGPU:
		// writeBuffer and writeTexture). The texture: in CopyDestination (Vulkan, DirectX 12)
		virtual void WriteBuffer(Buffer* buffer, uint64_t offset, const void* data, uint64_t size) = 0;
		virtual void WriteTexture(const TextureCopyLocation& destination, const void* data, uint64_t dataSize, uint32_t bytesPerRow, uint32_t rowsPerImage, const Extent3D& size) = 0;
		// Every submitted work done (loading a scene, closing)
		virtual void WaitIdle() = 0;
	};

	// ---- Dear ImGui (each backend brings ImGui's own backend for its API: Vulkan, WebGPU, DirectX 12)

	class ImGuiRenderer
	{
	public:
		virtual ~ImGuiRenderer() = default;
		virtual void NewFrame() = 0;
		// ImGui's draw data, recorded into list (inside a render pass the renderer began)
		virtual void Render(CommandList* list) = 0;
		// An RHI texture as ImGui's ImTextureID (the viewport, the debug views)
		virtual void* GetTextureId(TextureView* view, Sampler* sampler = nullptr) = 0;
	};

	// ---- The device

	struct DeviceDesc
	{
		RHI::Backend Backend = Backend::Vulkan;
		void* GlfwWindow = nullptr;     // the GLFWwindow* the swapchain is made for (null: no window, tests and tools)
		uint32_t FramesInFlight = 2;
		bool Validation = false;        // Vulkan's validation layers, Dawn's backend validation, D3D12's debug layer
		bool PreferDiscreteGpu = true;
		bool RayTracing = true;         // false: as on a GPU without it (--no-ray-tracing)
	};

	class Device
	{
	public:
		virtual ~Device() = default;

		virtual const AdapterInfo& GetAdapterInfo() const = 0;
		virtual const Capabilities& GetCapabilities() const = 0;
		virtual const Limits& GetLimits() const = 0;
		virtual FormatSupport GetFormatSupport(Format format) const = 0;

		virtual Queue& GetQueue() = 0;
		virtual Swapchain* GetSwapchain() = 0;  // null without a window
		virtual ImGuiRenderer* GetImGuiRenderer() = 0;

		// ---- Frames in flight
		virtual void BeginFrame() = 0;
		virtual void EndFrame() = 0;
		virtual uint32_t GetFramesInFlight() const = 0;
		virtual uint32_t GetFrameIndex() const = 0;  // 0 .. FramesInFlight - 1: the frame's slot (its own rings, sets)
		virtual uint64_t GetFrameNumber() const = 0;

		// ---- Objects
		virtual Ref<Buffer> CreateBuffer(const BufferDesc& desc, const void* initialData = nullptr) = 0;
		virtual Ref<Texture> CreateTexture(const TextureDesc& desc) = 0;
		virtual Ref<Sampler> CreateSampler(const SamplerDesc& desc) = 0;
		virtual Ref<QuerySet> CreateQuerySet(const QuerySetDesc& desc) = 0;
		virtual Ref<ShaderModule> CreateShaderModule(const ShaderModuleDesc& desc) = 0;
		virtual Ref<BindGroupLayout> CreateBindGroupLayout(const BindGroupLayoutDesc& desc) = 0;
		virtual Ref<BindGroup> CreateBindGroup(const BindGroupDesc& desc) = 0;
		virtual Ref<PipelineLayout> CreatePipelineLayout(const PipelineLayoutDesc& desc) = 0;
		virtual Ref<RenderPipeline> CreateRenderPipeline(const RenderPipelineDesc& desc) = 0;
		virtual Ref<ComputePipeline> CreateComputePipeline(const ComputePipelineDesc& desc) = 0;
		virtual Ref<AccelerationStructure> CreateAccelerationStructure(const AccelerationStructureDesc& desc) = 0;  // RayQuery
		// A command list for this frame (recycled after the frames in flight)
		virtual Ref<CommandList> CreateCommandList(const char* debugName = "") = 0;

		// ---- The native objects, for the port (phases R1 to R3 reach Vulkan's through it; removed by R4)
		virtual void* GetNativeHandle(const char* what) = 0;
	};

	// The device of the backend desc asks for. Null: that backend isn't built in (MORAVA_WEBGPU off) or found no GPU (a
	// log says why)
	Device* CreateDevice(const DeviceDesc& desc);
	void DestroyDevice(Device* device);
}
