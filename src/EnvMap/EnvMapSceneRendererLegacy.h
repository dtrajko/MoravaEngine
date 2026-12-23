#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Core/Ref.h"
#include "Legacy/Editor/EditorCameraLegacy.h"
#include "Renderer/Resources/ShaderMaterial.h"
#include "Renderer/Resources/Texture.h"
#include "Renderer/Resources/RenderCommandBuffer.h"
#include "Renderer/Resources/RenderCommandQueue.h"
#include "Renderer/Resources/RenderPass.h"
#include "Renderer/Resources/SceneEnvironment.h"
#include "Legacy/Renderer/SceneRendererLegacy.h"

#include "Camera/FlyCamera.h"
#include "EnvMap/EditorLayerLegacy.h"
#include "EnvMap/EnvMapSharedData.h"
#include "Mesh/HazelFullscreenQuad.h"


struct EnvMapOptionsLegacy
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

struct BloomSettingsLegacy
{
	bool Enabled = true;
	float Threshold = 1.0f;
	float Knee = 0.1f;
	float UpsampleScale = 1.0f;
	float Intensity = 1.0f;
	float DirtIntensity = 1.0f;
};


class EnvMapSceneRendererLegacy
{
public:
	static void Init(std::string filepath, H2M::SceneLegacy* scene, EditorLayerLegacy* editorLayer);

	static void SetViewportSize(uint32_t width, uint32_t height);

	static void BeginScene(H2M::SceneLegacy* scene, const H2M::SceneRendererCamera& camera);
	static void EndScene();

	static void SubmitMesh(Ref<Mesh> mesh, const glm::mat4& transform = glm::mat4(1.0f), Ref<H2M::ShaderMaterial> overrideMaterial = nullptr);
	static void SubmitSelectedMesh(Ref<Mesh> mesh, const glm::mat4& transform = glm::mat4(1.0f));

	static std::pair<H2M::Ref<H2M::TextureCube>, H2M::Ref<H2M::TextureCube>> CreateEnvironmentMap(const std::string& filepath);

	static H2M::Ref<H2M::RenderPass> GetFinalRenderPass();
	static H2M::Ref<FramebufferTexture> GetFinalColorBuffer(); // originally returns H2M::Ref<H2M::Texture2D>

	// TODO: Temp
	static uint32_t GetFinalColorBufferRendererID();

	static H2M::SceneRendererOptionsLegacy& GetOptions();

	// Temporary methods from EditorLayerLegacy
	static H2M::Ref<H2M::TextureCube> GetRadianceMap();
	static H2M::Ref<H2M::TextureCube> GetIrradianceMap();
	static H2M::Ref<H2M::Texture2D> GetBRDFLUT();
	static H2M::Ref<MoravaShader> GetShaderComposite();
	static H2M::Ref<H2M::RenderPass> GetGeoPass();
	static H2M::Ref<H2M::RenderPass> GetCompositePass();
	static void CreateDrawCommand(std::string fileNameNoExt, H2M::Ref<H2M::Model> mesh);
	static H2M::SceneLightLegacy& GetActiveLight();
	static void SetActiveLight(H2M::SceneLightLegacy& light);
	static void AddToDrawList(std::string name, H2M::Ref<H2M::Model> mesh, H2M::EntityLegacy entity, glm::mat4 transform);
	static H2M::Environment Load(const std::string& filepath);
	static void SetEnvironment(H2M::Environment environment);
	static H2M::Ref<MoravaShader> GetShaderSkybox() { return s_ShaderSkybox; }
	static H2M::Ref<MoravaShader> GetShaderGrid() { return s_ShaderGrid; }
	static H2M::Ref<H2M::Texture2D> GetEnvEquirect() { return s_EnvEquirect; }
	static void SetupShaders();
	static H2M::SceneRendererCamera& GetCamera();

	static void SubmitEntity(H2M::EntityLegacy entity);

	static void SubmitEntityEnvMap(H2M::EntityLegacy entity);
	static glm::mat4 GetViewProjection();

	static void OnImGuiRender();

	// Moved from EditorLayerLegacy back to EnvMapSceneRendererLegacy
	static void FlushDrawList();
	static void GeometryPass();
	static void CompositePass();
	static void BloomBlurPass();
	static void ShadowMapPass();

private:
	static void RenderSkybox();
	static void RenderHazelGrid();
	static void RenderOutline(H2M::Ref<MoravaShader> shader, H2M::EntityLegacy entity, const glm::mat4& entityTransform, H2M::Ref<H2M::MeshPart> submesh);
	static void UpdateShaderPBRUniforms(H2M::Ref<MoravaShader> shaderHazelPBR, H2M::Ref<PBRMaterialLegacy> envMapMaterial);

public:
	static EditorLayerLegacy* s_EditorLayer;

	// From EnvironmentMap
	static H2M::Ref<MoravaShader> s_ShaderEquirectangularConversion;
	static H2M::Ref<MoravaShader> s_ShaderEnvFiltering;
	static H2M::Ref<MoravaShader> s_ShaderEnvIrradiance;
	static H2M::Ref<MoravaShader> s_ShaderGrid;
	static H2M::Ref<MoravaShader> s_ShaderSkybox;

	// Intermediate textures
	// static H2M::Ref<H2M::TextureCube> s_EnvUnfiltered;
	static H2M::Ref<H2M::Texture2D> s_EnvEquirect;
	// static H2M::Ref<H2M::TextureCube> s_EnvFiltered;
	// static H2M::Ref<H2M::TextureCube> s_IrradianceMap;

	static float s_GridScale;
	static float s_GridSize;

	static uint32_t s_FramebufferWidth;
	static uint32_t s_FramebufferHeight;

	// From SceneRenderer
	static H2M::Ref<H2M::RenderCommandBuffer> s_CommandBuffer;

	struct UBRendererData
	{
		glm::vec4 CascadeSplits;
		uint32_t TilesCountX{ 0 };
		bool ShowCascades = false;
		char Padding0[3] = { 0, 0, 0 }; // Bools are 4-bytes in GLSL
		bool SoftShadows = true;
		char Padding1[3] = { 0, 0, 0 };
		float LightSize = 0.5f;
		float MaxShadowDistance = 200.0f;
		float ShadowFade = 1.0f;
		bool CascadeFading = true;
		char Padding2[3] = { 0, 0, 0 };
		float CascadeTransitionFade = 1.0f;
		bool ShowLightComplexity = false;
		char Padding3[3] = { 0,0,0 };
	};
	static UBRendererData s_RendererDataUB;

	static float s_CascadeSplitLambda;
	static float s_CascadeFarPlaneOffset;
	static float s_CascadeNearPlaneOffset;

	static H2M::Ref<H2M::Pipeline> s_GeometryPipeline;
	static H2M::Ref<H2M::Pipeline> s_SelectedGeometryPipeline;
	static H2M::Ref<H2M::Pipeline> s_GeometryWireframePipeline;
	static H2M::Ref<H2M::Pipeline> s_GeometryWireframeOnTopPipeline;
	static H2M::Ref<H2M::Pipeline> s_PreDepthPipeline;
	static H2M::Ref<H2M::Pipeline> s_CompositePipeline;
	static H2M::Ref<H2M::Pipeline> s_ShadowPassPipelines[4];
	static H2M::Ref<H2M::ShaderMaterial> s_ShadowPassMaterial;
	static H2M::Ref<H2M::ShaderMaterial> s_PreDepthMaterial;
	static H2M::Ref<H2M::Pipeline> s_SkyboxPipeline;
	static H2M::Ref<H2M::ShaderMaterial> s_SkyboxMaterial;
	static H2M::Ref<H2M::Pipeline> s_DOFPipeline;
	static H2M::Ref<H2M::ShaderMaterial> s_DOFMaterial;

	static EnvMapOptionsLegacy s_Options;

	// Bloom compute
	static H2M::Ref<H2M::Texture2D> s_BloomComputeTextures[3];

	static bool s_ResourcesCreated;

	static BloomSettingsLegacy s_BloomSettings;
	static H2M::Ref<H2M::Texture2D> s_BloomDirtTexture;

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
	};
	
	static GPUTimeQueries s_GPUTimeQueries;

	static H2M::Ref<H2M::Renderer2D> s_Renderer2D;

};
