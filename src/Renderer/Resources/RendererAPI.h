/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Renderer/Resources/RendererCapabilities.h"
#include "Renderer/Resources/RendererTypes.h"
#include "Renderer/Resources/SceneEnvironment.h"
#include "Renderer/Resources/VertexArray.h"

#include <cstdint>
#include <string>


namespace H2M
{

	enum class RendererAPIType
	{
		None,
		Vulkan,
		OpenGL,
		DX11,
	};

	enum class PrimitiveType
	{
		None = 0, Triangles, Lines
	};

	class Pipeline;
	class ShaderMaterial;
	class Model;
	class RenderPass;


	class RendererAPI
	{
	public:
		virtual void Init() = 0;
		virtual void Shutdown() = 0;

		virtual void BeginFrame() = 0;
		virtual void EndFrame() = 0;

		virtual void BeginRenderPass(const Ref<RenderPass>& renderPass) = 0;
		virtual void EndRenderPass() = 0;
		virtual void SubmitFullscreenQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material) = 0;
		// virtual void SubmitQuad(Ref<HazelMaterial> material, const glm::mat4& transform) = 0;

		virtual void SetSceneEnvironment(Ref<Environment> environment, Ref<Image2D> shadow) = 0;

		virtual void RenderMesh(Ref<Pipeline> pipeline, Ref<Model> mesh, const glm::mat4& transform) = 0;
		virtual void RenderMeshWithoutMaterial(Ref<Pipeline> pipeline, Ref<Model> mesh, const glm::mat4& transform) = 0;
		virtual void RenderQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material, const glm::mat4& transform) = 0;

		virtual void DrawIndexed(uint32_t indexCount, PrimitiveType type, bool depthTest = true) = 0;
		virtual void DrawLines(Ref<VertexArray> vertexArray, uint32_t vertexCount) = 0;

		virtual void SetLineWidth(float width) = 0;

		virtual std::pair<Ref<TextureCube>, Ref<TextureCube>> CreateEnvironmentMap(const std::string& filepath) = 0;

		virtual RendererCapabilities GetCapabilities() = 0;

		static void Clear(float r, float g, float b, float a);
		static void SetClearColor(float r, float g, float b, float a);
		static void SetLineThickness(float thickness);

		static RendererAPIType Current() { return s_CurrentRendererAPI; }
		static void SetAPI(RendererAPIType api);

	private:
		static void LoadRequiredAssets();

	private:
		inline static RendererAPIType s_CurrentRendererAPI = RendererAPIType::Vulkan;

	};

}
