/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Legacy/Renderer/SceneRendererLegacy.h"
#include "Legacy/Scene/SceneLegacy.h"

#include "Legacy/Scene/ComponentsLegacy.h"


namespace H2M {

	struct SceneRendererOptionsVulkan
	{
		bool ShowGrid = true;
		bool ShowSelectedInWireframe = false;

		enum class PhysicsColliderView
		{
			None = 0,
			Normal = 1,
			OnTop = 2,
		};

		PhysicsColliderView ShowPhysicsColliders = PhysicsColliderView::None;
		glm::vec4 PhysicsColliderColor = glm::vec4{ 0.2f, 1.0f, 0.2f, 1.0f };

		// HBAO
		bool EnableHBAO = true;
		float HBAOIntensity = 1.5f;
		float HBAORadius = 1.0f;
		float HBAOBias = 0.35f;
		float HBAOBlurSharpness = 1.0f;

		bool ShowBoundingBoxes = false;
	};

	struct SceneRendererCameraVulkan
	{
		H2M::Camera Camera;
		glm::mat4 ViewMatrix;
		float Near, Far;
		float FOV;
	};

	struct BloomSettingsVulkan
	{
		bool Enabled = true;
		float Threshold = 1.0f;
		float Knee = 0.1f;
		float UpsampleScale = 1.0f;
		float Intensity = 1.0f;
		float DirtIntensity = 1.0f;
	};

	struct SceneRendererSpecificationVulkan
	{
		bool SwapChainTarget = false;
	};

	class SceneRendererVulkan : public RefCounted
	{
	public:
		SceneRendererVulkan(Ref<SceneLegacy> scene, SceneRendererSpecificationVulkan specification = SceneRendererSpecificationVulkan{});

		static void Init();
		static void Shutdown();

		void SetScene(Ref<SceneLegacy> scene);

		static void SetViewportSize(uint32_t width, uint32_t height);

		static void BeginScene(const SceneLegacy* scene, const SceneRendererCameraVulkan& camera);
		static void EndScene();
		void UpdateHBAOData();

		static void SubmitMesh(MeshComponentLegacy meshComponent, TransformComponentLegacy transformComponent);
		static void SubmitSelectedMesh(MeshComponentLegacy meshComponent, TransformComponentLegacy transformComponent);

		static void SubmitMesh(Ref<Model> mesh, const glm::mat4& transform = glm::mat4(1.0f), Ref<ShaderMaterial> overrideMaterial = Ref<ShaderMaterial>());
		static void SubmitSelectedMesh(Ref<Model> mesh, const glm::mat4& transform = glm::mat4(1.0f));

		static Ref<RenderPass> GetFinalRenderPass();
		static Ref<Texture2D> GetFinalPassImage(); // previously: GetFinalColorBuffer

		static SceneRendererOptionsVulkan& GetOptions();

		void SetLineWidth(float width);

		static void WaitForThreads();

private:
		static void FlushDrawList();
		static void GeometryPass();
		static void CompositePass();
		static void BloomBlurPass();
		static void ShadowMapPass();

	private:
		Ref<SceneLegacy> m_Scene;
		SceneRendererSpecificationVulkan m_Specification;
		Ref<RenderCommandBuffer> m_CommandBuffer;

	private:
		bool m_NeedsResize = false;
		bool m_Active = false;
		bool m_ResourcesCreated = false;

		float m_LineWidth = 2.0f;

	};

}
