/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Core/Base.h"
#include "Renderer/Resources/Shader.h"
#include "Renderer/Resources/RenderCommandBuffer.h"


namespace H2M
{

	class PipelineCompute : public RefCounted
	{
	public:
		virtual void Begin(Ref<RenderCommandBuffer> renderCommandBuffer = Ref<RenderCommandBuffer>()) = 0;
		virtual void End() = 0;

		virtual Ref<Shader> GetShader() = 0;

		static Ref<PipelineCompute> Create(Ref<Shader> computeShader);
	};

}
