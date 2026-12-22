/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Renderer/RenderPass.h"

#include "VulkanH2M.h"


namespace H2M {

	class VulkanRenderPassH2M : public RenderPass
	{
	public:
		VulkanRenderPassH2M(const RenderPassSpecification& spec);
		virtual ~VulkanRenderPassH2M();

		virtual RenderPassSpecification& GetSpecification() override { return m_Specification; }
		virtual const RenderPassSpecification& GetSpecification() const override { return m_Specification; }

	private:
		RenderPassSpecification m_Specification;
	};

}
