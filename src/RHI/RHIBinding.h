#pragma once

#include "RHIResources.h"

#include <vector>


/**
 * Shaders and how resources are bound to them (DRAFT, phase R0; plan sections 3.2 and 4).
 *
 * Bind groups: a pipeline has at most 4 (WebGPU's limit), by how often they change: 0 the frame (camera, lights,
 * shadows), 1 the pass, 2 the material, 3 the draw or the dispatch. A group is made once from its layout and its resources
 * (Vulkan: a descriptor set; WebGPU: a bind group; DirectX 12: a range of a descriptor heap) and bound as a whole.
 *
 * Draw constants: up to 128 bytes set per draw (Vulkan: push constants, as now; DirectX 12: root constants; WebGPU: its
 * immediates where the device has them, otherwise a ring buffer bound in group 3 with a dynamic offset). The shaders
 * declare them with one macro (DRAW_CONSTANTS) that each backend's compile defines.
 */
namespace RHI
{
	constexpr uint32_t MaxBindGroups = 4;
	constexpr uint32_t MaxDrawConstantsSize = 128;

	// ---- Shaders

	// The shader code a backend runs, compiled before it gets here (GLSL -> SPIR-V by shaderc as now; SPIR-V -> WGSL by
	// Tint for WebGPU; later -> DXIL): the RHI doesn't compile shaders, the shader library does, and caches them
	enum class ShaderLanguage : uint8_t
	{
		SPIRV,
		WGSL,
		DXIL,
	};

	struct ShaderModuleDesc
	{
		ShaderStage Stage = ShaderStage::None;
		ShaderLanguage Language = ShaderLanguage::SPIRV;
		const void* Code = nullptr;  // SPIR-V or DXIL bytes, or WGSL text (not null-terminated)
		size_t CodeSize = 0;         // bytes
		const char* EntryPoint = "main";
		const char* DebugName = "";
	};

	class ShaderModule : public Object
	{
	public:
		virtual ShaderStage GetStage() const = 0;
	};

	// ---- Bind group layouts

	enum class BindingType : uint8_t
	{
		UniformBuffer,
		StorageBuffer,          // read and written
		ReadOnlyStorageBuffer,
		SampledTexture,
		StorageTexture,
		Sampler,
		ComparisonSampler,
		AccelerationStructure,  // (Capabilities::RayQuery)
	};

	// What a sampled texture holds, as WebGPU must know it up front (Vulkan and DirectX 12 don't mind)
	enum class TextureSampleType : uint8_t
	{
		Float,               // filterable
		UnfilterableFloat,   // read with texelFetch or a nearest sampler (WebGPU: 32-bit floats without float32-filterable)
		Depth,
		Sint,
		Uint,
	};

	enum class StorageTextureAccess : uint8_t
	{
		WriteOnly,
		ReadOnly,
		ReadWrite,  // (WebGPU: r32float, r32sint, r32uint only, unless the device has more)
	};

	struct BindGroupLayoutEntry
	{
		uint32_t Binding = 0;
		ShaderStage Visibility = ShaderStage::All;
		BindingType Type = BindingType::UniformBuffer;
		// Buffers
		bool HasDynamicOffset = false;
		uint64_t MinBindingSize = 0;
		// Textures
		TextureViewDimension ViewDimension = TextureViewDimension::Texture2D;
		TextureSampleType SampleType = TextureSampleType::Float;
		bool Multisampled = false;
		Format StorageFormat = Format::Undefined;
		StorageTextureAccess StorageAccess = StorageTextureAccess::WriteOnly;
		// An array of them (1: one). Capabilities::BindlessTextures: Count is the most, and fewer may be bound
		// (VARIABLE_DESCRIPTOR_COUNT, PARTIALLY_BOUND); without it every element must be bound
		uint32_t Count = 1;
		bool Bindless = false;
	};

	struct BindGroupLayoutDesc
	{
		std::vector<BindGroupLayoutEntry> Entries;
		const char* DebugName = "";
	};

	class BindGroupLayout : public Object
	{
	public:
		virtual const BindGroupLayoutDesc& GetDesc() const = 0;
	};

	// ---- Bind groups

	struct BindGroupEntry
	{
		uint32_t Binding = 0;
		uint32_t ArrayElement = 0;
		// One of these, as the layout's entry says
		RHI::Buffer* Buffer = nullptr;
		uint64_t Offset = 0;
		uint64_t Size = ~0ull;                    // ~0: to the buffer's end
		RHI::TextureView* TextureView = nullptr;
		RHI::Sampler* Sampler = nullptr;
		RHI::AccelerationStructure* AccelerationStructure = nullptr;
	};

	struct BindGroupDesc
	{
		BindGroupLayout* Layout = nullptr;
		std::vector<BindGroupEntry> Entries;
		const char* DebugName = "";
	};

	// Immutable once made: a material whose texture changes gets a new group (WebGPU's rule; on Vulkan the backend may
	// reuse the set). Bindless tables are the exception: BindGroup::Update on a Bindless entry (Vulkan, DirectX 12)
	class BindGroup : public Object
	{
	public:
		virtual BindGroupLayout* GetLayout() const = 0;
		// Bindless entries only (Capabilities::BindlessTextures): elements replaced while the GPU may still read the
		// others (UPDATE_AFTER_BIND); the elements changed must not be in use by a frame in flight
		virtual void Update(const BindGroupEntry* entries, uint32_t count) = 0;
	};

	// ---- Pipeline layouts

	struct PipelineLayoutDesc
	{
		BindGroupLayout* BindGroups[MaxBindGroups] = {};  // null: the group is not used
		uint32_t DrawConstantsSize = 0;                    // bytes, at most MaxDrawConstantsSize, a multiple of 4
		ShaderStage DrawConstantsStages = ShaderStage::None;
		const char* DebugName = "";
	};

	class PipelineLayout : public Object
	{
	public:
		virtual const PipelineLayoutDesc& GetDesc() const = 0;
	};
}
