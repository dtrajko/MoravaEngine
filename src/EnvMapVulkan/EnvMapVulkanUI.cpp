#include "EnvMapVulkanUI.h"
#include "EnvMapVulkanUpload.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include "EnvMapVulkanProfiler.h"
#include "UI/UILayout.h"

#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Platform/Vulkan/VulkanPipelineH2M.h"
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#include "H2M/Renderer/RenderPassH2M.h"
#include "H2M/Renderer/RendererH2M.h"

#include <cstring>


static_assert(sizeof(UIVertex) == 48, "UIVertex must match the vertex inputs of Resources/Shaders/UI.glsl");

// A texture's descriptor set is freed this many frames after their last use: the GPU is done with
// them by then (the swapchain waits for the previous frame)
static constexpr uint64_t RetireFrames = 3;

void EnvMapVulkanUI::Create(H2M::RefH2M<H2M::FramebufferH2M> target)
{
	H2M::PipelineSpecificationH2M pipelineSpecification;
	pipelineSpecification.Layout = {
		{ H2M::ShaderDataTypeH2M::Float2, "a_Position" },
		{ H2M::ShaderDataTypeH2M::Float2, "a_TexCoord" },
		{ H2M::ShaderDataTypeH2M::Float4, "a_Color" },
		{ H2M::ShaderDataTypeH2M::Float, "a_Mode" },
		{ H2M::ShaderDataTypeH2M::Float, "a_DistancePixels" },
		{ H2M::ShaderDataTypeH2M::Float2, "a_Edge" },
	};
	pipelineSpecification.Shader = H2M::RendererH2M::GetShaderLibrary()->Get("UI");
	pipelineSpecification.BackfaceCulling = false;
	pipelineSpecification.DepthTest = false;
	pipelineSpecification.DepthWrite = false;
	pipelineSpecification.WriteAlpha = false;
	H2M::RenderPassSpecificationH2M renderPassSpec;
	renderPassSpec.TargetFramebuffer = target;
	pipelineSpecification.RenderPass = H2M::RenderPassH2M::Create(renderPassSpec);
	pipelineSpecification.DebugName = "UI";
	m_Pipeline = H2M::PipelineH2M::Create(pipelineSpecification);

	const uint32_t white = 0xFFFFFFFF;
	m_White = H2M::Texture2D_H2M::Create(H2M::ImageFormatH2M::RGBA, 1, 1, &white);
}

void EnvMapVulkanUI::Destroy()
{
	FreeRetired(true);
	VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	for (auto& [texture, set] : m_TextureSets)
	{
		vkDestroyDescriptorPool(device, set.Pool, nullptr);
	}
	m_TextureSets.clear();
	m_Vertices = nullptr;
	m_Indices = nullptr;
	m_White = {};
	m_Pipeline = {};
}

void EnvMapVulkanUI::FreeRetired(bool all)
{
	VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	for (auto it = m_Retired.begin(); it != m_Retired.end();)
	{
		if (all || m_Frame >= it->Frame + RetireFrames)
		{
			if (it->Pool) vkDestroyDescriptorPool(device, it->Pool, nullptr);
			it = m_Retired.erase(it);
		}
		else
		{
			++it;
		}
	}
}

// Room for size bytes: a new, larger buffer when it has less (twice the size, so a growing UI doesn't make one per frame).
// The old one is freed after the frames in flight that read it
void EnvMapVulkanUI::Reserve(RHI::BufferHandle& buffer, VkDeviceSize size, bool indices)
{
	if (buffer && buffer->GetDesc().ByteSize >= size)
	{
		return;
	}
	VkDeviceSize capacity = 16 * 1024;
	while (capacity < size)
	{
		capacity *= 2;
	}
	RHI::BufferDesc desc;
	desc.ByteSize = capacity;
	desc.IsVertexBuffer = !indices;
	desc.IsIndexBuffer = indices;
	desc.CpuAccess = RHI::CpuAccessMode::Write;
	desc.DebugName = indices ? "UI indices" : "UI vertices";
	buffer = RHI::GetDevice()->CreateBuffer(desc);
}

VkDescriptorSet EnvMapVulkanUI::GetTextureSet(const H2M::RefH2M<H2M::Texture2D_H2M>& texture)
{
	const H2M::RefH2M<H2M::Texture2D_H2M>& used = texture ? texture : m_White;
	auto it = m_TextureSets.find(used.Raw());
	if (it == m_TextureSets.end())
	{
		H2M::RefH2M<H2M::VulkanShaderH2M> shader = m_Pipeline->GetSpecification().Shader.As<H2M::VulkanShaderH2M>();
		H2M::VulkanShaderH2M::ShaderMaterialDescriptorSet created = shader->CreateDescriptorSets();
		TextureSet set;
		set.Texture = used;
		set.Pool = created.Pool;
		set.Set = created.DescriptorSets[0];
		VkWriteDescriptorSet write = *shader->GetDescriptorSet("u_Texture");
		write.dstSet = set.Set;
		write.descriptorCount = 1;
		write.pImageInfo = &used.As<H2M::VulkanTexture2D_H2M>()->GetVulkanDescriptorInfo();
		vkUpdateDescriptorSets(H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice(), 1, &write, 0, nullptr);
		it = m_TextureSets.emplace(used.Raw(), set).first;
	}
	it->second.LastFrame = m_Frame;
	return it->second.Set;
}

void EnvMapVulkanUI::Record(VkCommandBuffer commandBuffer, const UIDrawList& list, uint32_t width, uint32_t height, float exposure,
	float huePreservation)
{
	m_Frame++;
	FreeRetired(false);
	// Textures no longer drawn: their sets go (and the references that kept them)
	for (auto it = m_TextureSets.begin(); it != m_TextureSets.end();)
	{
		if (it->second.Texture != m_White && m_Frame > it->second.LastFrame + RetireFrames)
		{
			m_Retired.push_back({ it->second.Pool, m_Frame });
			it = m_TextureSets.erase(it);
		}
		else
		{
			++it;
		}
	}
	if (list.IsEmpty() || !IsValid())
	{
		return;
	}

	const VkDeviceSize vertexBytes = list.Vertices.size() * sizeof(UIVertex);
	const VkDeviceSize indexBytes = list.Indices.size() * sizeof(uint32_t);
	Reserve(m_Vertices, vertexBytes, false);
	Reserve(m_Indices, indexBytes, true);
	// Written when the last frame is done (frames in flight: it may still draw with the buffers)
	EnvMapVulkanUpload::WriteBuffer(m_Vertices.Get(), list.Vertices.data(), (size_t)vertexBytes);
	EnvMapVulkanUpload::WriteBuffer(m_Indices.Get(), list.Indices.data(), (size_t)indexBytes);

	H2M::RefH2M<H2M::VulkanPipelineH2M> pipeline = m_Pipeline.As<H2M::VulkanPipelineH2M>();
	VkPipelineLayout layout = pipeline->GetVulkanPipelineLayout();
	vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->GetVulkanPipeline());
	VkDeviceSize offset = 0;
	const VkBuffer vertices = RHI::Vulkan::GetVkBuffer(m_Vertices.Get());
	vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertices, &offset);
	vkCmdBindIndexBuffer(commandBuffer, RHI::Vulkan::GetVkBuffer(m_Indices.Get()), 0, VK_INDEX_TYPE_UINT32);
	const glm::vec2 viewSize((float)width, (float)height);
	vkCmdPushConstants(commandBuffer, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(glm::vec2), &viewSize);
	const float tone[2] = { exposure, huePreservation }; // UI.glsl's Tone block, after the view's size
	vkCmdPushConstants(commandBuffer, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 16, sizeof(tone), tone);

	for (const UIDrawBatch& batch : list.Batches)
	{
		VkDescriptorSet set = GetTextureSet(batch.Texture);
		vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
		vkCmdDrawIndexed(commandBuffer, batch.IndexCount, 1, batch.FirstIndex, 0, 0);
		EnvMapVulkanProfiler::CountDraw(batch.IndexCount / 3);
	}
}
