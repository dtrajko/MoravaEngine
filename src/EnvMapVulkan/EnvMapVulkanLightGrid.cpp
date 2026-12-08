#include "EnvMapVulkanLightGrid.h"

#include "H2M/Platform/Vulkan/VulkanAllocatorH2M.h"
#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Renderer/RendererH2M.h"

#include <cmath>
#include <string>


static_assert(sizeof(glm::mat4) + sizeof(glm::vec4) == 80, "layout mismatch with the LightGridPush block in LightGrid.glsl");

void EnvMapVulkanLightGrid::Create(const VkDescriptorBufferInfo& lightsBuffer)
{
	VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	VkBufferCreateInfo bufferInfo = {};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = (VkDeviceSize)CellCount * Stride * sizeof(uint32_t);
	bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	VK_CHECK_RESULT_H2M(vkCreateBuffer(device, &bufferInfo, nullptr, &m_Buffer));
	VkMemoryRequirements requirements;
	vkGetBufferMemoryRequirements(device, m_Buffer, &requirements);
	H2M::VulkanAllocatorH2M allocator(std::string("LightGrid"));
	allocator.Allocate(requirements, &m_Memory, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	VK_CHECK_RESULT_H2M(vkBindBufferMemory(device, m_Buffer, m_Memory, 0));

	m_Pipeline = H2M::RefH2M<H2M::VulkanComputePipelineH2M>::Create(H2M::RendererH2M::GetShaderLibrary()->Get("LightGrid"));
	m_Set = m_Pipeline->GetShader()->CreateDescriptorSets(0);
	const VkDescriptorBufferInfo gridBuffer = GetDescriptorInfo();
	VkWriteDescriptorSet writes[2];
	writes[0] = *m_Pipeline->GetShader()->GetDescriptorSet("Lights", 0);
	writes[0].dstSet = m_Set.DescriptorSets[0];
	writes[0].descriptorCount = 1;
	writes[0].pBufferInfo = &lightsBuffer;
	writes[1] = *m_Pipeline->GetShader()->GetDescriptorSet("LightGrid", 0);
	writes[1].dstSet = m_Set.DescriptorSets[0];
	writes[1].descriptorCount = 1;
	writes[1].pBufferInfo = &gridBuffer;
	vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
}

void EnvMapVulkanLightGrid::Destroy()
{
	VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	if (m_Buffer) vkDestroyBuffer(device, m_Buffer, nullptr);
	if (m_Memory) vkFreeMemory(device, m_Memory, nullptr);
	m_Buffer = VK_NULL_HANDLE;
	m_Memory = VK_NULL_HANDLE;
	m_Pipeline = H2M::RefH2M<H2M::VulkanComputePipelineH2M>();
}

bool EnvMapVulkanLightGrid::GetParams(const glm::mat4& view, const glm::mat4& projection, glm::mat4& gridView, glm::vec4& gridParams)
{
	gridView = view;
	gridParams = glm::vec4(0.0f);
	// A perspective projection: w = -z (glm's [column][row])
	if (projection[3][3] != 0.0f || projection[2][3] != -1.0f || projection[0][0] == 0.0f || projection[1][1] == 0.0f)
	{
		return false;
	}
	// The far plane, from the depth rows (the same for a depth range of 0..1 and -1..1); none: far enough
	const float denominator = projection[2][2] + 1.0f;
	float farPlane = std::abs(denominator) > 1e-7f ? projection[3][2] / denominator : 0.0f;
	if (!(farPlane > 0.0f) || !std::isfinite(farPlane))
	{
		farPlane = 1.0e6f;
	}
	gridParams = glm::vec4(projection[0][0], projection[1][1], farPlane, 1.0f);
	return true;
}

void EnvMapVulkanLightGrid::Record(VkCommandBuffer commandBuffer, const glm::mat4& view, const glm::mat4& projection)
{
	glm::mat4 gridView;
	glm::vec4 gridParams;
	if (!m_Pipeline || !GetParams(view, projection, gridView, gridParams))
	{
		return;
	}
	Push push;
	push.View = gridView;
	// The near plane at 0: the first slice's box reaches to the camera (a little larger than it needs to be, never smaller)
	push.Params = glm::vec4(gridParams.x, gridParams.y, 0.0f, gridParams.z);

	auto barrier = [commandBuffer](VkPipelineStageFlags sourceStages, VkAccessFlags sourceAccess, VkPipelineStageFlags destinationStages, VkAccessFlags destinationAccess)
	{
		VkMemoryBarrier memoryBarrier = {};
		memoryBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
		memoryBarrier.srcAccessMask = sourceAccess;
		memoryBarrier.dstAccessMask = destinationAccess;
		vkCmdPipelineBarrier(commandBuffer, sourceStages, destinationStages, 0, 1, &memoryBarrier, 0, nullptr, 0, nullptr);
	};
	const VkPipelineStageFlags compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
	const VkPipelineStageFlags fragment = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;

	// After the last frame's fragment shaders read the grid (and its own dispatch wrote it)
	barrier(fragment | compute, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, compute, VK_ACCESS_SHADER_WRITE_BIT);
	const VkPipelineLayout layout = m_Pipeline->GetVulkanPipelineLayout();
	vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_Pipeline->GetVulkanPipeline());
	vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &m_Set.DescriptorSets[0], 0, nullptr);
	vkCmdPushConstants(commandBuffer, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
	vkCmdDispatch(commandBuffer, (CellCount + 63) / 64, 1, 1);
	// Before this frame's fragment shaders read it
	barrier(compute, VK_ACCESS_SHADER_WRITE_BIT, fragment, VK_ACCESS_SHADER_READ_BIT);
}
