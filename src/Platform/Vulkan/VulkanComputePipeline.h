/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "VulkanShader.h"
#include "VulkanTexture.h"

#include "vulkan/vulkan.h"


namespace H2M
{

	class VulkanComputePipeline : public RefCounted
	{
	public:
		VulkanComputePipeline(Ref<Shader> computeShader);
		~VulkanComputePipeline();

		void Execute(VkDescriptorSet* descriptorSets, uint32_t descriptorSetCount, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ);

		void Begin();
		void Dispatch(VkDescriptorSet descriptorSet, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ);
		void End();

		Ref<VulkanShader> GetShader() { return m_Shader; }

		// For a dispatch recorded into the caller's own command buffer (Begin / Dispatch / End record into, and submit, one of
		// the pipeline's)
		VkPipeline GetVulkanPipeline() const { return m_ComputePipeline; }
		VkPipelineLayout GetVulkanPipelineLayout() const { return m_ComputePipelineLayout; }

		void SetPushConstants(const void* data, uint32_t size);
		void CreatePipeline();

	private:
		Ref<VulkanShader> m_Shader;

		VkPipelineLayout m_ComputePipelineLayout = nullptr;
		VkPipelineCache m_PipelineCache = nullptr;
		VkPipeline m_ComputePipeline = nullptr;

		VkCommandBuffer m_ActiveComputeCommandBuffer = nullptr;
	};

}
