/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Core/Base.h"
#include "H2M/Renderer/ShaderH2M.h"
#include "H2M/Renderer/RenderCommandBufferH2M.h"


namespace H2M
{

	class PipelineComputeH2M : public RefCounted
	{
	public:
		virtual void Begin(Ref<RenderCommandBufferH2M> renderCommandBuffer = Ref<RenderCommandBufferH2M>()) = 0;
		virtual void End() = 0;

		virtual Ref<ShaderH2M> GetShader() = 0;

		static Ref<PipelineComputeH2M> Create(Ref<ShaderH2M> computeShader);
	};

}
