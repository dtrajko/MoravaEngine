/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Renderer/Resources/RendererAPI.h"
#include "Renderer/Resources/RendererCapabilities.h"


namespace H2M
{

	class OpenGLRenderer : public RendererAPI
	{
	public:
		virtual void Init() override;
		virtual void Shutdown() override;

		virtual void BeginFrame() override;
		virtual void EndFrame() override;

		virtual void BeginRenderPass(const Ref<RenderPass>& renderPass) override;
		virtual void EndRenderPass() override;
		virtual void SubmitFullscreenQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material) override;

		virtual void SetSceneEnvironment(Ref<Environment> environment, Ref<Image2D> shadow) override;

		virtual void RenderMesh(Ref<Pipeline> pipeline, Ref<Model> mesh, const glm::mat4& transform) override;
		virtual void RenderMeshWithoutMaterial(Ref<Pipeline> pipeline, Ref<Model> mesh, const glm::mat4& transform) override;
		virtual void RenderQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material, const glm::mat4& transform) override;

		virtual void DrawIndexed(uint32_t indexCount, PrimitiveType type, bool depthTest = true) override;
		virtual void DrawLines(Ref<VertexArray> vertexArray, uint32_t vertexCount) override;

		virtual void SetLineWidth(float width) override;

		virtual std::pair<Ref<TextureCube>, Ref<TextureCube>> CreateEnvironmentMap(const std::string& filepath) override;

		virtual RendererCapabilities GetCapabilities() override;

	};

}
