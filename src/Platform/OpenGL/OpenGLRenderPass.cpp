/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "OpenGLRenderPass.h"

#include "Renderer/Resources/Framebuffer.h"


namespace H2M
{

	OpenGLRenderPass::OpenGLRenderPass(const RenderPassSpecification& spec)
		: m_Specification(spec) {}

	OpenGLRenderPass::~OpenGLRenderPass() {}

}
