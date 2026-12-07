#include "EnvMapVulkanMeshInstancing.h"

#include "H2M/Platform/Vulkan/VulkanAllocatorH2M.h"
#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"

#include <algorithm>
#include <string>


namespace EnvMapVulkanMeshInstancing
{
	static std::vector<EnvMapVulkanFoliage::Draw> s_Draws;
	static std::vector<glm::mat4> s_Transforms; // this frame's, draw by draw
	static VkBuffer s_Buffer = VK_NULL_HANDLE;
	static VkDeviceMemory s_Memory = VK_NULL_HANDLE;
	static uint32_t s_Capacity = 0; // transforms
	static Stats s_Stats;

	static constexpr uint32_t MinCopies = 2;

	static void DestroyBuffer()
	{
		VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
		if (s_Buffer) vkDestroyBuffer(device, s_Buffer, nullptr);
		if (s_Memory) vkFreeMemory(device, s_Memory, nullptr);
		s_Buffer = VK_NULL_HANDLE;
		s_Memory = VK_NULL_HANDLE;
		s_Capacity = 0;
	}

	// This frame's transforms into the buffer (made larger when they don't fit: after the GPU is done with the old one)
	static void WriteBuffer()
	{
		if (s_Transforms.empty())
		{
			return;
		}
		VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
		if (s_Transforms.size() > s_Capacity)
		{
			vkDeviceWaitIdle(device); // the frames in flight may still read the old buffer
			const uint32_t capacity = std::max({ (uint32_t)s_Transforms.size(), s_Capacity * 2, 1024u });
			DestroyBuffer();
			VkBufferCreateInfo bufferInfo = {};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.size = (VkDeviceSize)capacity * sizeof(glm::mat4);
			bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
			VK_CHECK_RESULT_H2M(vkCreateBuffer(device, &bufferInfo, nullptr, &s_Buffer));
			VkMemoryRequirements requirements;
			vkGetBufferMemoryRequirements(device, s_Buffer, &requirements);
			H2M::VulkanAllocatorH2M allocator(std::string("MeshInstancing"));
			allocator.Allocate(requirements, &s_Memory, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_CHECK_RESULT_H2M(vkBindBufferMemory(device, s_Buffer, s_Memory, 0));
			s_Capacity = capacity;
		}
		// Written when the frame's slot is free (frames in flight: an earlier frame may still draw with the buffer)
		H2M::VulkanFrameSync::WriteMemory(s_Memory, 0, s_Transforms.data(), s_Transforms.size() * sizeof(glm::mat4));
	}

	void Build(std::vector<Copy>& copies, bool tint, std::vector<uint32_t>& instanced)
	{
		Clear();
		std::sort(copies.begin(), copies.end(), [](const Copy& a, const Copy& b)
		{
			if (a.Geometry != b.Geometry) return a.Geometry < b.Geometry;
			if (a.Lod != b.Lod) return a.Lod < b.Lod;
			if (a.Mesh != b.Mesh) return a.Mesh < b.Mesh;
			return a.Material < b.Material;
		});
		for (size_t first = 0; first < copies.size();)
		{
			const Copy& head = copies[first];
			size_t end = first + 1;
			while (end < copies.size() && copies[end].Geometry == head.Geometry && copies[end].Lod == head.Lod && copies[end].Mesh == head.Mesh &&
				copies[end].Material == head.Material)
			{
				end++;
			}
			const uint32_t count = (uint32_t)(end - first);
			if (count >= MinCopies)
			{
				s_Draws.push_back({ head.Model, head.Mesh, head.Material, (uint32_t)s_Transforms.size(), count });
				for (size_t c = first; c < end; c++)
				{
					glm::mat4 transform = copies[c].Transform;
					transform[1][3] = tint ? 2.0f : 0.0f; // Show Instanced: the scene pass tints it (Include/HazelPBR_Fragment.glslh)
					s_Transforms.push_back(transform);
					instanced.push_back(copies[c].Draw);
				}
				s_Stats.Copies += count;
				s_Stats.Draws++;
			}
			first = end;
		}
		WriteBuffer();
	}

	void Clear()
	{
		s_Draws.clear();
		s_Transforms.clear();
		s_Stats = {};
	}

	const std::vector<EnvMapVulkanFoliage::Draw>& GetDraws()
	{
		return s_Draws;
	}

	VkBuffer GetInstanceBuffer()
	{
		return s_Draws.empty() ? VK_NULL_HANDLE : s_Buffer;
	}

	const Stats& GetStats()
	{
		return s_Stats;
	}

	void Shutdown()
	{
		Clear();
		DestroyBuffer();
	}
}
