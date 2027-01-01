#pragma once

#include "RHI/Vulkan/VulkanBackend.h"
#include "RHI/Vulkan/VulkanPipelineCache.h"

#include <map>
#include <mutex>
#include <vector>


/**
 * Pipelines and the Vulkan objects render passes need. The RHI has no render pass objects: CommandList::BeginRenderPass
 * says what each target loads and stores, and the backend finds the VkRenderPass and the VkFramebuffer for it here (made
 * the first time, kept). A pipeline is made with a render pass compatible with the formats it draws into (Vulkan's
 * compatibility: the same formats and sample counts; load, store and layouts don't count).
 */
namespace RHI::Vulkan
{
	// The device's render passes and framebuffers (VulkanDevice owns one)
	class VulkanRenderPasses
	{
	public:
		// What a render pass is made from: each attachment's format, samples, load and store, and its layout (the same at
		// its beginning and end: the command list's barriers change layouts, the render pass doesn't)
		struct Attachment
		{
			VkFormat Format = VK_FORMAT_UNDEFINED;
			VkSampleCountFlagBits Samples = VK_SAMPLE_COUNT_1_BIT;
			VkAttachmentLoadOp Load = VK_ATTACHMENT_LOAD_OP_LOAD;
			VkAttachmentStoreOp Store = VK_ATTACHMENT_STORE_OP_STORE;
			VkAttachmentLoadOp StencilLoad = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
			VkAttachmentStoreOp StencilStore = VK_ATTACHMENT_STORE_OP_DONT_CARE;
			VkImageLayout Layout = VK_IMAGE_LAYOUT_UNDEFINED;
		};
		struct Key
		{
			std::vector<Attachment> Colors;
			std::vector<Attachment> Resolves;   // none, or one per color
			Attachment Depth;                   // Format UNDEFINED: none
		};

		void Init(VkDevice device) { m_Device = device; }
		void Destroy();

		VkRenderPass GetRenderPass(const Key& key);
		// For a pipeline drawing into these formats
		VkRenderPass GetCompatibleRenderPass(const FramebufferInfo& info);

		// The framebuffer of these views (the textures they are of: a texture's framebuffers go with it, ForgetTexture)
		VkFramebuffer GetFramebuffer(VkRenderPass renderPass, const std::vector<VkImageView>& views, const std::vector<Texture*>& textures,
			uint32_t width, uint32_t height, uint32_t layers);
		// The texture is being destroyed: the framebuffers with its views are too (no work in flight uses them: the texture's
		// last use is done)
		void ForgetTexture(Texture* texture);

	private:
		struct Framebuffer
		{
			VkRenderPass RenderPass = VK_NULL_HANDLE;
			std::vector<VkImageView> Views;
			std::vector<Texture*> Textures;
			uint32_t Width = 0, Height = 0, Layers = 0;
			VkFramebuffer Handle = VK_NULL_HANDLE;
		};

		VkDevice m_Device = VK_NULL_HANDLE;
		std::mutex m_Mutex;
		std::map<std::vector<uint32_t>, VkRenderPass> m_RenderPasses;
		std::vector<Framebuffer> m_Framebuffers;
	};

	// The pipeline layout of binding layouts: their descriptor set layouts at their register spaces (an empty one in a
	// space none has), and the draw constants' push constant range
	struct VulkanPipelineLayout
	{
		VkPipelineLayout Layout = VK_NULL_HANDLE;
		VkShaderStageFlags DrawConstantsStages = 0;
		uint32_t DrawConstantsSize = 0;

		bool Create(VkDevice device, const std::vector<BindingLayoutHandle>& bindingLayouts, VkDescriptorSetLayout emptySetLayout);
		void Destroy(VkDevice device);
	};

	class VulkanGraphicsPipeline final : public GraphicsPipeline, public Destroyable
	{
	public:
		VulkanGraphicsPipeline(const GraphicsPipelineDesc& desc, const FramebufferInfo& framebufferInfo) : m_Desc(desc), m_FramebufferInfo(framebufferInfo) {}

		const GraphicsPipelineDesc& GetDesc() const override { return m_Desc; }
		const FramebufferInfo& GetFramebufferInfo() const override { return m_FramebufferInfo; }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device, VkRenderPass renderPass, VkDescriptorSetLayout emptySetLayout, VulkanPipelineCache& cache);
		VkPipeline GetPipeline() const { return m_Pipeline; }
		const VulkanPipelineLayout& GetLayout() const { return m_Layout; }
		bool HasDynamicBlendConstants() const { return m_DynamicBlendConstants; }
		bool DrawsLines() const { return m_DrawsLines; } // its line width is dynamic (GraphicsState::LineWidth)
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		GraphicsPipelineDesc m_Desc;
		FramebufferInfo m_FramebufferInfo;
		VkDevice m_Device = VK_NULL_HANDLE;
		VulkanPipelineLayout m_Layout;
		VkPipeline m_Pipeline = VK_NULL_HANDLE;
		bool m_DynamicBlendConstants = false;
		bool m_DrawsLines = false;
	};

	class VulkanComputePipeline final : public ComputePipeline, public Destroyable
	{
	public:
		VulkanComputePipeline(const ComputePipelineDesc& desc) : m_Desc(desc) {}

		const ComputePipelineDesc& GetDesc() const override { return m_Desc; }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device, VkDescriptorSetLayout emptySetLayout, VulkanPipelineCache& cache);
		VkPipeline GetPipeline() const { return m_Pipeline; }
		const VulkanPipelineLayout& GetLayout() const { return m_Layout; }
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		ComputePipelineDesc m_Desc;
		VkDevice m_Device = VK_NULL_HANDLE;
		VulkanPipelineLayout m_Layout;
		VkPipeline m_Pipeline = VK_NULL_HANDLE;
	};
}
