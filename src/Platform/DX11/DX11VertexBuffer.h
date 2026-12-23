#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "DX11.h"
#include "DX11Device.h"

#include "Renderer/Resources/VertexBuffer.h"

// #include "Core/ByteBuffer.h"
// #include "DX11Allocator.h"


class DX11VertexBuffer : public H2M::VertexBuffer
{
public:
	DX11VertexBuffer(void* data, uint32_t stride, uint32_t count);
	DX11VertexBuffer(void* data, uint32_t size, H2M::VertexBufferUsage usage = H2M::VertexBufferUsage::Static);
	DX11VertexBuffer(uint32_t size, H2M::VertexBufferUsage usage = H2M::VertexBufferUsage::Dynamic);
	virtual ~DX11VertexBuffer();


	virtual void SetData(void* buffer, uint32_t size, uint32_t offset = 0) override {}
	virtual void RT_SetData(void* buffer, uint32_t size, uint32_t offset = 0) override {}
	virtual void Bind() const override;

	virtual const H2M::VertexBufferLayout& GetLayout() const override { return m_Layout; }
	virtual void SetLayout(const H2M::VertexBufferLayout& layout) override { m_Layout = layout; }

	virtual uint32_t GetSize() const override { return m_Stride; }
	virtual uint32_t GetRendererID() const override { return 0; }

	inline uint32_t GetStride() { return m_Stride; }
	inline uint32_t GetVertexCount() { return m_Count; };
	inline ID3D11Buffer* GetDX11Buffer() { return m_Buffer; }

private:
	// uint32_t m_Size = 0;
	// H2M::ByteBuffer m_LocalData;
	H2M::VertexBufferLayout m_Layout; // OpenGL-specific? Or it belongs to pipeline?

	uint32_t m_Stride = 0;
	uint32_t m_Count = 0;

	ID3D11Buffer* m_Buffer = nullptr; // stays null in the constructors that are not implemented yet

	friend class DX11Context;

};
