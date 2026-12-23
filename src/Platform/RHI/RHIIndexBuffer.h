#pragma once

#include "Renderer/Resources/IndexBuffer.h"
#include "RHI/RHIResources.h"


// The renderer's index buffers (32-bit indices) on the RHI (docs/rendering/RHI_Plan.html, W1.3), in memory the CPU writes
class RHIIndexBuffer : public IndexBuffer
{
public:
	RHIIndexBuffer(const void* data, uint32_t size);
	explicit RHIIndexBuffer(uint32_t size); // filled by SetData

	RHI::Buffer* GetRHIBuffer() const override { return m_Buffer.Get(); }

	void SetData(void* buffer, uint32_t size, uint32_t offset = 0) override;
	void Bind() const override {}

	uint32_t GetCount() const override { return m_Size / sizeof(uint32_t); }
	uint32_t GetSize() const override { return m_Size; }
	uint32_t GetRendererID() const override { return 0; } // (OpenGL's)

private:
	uint32_t m_Size = 0;
	RHI::BufferHandle m_Buffer;
};
