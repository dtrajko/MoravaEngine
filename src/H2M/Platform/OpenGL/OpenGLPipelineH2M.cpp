/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "OpenGLPipelineH2M.h"

#include "H2M/Renderer/RenderServices.h"

#include <GL/glew.h>


namespace H2M
{

	static GLenum ShaderDataTypeToOpenGLBaseType(ShaderDataType type)
	{
		switch (type)
		{
		case ShaderDataType::Float:    return GL_FLOAT;
		case ShaderDataType::Float2:   return GL_FLOAT;
		case ShaderDataType::Float3:   return GL_FLOAT;
		case ShaderDataType::Float4:   return GL_FLOAT;
		case ShaderDataType::Mat3:     return GL_FLOAT;
		case ShaderDataType::Mat4:     return GL_FLOAT;
		case ShaderDataType::Int:      return GL_INT;
		case ShaderDataType::Int2:     return GL_INT;
		case ShaderDataType::Int3:     return GL_INT;
		case ShaderDataType::Int4:     return GL_INT;
		case ShaderDataType::Bool:     return GL_BOOL;
		}

		Log::GetLogger()->error("Unknown ShaderDataType!");
		return 0;
	}

	OpenGLPipelineH2M::OpenGLPipelineH2M(const PipelineSpecification& spec)
		: m_Specification(spec)
	{
		Invalidate();
	}

	OpenGLPipelineH2M::~OpenGLPipelineH2M()
	{
		GLuint rendererID = m_VertexArrayRendererID;
		RenderServices::Submit([rendererID]()
		{
			glDeleteVertexArrays(1, &rendererID);
		});
	}

	void OpenGLPipelineH2M::Invalidate()
	{
		MORAVA_CORE_ASSERT(m_Specification.Layout.GetElements().size(), "Layout is empty!");

		// Ref<OpenGLPipeline> instance = this;
		// HazelRenderer::Submit([instance]() mutable
		// {
			auto& vertexArrayRendererID = this->m_VertexArrayRendererID;

			if (vertexArrayRendererID)
				glDeleteVertexArrays(1, &vertexArrayRendererID);

			glGenVertexArrays(1, &vertexArrayRendererID);
			glBindVertexArray(vertexArrayRendererID);

#if 0
			const auto& layout = instance->m_Specification.Layout;
			uint32_t attribIndex = 0;
			for (const auto& element : layout)
			{
				auto glBaseType = ShaderDataTypeToOpenGLBaseType(element.Type);
				glEnableVertexAttribArray(attribIndex);
				if (glBaseType == GL_INT)
				{
					glVertexAttribIPointer(attribIndex,
						element.GetComponentCount(),
						glBaseType,
						layout.GetStride(),
						(const void*)(intptr_t)element.Offset);
				}
				else
				{
					glVertexAttribPointer(attribIndex,
						element.GetComponentCount(),
						glBaseType,
						element.Normalized ? GL_TRUE : GL_FALSE,
						layout.GetStride(),
						(const void*)(intptr_t)element.Offset);
				}
				attribIndex++;
			}
#endif
			glBindVertexArray(0);
		// });
	}

	void OpenGLPipelineH2M::Bind()
	{
		Ref<OpenGLPipelineH2M> instance = this;
		RenderServices::Submit([instance]()
		{
			glBindVertexArray(instance->m_VertexArrayRendererID);

			const auto& layout = instance->m_Specification.Layout;
			uint32_t attribIndex = 0;
			for (const auto& element : layout)
			{
				auto glBaseType = ShaderDataTypeToOpenGLBaseType(element.Type);
				glEnableVertexAttribArray(attribIndex);
				if (glBaseType == GL_INT)
				{
					glVertexAttribIPointer(attribIndex,
						element.GetComponentCount(),
						glBaseType,
						layout.GetStride(),
						(const void*)(intptr_t)element.Offset);
				}
				else
				{
					glVertexAttribPointer(attribIndex,
						element.GetComponentCount(),
						glBaseType,
						element.Normalized ? GL_TRUE : GL_FALSE,
						layout.GetStride(),
						(const void*)(intptr_t)element.Offset);
				}
				attribIndex++;
			}
		});
	}

}
