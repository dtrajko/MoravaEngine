/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "VulkanRenderPass.h"

#include "Renderer/Resources/Framebuffer.h"


VulkanRenderPass::VulkanRenderPass(const RenderPassSpecification& spec)
	: m_Specification(spec) {}

VulkanRenderPass::~VulkanRenderPass() {}
