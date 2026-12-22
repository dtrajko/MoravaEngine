#pragma once

#include "RendererBasic.h"

#include "Deferred/GBufferLegacy.h"
#include "Deferred/FramebufferSSAO.h"
#include "Mesh/Block.h"


class RendererDeferredOGL : public RendererBasic
{

public:
	RendererDeferredOGL();
	~RendererDeferredOGL();

	virtual void Init(AppScene* scene) override;

	virtual void BeginFrame() override;
	virtual void WaitAndRender(float deltaTime, Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix) override;

	void ForwardPass(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);

	virtual void SetShaders() override;

	void GeometryPass(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);
	void LightPass(Window* mainWindow, AppScene* scene, glm::mat4 projectionMatrix);

private:
	void SetupTextures();
	void SetupTextureSlots();
	void SetupMeshes();

	void CreateBuffers();

private:
	GBufferLegacy m_gbuffer;
	FramebufferSSAO m_FramebufferSSAO;

	uint32_t m_TextureSlot_Diffuse;

	H2M::Ref<MoravaShader> m_ShaderForwardBasic;
	H2M::Ref<MoravaShader> m_ShaderGeometryPass;

	H2M::Ref<Mesh> m_MeshBlock;

	uint32_t m_WindowWidthOld = 0;
	uint32_t m_WindowHeightOld = 0;

};
