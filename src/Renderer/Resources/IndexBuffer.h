/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Core/Base.h"
#include "Core/Assertions.h"
#include "Core/Ref.h"
#include "RendererTypes.h"

#include "Core/Log.h"

#include <string>
#include <vector>

namespace RHI
{
	class Buffer;
	class Texture;
}


class IndexBuffer : public RefCounted
{
public:
	virtual ~IndexBuffer() {}

	// The RHI's object behind it (the Vulkan build's; null on the old graphics APIs): what the RHI's passes bind
	virtual RHI::Buffer* GetRHIBuffer() const { return nullptr; }

	virtual void SetData(void* buffer, uint32_t size, uint32_t offset = 0) = 0;
	virtual void Bind() const = 0;

	virtual uint32_t GetCount() const = 0;

	virtual uint32_t GetSize() const = 0;
	virtual uint32_t GetRendererID() const = 0;

	static Ref<IndexBuffer> Create(uint32_t size);
	static Ref<IndexBuffer> Create(void* data, uint32_t size = 0);
	// The edges of these triangles as a line list: index i of a triangle's becomes indices 2i and 2i + 1. A wireframe where
	// the graphics API has no wireframe fill (WebGPU)
	static Ref<IndexBuffer> CreateEdges(const uint32_t* triangleIndices, uint32_t count);

};
