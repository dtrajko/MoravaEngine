#include "RHIIndexBuffer.h"
#include "RHIVertexBuffer.h"

#include "RHI/RHIDevice.h"


// Through a command list: a buffer in the GPU's memory gets a copy, one the CPU writes its bytes when no frame in flight
// reads it any more
static void WriteGeometryBuffer(RHI::Buffer* buffer, const void* data, uint32_t size, uint32_t offset)
{
	if (!buffer || !data || size == 0)
	{
		return;
	}
	RHI::CommandListHandle commandList = RHI::GetDevice()->CreateCommandList();
	commandList->Open();
	commandList->WriteBuffer(buffer, data, size, offset);
	commandList->Close();
	RHI::GetDevice()->ExecuteCommandList(commandList.Get());
}

// With its data (a mesh): in the GPU's own memory, copied there once. Without (written later, often each frame): the CPU
// writes it. Freed after the frames in flight that drew with it
static RHI::BufferHandle CreateGeometryBuffer(const void* data, uint32_t size, bool isIndexBuffer)
{
	RHI::Device* device = RHI::GetDevice();
	RHI::BufferDesc desc;
	desc.ByteSize = size;
	desc.IsVertexBuffer = !isIndexBuffer;
	desc.IsIndexBuffer = isIndexBuffer;
	desc.CpuAccess = data ? RHI::CpuAccess::None : RHI::CpuAccess::Write;
	desc.DebugName = isIndexBuffer ? "Index buffer" : "Vertex buffer";
	// With ray tracing every mesh can be put into an acceleration structure, and a ray hit (or the compute skinning)
	// reads the buffer by its address or as a storage buffer
	if (device->QueryFeatureSupport(RHI::Feature::RayTracingAccelStruct))
	{
		desc.IsAccelStructBuildInput = true;
		desc.IsStorageBuffer = true;
	}
	RHI::BufferHandle buffer = device->CreateBuffer(desc);
	WriteGeometryBuffer(buffer.Get(), data, size, 0);
	return buffer;
}

RHIVertexBuffer::RHIVertexBuffer(const void* data, uint32_t size)
	: m_Size(size), m_Buffer(CreateGeometryBuffer(data, size, false))
{
}

RHIVertexBuffer::RHIVertexBuffer(uint32_t size)
	: RHIVertexBuffer(nullptr, size)
{
}

void RHIVertexBuffer::SetData(void* buffer, uint32_t size, uint32_t offset)
{
	WriteGeometryBuffer(m_Buffer.Get(), buffer, size, offset);
}

RHIIndexBuffer::RHIIndexBuffer(const void* data, uint32_t size)
	: m_Size(size), m_Buffer(CreateGeometryBuffer(data, size, true))
{
}

RHIIndexBuffer::RHIIndexBuffer(uint32_t size)
	: RHIIndexBuffer(nullptr, size)
{
}

void RHIIndexBuffer::SetData(void* buffer, uint32_t size, uint32_t offset)
{
	WriteGeometryBuffer(m_Buffer.Get(), buffer, size, offset);
}
