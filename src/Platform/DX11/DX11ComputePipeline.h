#pragma once

#include "DX11.h"

#include "Renderer/Resources/Shader.h"

#include "DX11Shader.h"
#include "DX11Texture2D.h"


class DX11ComputePipeline : public H2M::RefCounted
{
public:
	DX11ComputePipeline(H2M::Ref<H2M::Shader> computeShader);
	~DX11ComputePipeline();

	void Execute();

	void Begin();
	void Dispatch();
	void End();

	H2M::Ref<H2M::Shader> GetShader() { return m_Shader; }

	void SetPushConstants(const void* data, uint32_t size);

private:
	void CreatePipeline();

private:
	H2M::Ref<H2M::Shader> m_Shader;

};
