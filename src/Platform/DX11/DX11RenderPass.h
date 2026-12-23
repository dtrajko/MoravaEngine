#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "DX11.h"

#include "Renderer/Resources/RenderPass.h"


class DX11RenderPass : public RenderPass
{
public:
	DX11RenderPass(const RenderPassSpecification& spec);
	virtual ~DX11RenderPass();

	virtual RenderPassSpecification& GetSpecification() override { return m_Specification; }
	virtual const RenderPassSpecification& GetSpecification() const override { return m_Specification; }

private:
	RenderPassSpecification m_Specification;

};
