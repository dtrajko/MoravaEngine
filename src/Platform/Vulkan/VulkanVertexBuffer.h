/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Renderer/Resources/VertexBuffer.h"

#include "VulkanAllocator.h"
#include "RHI/Vulkan/VulkanRHI.h"
#include "Core/ByteBuffer.h"


namespace H2M
{

	class VulkanVertexBuffer : public VertexBuffer
	{
	public:
		VulkanVertexBuffer(void* data, uint32_t size, VertexBufferUsage usage = VertexBufferUsage::Static);
		VulkanVertexBuffer(uint32_t size, VertexBufferUsage usage = VertexBufferUsage::Dynamic);
		virtual ~VulkanVertexBuffer() override;

		virtual void SetData(void* buffer, uint32_t size, uint32_t offset = 0) override;
		virtual void RT_SetData(void* buffer, uint32_t size, uint32_t offset = 0) override;
		virtual void Bind() const override {}

		virtual const VertexBufferLayout& GetLayout() const override { return m_Layout; }
		virtual void SetLayout(const VertexBufferLayout& layout) override { m_Layout = layout; }

		virtual unsigned int GetSize() const override { return m_Size; }
		virtual uint32_t GetRendererID() const override { return 0; }

		VkBuffer GetVulkanBuffer() { return RHI::Vulkan::GetVkBuffer(m_Buffer.Get()); }
		RHI::Buffer* GetBuffer() const { return m_Buffer.Get(); }
		RHI::Buffer* GetRHIBuffer() const override { return m_Buffer.Get(); }

	private:
		uint32_t m_Size = 0;
		ByteBuffer m_LocalData;

		RHI::BufferHandle m_Buffer;

		VertexBufferLayout m_Layout;
	};

}
