/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Core/Base.h"
#include "H2M/Core/Ref.h"

#include <string>


namespace H2M
{

	class FramebufferH2M;

	struct RenderPassSpecificationH2M
	{
		Ref<FramebufferH2M> TargetFramebuffer;
		std::string DebugName;
	};

	class RenderPassH2M : public RefCounted
	{
	public:
		virtual ~RenderPassH2M() = default;

		virtual RenderPassSpecificationH2M& GetSpecification() = 0;
		virtual const RenderPassSpecificationH2M& GetSpecification() const = 0;

		static Ref<RenderPassH2M> Create(const RenderPassSpecificationH2M& spec);
	};

}
