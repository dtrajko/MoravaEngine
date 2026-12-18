#include "EnvMapVulkanMeshInstancing.h"

#include "EnvMapVulkanUpload.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include <algorithm>
#include <string>


namespace EnvMapVulkanMeshInstancing
{
	static std::vector<EnvMapVulkanFoliage::Draw> s_Draws;
	static std::vector<glm::mat4> s_Transforms; // this frame's, draw by draw
	static RHI::BufferHandle s_Buffer;
	static Stats s_Stats;

	static constexpr uint32_t MinCopies = 2;

	static void DestroyBuffer()
	{
		s_Buffer = nullptr; // freed after the frames in flight that draw with it
	}

	// This frame's transforms into the buffer (a larger one when they don't fit)
	static void WriteBuffer()
	{
		if (s_Transforms.empty())
		{
			return;
		}
		RHI::BufferDesc desc;
		desc.IsVertexBuffer = true;
		desc.CpuAccess = RHI::CpuAccessMode::Write;
		desc.DebugName = "Mesh instancing transforms";
		const uint64_t bytes = s_Transforms.size() * sizeof(glm::mat4);
		EnvMapVulkanUpload::Reserve(s_Buffer, desc, bytes, 1024 * sizeof(glm::mat4));
		// Written when the frame's slot is free (frames in flight: an earlier frame may still draw with the buffer)
		EnvMapVulkanUpload::WriteBuffer(s_Buffer.Get(), s_Transforms.data(), (size_t)bytes);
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
		return s_Draws.empty() ? VK_NULL_HANDLE : RHI::Vulkan::GetVkBuffer(s_Buffer.Get());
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
