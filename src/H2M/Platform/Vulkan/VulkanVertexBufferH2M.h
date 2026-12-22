/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Renderer/VertexBufferH2M.h"

#include "VulkanAllocatorH2M.h"
#include "RHI/Vulkan/VulkanRHI.h"
#include "H2M/Core/ByteBuffer.h"


namespace H2M
{

	class VulkanVertexBufferH2M : public VertexBufferH2M
	{
	public:
		VulkanVertexBufferH2M(void* data, uint32_t size, VertexBufferUsageH2M usage = VertexBufferUsageH2M::Static);
		VulkanVertexBufferH2M(uint32_t size, VertexBufferUsageH2M usage = VertexBufferUsageH2M::Dynamic);
		virtual ~VulkanVertexBufferH2M() override;

		virtual void SetData(void* buffer, uint32_t size, uint32_t offset = 0) override;
		virtual void RT_SetData(void* buffer, uint32_t size, uint32_t offset = 0) override;
		virtual void Bind() const override {}

		virtual const VertexBufferLayoutH2M& GetLayout() const override { return m_Layout; }
		virtual void SetLayout(const VertexBufferLayoutH2M& layout) override { m_Layout = layout; }

		virtual unsigned int GetSize() const override { return m_Size; }
		virtual uint32_t GetRendererID() const override { return 0; }

		VkBuffer GetVulkanBuffer() { return RHI::Vulkan::GetVkBuffer(m_Buffer.Get()); }
		RHI::Buffer* GetBuffer() const { return m_Buffer.Get(); }
		RHI::Buffer* GetRHIBuffer() const override { return m_Buffer.Get(); }

	private:
		uint32_t m_Size = 0;
		ByteBuffer m_LocalData;

		RHI::BufferHandle m_Buffer;

		VertexBufferLayoutH2M m_Layout;
	};

}
