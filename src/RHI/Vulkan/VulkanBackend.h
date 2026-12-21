#pragma once

#include "RHI/Vulkan/VulkanRHI.h"

#include "VulkanMemoryAllocator/vk_mem_alloc.h"

#include <string>
#include <vector>


/**
 * What the Vulkan backend's files share (src/RHI/Vulkan only: the renderer includes VulkanRHI.h). The backend's classes
 * have their own headers: VulkanDevice.h, VulkanCommandList.h, VulkanTexture.h, VulkanPipeline.h (pipelines, render
 * passes), VulkanSwapchain.h (the window's swapchain), VulkanAccelStruct.h (ray tracing), and VulkanResources.h for the
 * small ones.
 *
 * Where it stands (docs/rendering/RHI_Plan.html): the device (on H2M's VulkanContextH2M), buffers, textures, samplers,
 * shaders, binding layouts and sets, graphics and compute pipelines, timer queries; command lists that upload, clear,
 * copy, set states (barriers), and draw and dispatch in render passes; submissions that don't wait, freed by a timeline
 * semaphore; acceleration structures and bindless tables (R4.2). A call that isn't there yet (volatile constant buffers,
 * staging textures) logs it, once, and does nothing.
 */
namespace RHI::Vulkan
{
	class VulkanDevice;

	// The device alive (null after DestroyDevice: resources released then are left to the process's end)
	VulkanDevice* GetBackendDevice();

	// A call that isn't there yet: logged once, with the phase that brings it
	void NotYet(const char* what, const char* phase);

	// The backend's resources that own Vulkan objects: their last reference queues them for the garbage collection, which
	// destroys the Vulkan objects (DestroyNative) and deletes them
	class Destroyable
	{
	public:
		virtual ~Destroyable() = default;
		virtual void DestroyNative() = 0;
	};

	// Resource::OnLastRelease of a Destroyable: to the device's queue (after DestroyDevice: deleted, its Vulkan objects left
	// to the process's end)
	void ReleaseToDevice(Resource* resource, Destroyable* destroyable);

	// The name the validation layer and the debuggers show
	void SetObjectName(VkDevice device, VkObjectType type, uint64_t handle, const std::string& name);

	// The aspects of an image of the format: depth and / or stencil, else color (VulkanFormats.cpp)
	VkImageAspectFlags GetAspects(Format format);

	// An upload's staging buffer: written by the CPU, read by a copy; destroyed once the GPU has run the copy
	struct StagingBuffer
	{
		VkBuffer Buffer = VK_NULL_HANDLE;
		VmaAllocation Allocation = nullptr;
		uint64_t ByteSize = 0;
	};
	void DestroyStaging(const StagingBuffer& staging);

	// What a command list's recording used, kept until the GPU has run it: its command buffer, its staging buffers, a
	// reference to each resource it recorded (so none is released while the GPU may still use it)
	struct HeldResources
	{
		std::vector<VkCommandBuffer> CommandBuffers;
		std::vector<StagingBuffer> Staging;
		std::vector<ResourceHandle> References;

		bool Empty() const { return CommandBuffers.empty() && Staging.empty() && References.empty(); }
	};

	// The stages shaders run in: ray tracing is ray queries in these stages (no ray tracing pipelines)
	constexpr VkPipelineStageFlags ShaderStages = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;

	// A resource state as Vulkan sees it: the image layout (textures), and the accesses and stages that wait on it or for it
	// (VulkanCommandList.cpp)
	struct VulkanState
	{
		VkImageLayout Layout = VK_IMAGE_LAYOUT_UNDEFINED;
		VkAccessFlags Access = 0;
		VkPipelineStageFlags Stages = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
	};
	// A texture of the format in the state. A depth or stencil texture drawn into (depthTarget: IsRenderTarget) that shaders
	// read is in DEPTH_STENCIL_READ_ONLY: sampled and tested at once, without a change of layout between. One that is only
	// copied into and sampled (a copy of the scene's depth) is read in SHADER_READ_ONLY (that layout needs no attachment)
	VulkanState ConvertTextureState(ResourceStates state, Format format, bool depthTarget = true);
	VulkanState ConvertBufferState(ResourceStates state);
	// States that write: a change from one to the same one still waits (two passes drawing into one target)
	bool IsWriteState(ResourceStates state);

	VkShaderStageFlags ConvertShaderType(ShaderType type);
	VkCompareOp ConvertComparisonFunc(ComparisonFunc func); // (VulkanResources.cpp)
}
