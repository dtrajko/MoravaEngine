/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Renderer/Resources/RenderCommandBuffer.h"
#include "Legacy/Scene/ComponentsLegacy.h"
#include "Legacy/Scene/SceneLegacy.h"
#include "Renderer/Resources/Model.h"
#include "Renderer/Resources/RenderPass.h"


namespace H2M
{

	struct SceneRendererOptionsLegacy
	{
		bool ShowGrid = true;
		bool ShowSelectedInWireframe = false;

		bool ShowBoundingBoxes = false;

		enum class PhysicsColliderView
		{
			None = 0, Normal = 1, OnTop = 2
		};
		PhysicsColliderView ShowPhysicsColliders = PhysicsColliderView::None;

		//HBAO
		bool EnableHBAO = true;
		float HBAOIntensity = 1.5f;
		float HBAORadius = 1.0f;
		float HBAOBias = 0.35f;
		float HBAOBlurSharpness = 1.0f;
	};

	struct SceneRendererCamera
	{
		H2M::Camera Camera;
		glm::mat4 ViewMatrix;
		float Near, Far;
		float FOV;
	};

	struct HazelBloomSettingsLegacy
	{
		bool Enabled = true;
		float Threshold = 1.0f;
		float Knee = 0.1f;
		float UpsampleScale = 1.0f;
		float Intensity = 1.0f;
		float DirtIntensity = 1.0f;
	};

	struct SceneRendererSpecification
	{
		bool SwapChainTarget = false;
	};

	class SceneRendererLegacy : public RefCounted
	{
	public:
		SceneRendererLegacy(Ref<SceneLegacy> scene, SceneRendererSpecification specification = SceneRendererSpecification{});

		static void Init();
		static void Shutdown();

		static void SetViewportSize(uint32_t width, uint32_t height);

		static void BeginScene(const SceneLegacy* scene, const SceneRendererCamera& camera);
		static void EndScene();

		// old?
		static void SubmitMesh(MeshComponentLegacy meshComponent, TransformComponentLegacy transformComponent);
		static void SubmitSelectedMesh(MeshComponentLegacy meshComponent, TransformComponentLegacy transformComponent);

		// new?
		static void SubmitMesh(Ref<Model> mesh, const glm::mat4& transform = glm::mat4(1.0f), Ref<ShaderMaterial> overrideMaterial = Ref<ShaderMaterial>());
		static void SubmitSelectedMesh(Ref<Model> mesh, const glm::mat4& transform = glm::mat4(1.0f));

		static std::pair<Ref<TextureCube>, Ref<TextureCube>> CreateEnvironmentMap(const std::string& filepath);

		static Ref<RenderPass> GetFinalRenderPass();
		static Ref<Texture2D> GetFinalColorBuffer();

		// TODO: Temp
		static uint32_t GetFinalColorBufferRendererID();

		static SceneRendererOptionsLegacy& GetOptions();

		void OnImGuiRender();

	private:
		static void FlushDrawList();
		static void GeometryPass();
		static void CompositePass();
		static void BloomBlurPass();
		static void ShadowMapPass();

	private:
		Ref<RenderCommandBuffer> m_CommandBuffer;

		struct UBRendererData
		{
			glm::vec4 CascadeSplits;
			uint32_t TilesCountX{ 0 };
			bool ShowCascades = false;
			char Padding0[3] = { 0,0,0 }; // Bools are 4-bytes in GLSL
			bool SoftShadows = true;
			char Padding1[3] = { 0,0,0 };
			float LightSize = 0.5f;
			float MaxShadowDistance = 200.0f;
			float ShadowFade = 1.0f;
			bool CascadeFading = true;
			char Padding2[3] = { 0,0,0 };
			float CascadeTransitionFade = 1.0f;
			bool ShowLightComplexity = false;
			char Padding3[3] = { 0,0,0 };
		} RendererDataUB;

		float CascadeSplitLambda = 0.92f;
		float CascadeFarPlaneOffset = 50.0f, CascadeNearPlaneOffset = -50.0f;

		Ref<Pipeline> m_GeometryPipeline;
		Ref<Pipeline> m_SelectedGeometryPipeline;
		Ref<Pipeline> m_GeometryWireframePipeline;
		Ref<Pipeline> m_GeometryWireframeOnTopPipeline;
		Ref<Pipeline> m_PreDepthPipeline;
		Ref<Pipeline> m_CompositePipeline;
		Ref<Pipeline> m_ShadowPassPipelines[4];
		Ref<MaterialLegacy> m_ShadowPassMaterial;
		Ref<MaterialLegacy> m_PreDepthMaterial;
		Ref<Pipeline> m_SkyboxPipeline;
		Ref<MaterialLegacy> m_SkyboxMaterial;

		Ref<Pipeline> m_DOFPipeline;
		Ref<MaterialLegacy> m_DOFMaterial;

		SceneRendererOptionsLegacy m_Options;

		// Jump Flood Pass

		// Bloom compute
		Ref<Texture2D> m_BloomComputeTextures[3];

		bool m_ResourcesCreated = false;

		HazelBloomSettingsLegacy m_BloomSettings;
		Ref<Texture2D> m_BloomDirtTexture;

		struct GPUTimeQueries
		{
			uint32_t ShadowMapPassQuery = 0;
			uint32_t DepthPrePassQuery = 0;
			uint32_t LightCullingPassQuery = 0;
			uint32_t GeometryPassQuery = 0;
			uint32_t HBAOPassQuery = 0;
			uint32_t BloomComputePassQuery = 0;
			uint32_t JumpFloodPassQuery = 0;
			uint32_t CompositePassQuery = 0;
		} m_GPUTimeQueries;
	};

}
