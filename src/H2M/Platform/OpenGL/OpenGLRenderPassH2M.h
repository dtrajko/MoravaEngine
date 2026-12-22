/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Renderer/RenderPass.h"


namespace H2M
{

	class OpenGLRenderPassH2M : public RenderPass
	{
	public:
		OpenGLRenderPassH2M(const RenderPassSpecification& spec);
		virtual ~OpenGLRenderPassH2M();

		virtual RenderPassSpecification& GetSpecification() override { return m_Specification; }
		virtual const RenderPassSpecification& GetSpecification() const override { return m_Specification; }

	private:
		RenderPassSpecification m_Specification;
	};

}
