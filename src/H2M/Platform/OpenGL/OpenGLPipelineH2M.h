/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Renderer/Pipeline.h"


namespace H2M
{

	class OpenGLPipelineH2M : public Pipeline
	{
	public:
		OpenGLPipelineH2M(const PipelineSpecification& spec);
		virtual ~OpenGLPipelineH2M();

		virtual PipelineSpecification& GetSpecification() { return m_Specification; }
		virtual const PipelineSpecification& GetSpecification() const { return m_Specification; }

		virtual void Invalidate() override;

		// TEMP: remove this when render command buffers are a thing
		virtual void Bind() override;

	private:
		PipelineSpecification m_Specification;
		uint32_t m_VertexArrayRendererID = 0;

	};

}
