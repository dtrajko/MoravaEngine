#pragma once

#include "Renderer/Resources/VertexBuffer.h"
#include "RHI/RHIResources.h"


// The renderer's vertex buffers on the RHI (docs/rendering/RHI_Plan.html, W1.3), in memory the CPU writes
class RHIVertexBuffer : public VertexBuffer
{
public:
	RHIVertexBuffer(const void* data, uint32_t size);
	explicit RHIVertexBuffer(uint32_t size); // filled by SetData

	RHI::Buffer* GetRHIBuffer() const override { return m_Buffer.Get(); }

	void SetData(void* buffer, uint32_t size, uint32_t offset = 0) override;
	void RT_SetData(void* buffer, uint32_t size, uint32_t offset = 0) override { SetData(buffer, size, offset); }
	void Bind() const override {}

	uint32_t GetSize() const override { return m_Size; }
	uint32_t GetRendererID() const override { return 0; } // (OpenGL's)

	const VertexBufferLayout& GetLayout() const override { return m_Layout; }
	void SetLayout(const VertexBufferLayout& layout) override { m_Layout = layout; }

private:
	uint32_t m_Size = 0;
	RHI::BufferHandle m_Buffer;
	VertexBufferLayout m_Layout;
};
