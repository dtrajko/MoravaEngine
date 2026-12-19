#pragma once

#include "RHI/Vulkan/VulkanRHI.h"

#include <string>


/**
 * What the Vulkan backend's files share (src/RHI/Vulkan only: the renderer includes VulkanRHI.h). The backend's classes
 * have their own headers: VulkanDevice.h, VulkanCommandList.h, VulkanTexture.h, and VulkanResources.h for the small ones.
 *
 * Where it stands (docs/rendering/RHI_Plan.html): the device (on H2M's VulkanContextH2M), buffers, textures and samplers,
 * the garbage collection of released resources, and command lists that upload (into buffers and textures, and make a
 * texture's mip levels). Pipelines, binding, render passes, draws and the explicit barriers come in R2; queries and
 * acceleration structures with the passes that use them (R2, R4). A call that isn't there yet logs which phase brings
 * it, once, and does nothing.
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
}
