/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "OpenGLVertexBufferH2M.h"

#include "H2M/Core/Assertions.h"

#include <GL/glew.h>


namespace H2M
{

	//////////////////////////////////////////////////////////////////////////////////
	// VertexBuffer
	//////////////////////////////////////////////////////////////////////////////////

	static GLenum OpenGLUsage(VertexBufferUsage usage)
	{
		switch (usage)
		{
		case VertexBufferUsage::Static:    return GL_STATIC_DRAW;
		case VertexBufferUsage::Dynamic:   return GL_DYNAMIC_DRAW;
		}
		MORAVA_CORE_ASSERT(false, "Unknown vertex buffer usage");
		return 0;
	}

	OpenGLVertexBufferH2M::OpenGLVertexBufferH2M(void* data, uint32_t size, VertexBufferUsage usage)
		: m_Size(size), m_Usage(usage)
	{
		m_LocalData = ByteBuffer::Copy(data, size);

		glCreateBuffers(1, &m_RendererID);
		glNamedBufferData(m_RendererID, m_Size, m_LocalData.Data, OpenGLUsage(m_Usage));
	}

	OpenGLVertexBufferH2M::OpenGLVertexBufferH2M(uint32_t size, VertexBufferUsage usage)
		: m_Size(size), m_Usage(usage)
	{
		glCreateBuffers(1, &m_RendererID);
		glNamedBufferData(m_RendererID, m_Size, nullptr, OpenGLUsage(m_Usage));
	}

	OpenGLVertexBufferH2M::~OpenGLVertexBufferH2M()
	{
		glDeleteBuffers(1, &m_RendererID);
	}

	void OpenGLVertexBufferH2M::SetData(void* data, uint32_t size, uint32_t offset)
	{
		m_LocalData = ByteBuffer::Copy(data, size);
		m_Size = size;
		glNamedBufferSubData(m_RendererID, offset, m_Size, m_LocalData.Data);
	}

	void OpenGLVertexBufferH2M::RT_SetData(void* buffer, uint32_t size, uint32_t offset)
	{
	}

	void OpenGLVertexBufferH2M::Bind() const
	{
		glBindBuffer(GL_ARRAY_BUFFER, m_RendererID);
	}

}
