#pragma once

#include "RHIResources.h"

#include <vector>


/**
 * Shaders and how resources are bound to them (NVRHI's names; plan sections 3.2 and 4).
 *
 * Binding sets: a pipeline has at most 4 binding layouts, by how often their sets change: 0 the frame (camera, lights,
 * shadows), 1 the pass, 2 the material, 3 the draw or the dispatch (4: WebGPU's limit). A binding set is made once from
 * its layout and its resources and bound as a whole (Vulkan: a descriptor set; WebGPU: a bind group; DirectX 12: a range
 * of a descriptor heap). The bindless texture table is a BindlessTable (Feature::BindlessResources).
 *
 * Draw constants: up to 128 bytes set per draw (CommandList::SetDrawConstants), declared as a DrawConstants item of a
 * binding layout (Vulkan: push constants, as now; DirectX 12: root constants; WebGPU: a constant buffer the
 * backend writes, as its immediates hold 64 bytes in browsers). The shaders declare them with one macro (DRAW_CONSTANTS).
 */
namespace RHI
{
	constexpr uint32_t MaxBindingLayouts = 4;
	constexpr uint32_t MaxDrawConstantsSize = 128;

	// ---- Shaders

	// The shader binary a backend runs, compiled before it gets here (GLSL -> SPIR-V by shaderc as now; SPIR-V -> WGSL by
	// Tint for WebGPU; later -> DXIL): the RHI doesn't compile shaders, the shader library does, and caches them
	struct ShaderDesc
	{
		RHI::ShaderType ShaderType = RHI::ShaderType::None;
		std::string DebugName;
		std::string EntryName = "main";
	};

	class Shader : public Resource
	{
	public:
		virtual const ShaderDesc& GetDesc() const = 0;
	};
	using ShaderHandle = RefCountPtr<Shader>;

	// ---- Binding layouts

	enum class ResourceType : uint8_t
	{
		None,
		Texture,                // read by shaders, sampled or loaded (NVRHI: Texture_SRV)
		StorageTexture,         // read and written (NVRHI: Texture_UAV)
		Buffer,                 // an array of structures, read only (NVRHI: StructuredBuffer_SRV)
		StorageBuffer,          // the same, read and written (NVRHI: StructuredBuffer_UAV)
		ConstantBuffer,
		VolatileConstantBuffer, // written each draw (CommandList::WriteBuffer), from the backend's ring
		Sampler,
		AccelStruct,            // (Feature::RayQuery)
		DrawConstants,          // (NVRHI: PushConstants)
	};

	struct BindingLayoutItem
	{
		uint32_t Slot = 0;               // the shader's binding
		RHI::ResourceType Type = ResourceType::None;
		uint32_t Size = 1;               // array elements; DrawConstants: bytes (at most MaxDrawConstantsSize)

		static BindingLayoutItem Make(RHI::ResourceType type, uint32_t slot, uint32_t size = 1) { BindingLayoutItem item; item.Slot = slot; item.Type = type; item.Size = size; return item; }
	};

	struct BindingLayoutDesc
	{
		ShaderType Visibility = ShaderType::All;
		uint32_t RegisterSpace = 0;   // which of the 4: the shaders' set
		std::vector<BindingLayoutItem> Bindings;
	};

	class BindingLayout : public Resource
	{
	public:
		virtual const BindingLayoutDesc* GetDesc() const = 0;   // null for a bindless layout
	};
	using BindingLayoutHandle = RefCountPtr<BindingLayout>;

	// A table of textures indexed by the shaders (Feature::BindlessResources; the material system's texture table)
	struct BindlessLayoutDesc
	{
		ShaderType Visibility = ShaderType::All;
		uint32_t FirstSlot = 0;
		uint32_t MaxCapacity = 0;
		uint32_t RegisterSpace = 0;
		RHI::ResourceType Type = ResourceType::Texture;
	};

	// ---- Binding sets

	struct BindingSetItem
	{
		Resource* ResourceHandle = nullptr;   // the Texture, Buffer, Sampler or rt::AccelStruct
		uint32_t Slot = 0;
		uint32_t ArrayElement = 0;
		RHI::ResourceType Type = ResourceType::None;
		TextureDimension Dimension = TextureDimension::Unknown;   // a texture seen as (Unknown: as it was made)
		RHI::Format Format = Format::UNKNOWN;                    // a texture seen in (UNKNOWN: its own)
		TextureSubresourceRange Subresources = AllSubresources;
		BufferRange Range = EntireBuffer;
		uint32_t DrawConstantsSize = 0;                           // (ResourceType::DrawConstants)

		static BindingSetItem Texture(uint32_t slot, RHI::Texture* texture, TextureSubresourceRange subresources = AllSubresources)
		{ BindingSetItem item; item.Slot = slot; item.Type = ResourceType::Texture; item.ResourceHandle = texture; item.Subresources = subresources; return item; }
		static BindingSetItem StorageTexture(uint32_t slot, RHI::Texture* texture, TextureSubresourceRange subresources = TextureSubresourceRange(0, 1, 0, TextureSubresourceRange::AllArraySlices))
		{ BindingSetItem item; item.Slot = slot; item.Type = ResourceType::StorageTexture; item.ResourceHandle = texture; item.Subresources = subresources; return item; }
		static BindingSetItem Buffer(uint32_t slot, RHI::Buffer* buffer, BufferRange range = EntireBuffer)
		{ BindingSetItem item; item.Slot = slot; item.Type = ResourceType::Buffer; item.ResourceHandle = buffer; item.Range = range; return item; }
		static BindingSetItem StorageBuffer(uint32_t slot, RHI::Buffer* buffer, BufferRange range = EntireBuffer)
		{ BindingSetItem item; item.Slot = slot; item.Type = ResourceType::StorageBuffer; item.ResourceHandle = buffer; item.Range = range; return item; }
		static BindingSetItem ConstantBuffer(uint32_t slot, RHI::Buffer* buffer, BufferRange range = EntireBuffer)
		{ BindingSetItem item; item.Slot = slot; item.Type = buffer && buffer->GetDesc().IsVolatile ? ResourceType::VolatileConstantBuffer : ResourceType::ConstantBuffer; item.ResourceHandle = buffer; item.Range = range; return item; }
		static BindingSetItem Sampler(uint32_t slot, RHI::Sampler* sampler)
		{ BindingSetItem item; item.Slot = slot; item.Type = ResourceType::Sampler; item.ResourceHandle = sampler; return item; }
		static BindingSetItem AccelStruct(uint32_t slot, rt::AccelStruct* accelStruct)
		{ BindingSetItem item; item.Slot = slot; item.Type = ResourceType::AccelStruct; item.ResourceHandle = accelStruct; return item; }
		static BindingSetItem DrawConstants(uint32_t slot, uint32_t size)
		{ BindingSetItem item; item.Slot = slot; item.Type = ResourceType::DrawConstants; item.DrawConstantsSize = size; return item; }
	};

	struct BindingSetDesc
	{
		std::vector<BindingSetItem> Bindings;
	};

	// Immutable once made: a material whose texture changes gets a new set (as WebGPU and DirectX 12 need; on Vulkan the
	// backend may reuse the descriptor set)
	class BindingSet : public Resource
	{
	public:
		virtual const BindingSetDesc* GetDesc() const = 0;   // null for a bindless table
		virtual BindingLayout* GetLayout() const = 0;
	};
	using BindingSetHandle = RefCountPtr<BindingSet>;

	// A bindless table: its elements written one at a time (Device::WriteBindlessTable: the item's Slot is the element) while
	// the GPU may read the others; an element changed must not be in use by a frame in flight. It keeps no reference to
	// what is written into it (as NVRHI's descriptor tables): its user does, for as long as a shader may read the element
	class BindlessTable : public BindingSet
	{
	public:
		virtual uint32_t GetCapacity() const = 0;
	};
	using BindlessTableHandle = RefCountPtr<BindlessTable>;
}
