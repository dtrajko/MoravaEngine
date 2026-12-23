#pragma once

#include "DX11.h"

#include "Renderer/Resources/Shader.h"

#include "DX11Shader.h"
#include "DX11Texture2D.h"


class DX11ComputePipeline : public RefCounted
{
public:
	DX11ComputePipeline(Ref<Shader> computeShader);
	~DX11ComputePipeline();

	void Execute();

	void Begin();
	void Dispatch();
	void End();

	Ref<Shader> GetShader() { return m_Shader; }

	void SetPushConstants(const void* data, uint32_t size);

private:
	void CreatePipeline();

private:
	Ref<Shader> m_Shader;

};
