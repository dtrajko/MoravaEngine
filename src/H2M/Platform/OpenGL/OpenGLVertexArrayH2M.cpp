/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "OpenGLVertexArrayH2M.h"

#include "H2M/Platform/OpenGL/OpenGLVertexBufferH2M.h"
#include "H2M/Renderer/RenderServices.h"

#include "Core/Log.h"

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

	OpenGLVertexArrayH2M::OpenGLVertexArrayH2M()
	{
		RenderServices::Submit([this]() {
			glCreateVertexArrays(1, &m_RendererID);
		});
	}

	OpenGLVertexArrayH2M::~OpenGLVertexArrayH2M()
	{
		// GLuint rendererID = m_RendererID;
		// RenderServices::Submit([rendererID]() {});
		{
			glDeleteVertexArrays(1, &m_RendererID);
		}
	}

	void OpenGLVertexArrayH2M::Bind() const
	{
		// Ref<const OpenGLVertexArrayH2M> instance = this;
		// RenderServices::Submit([instance]() {});
		{
			glBindVertexArray(m_RendererID);
		}
	}

	void OpenGLVertexArrayH2M::Unbind() const
	{
		// Ref<const OpenGLVertexArrayH2M> instance = this;
		// RenderServices::Submit([this]() {});
		{
			glBindVertexArray(0);
		}
	}

	void OpenGLVertexArrayH2M::AddVertexBuffer(const Ref<VertexBuffer>& vertexBuffer)
	{
		MORAVA_CORE_ASSERT(vertexBuffer->GetLayout().GetElements().size(), "Vertex Buffer has no layout!");

		Bind();
		vertexBuffer->Bind();

		Ref<OpenGLVertexArrayH2M> instance = this;
		RenderServices::Submit([instance, vertexBuffer]() mutable {
			const auto& layout = vertexBuffer->GetLayout();
			for (const auto& element : layout)
			{
				auto glBaseType = ShaderDataTypeToOpenGLBaseType(element.Type);
				glEnableVertexAttribArray(instance->m_VertexBufferIndex);
				if (glBaseType == GL_INT)
				{
					glVertexAttribIPointer(instance->m_VertexBufferIndex,
						element.GetComponentCount(),
						glBaseType,
						layout.GetStride(),
						(const void*)(intptr_t)element.Offset);
				}
				else
				{
					glVertexAttribPointer(instance->m_VertexBufferIndex,
						element.GetComponentCount(),
						glBaseType,
						element.Normalized ? GL_TRUE : GL_FALSE,
						layout.GetStride(),
						(const void*)(intptr_t)element.Offset);
				}
				instance->m_VertexBufferIndex++;
			}
		});
		m_VertexBuffers.push_back(vertexBuffer);
	}

	void OpenGLVertexArrayH2M::SetIndexBuffer(const Ref<IndexBuffer>& indexBuffer)
	{
		Bind();
		indexBuffer->Bind();

		m_IndexBuffer = indexBuffer;
	}

}
