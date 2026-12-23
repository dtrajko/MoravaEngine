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
#include "EnvMap/EditorSharedDataLegacy.h"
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


class SceneRendererOpenGLLegacy
{
public:
	static void Init(std::string filepath, SceneLegacy* scene, EditorLayerLegacy* editorLayer);

	static void SetViewportSize(uint32_t width, uint32_t height);

	static void BeginScene(SceneLegacy* scene, const SceneRendererCamera& camera);
	static void EndScene();

	static void SubmitMesh(std::shared_ptr<Mesh> mesh, const glm::mat4& transform = glm::mat4(1.0f), std::shared_ptr<ShaderMaterial> overrideMaterial = nullptr);
	static void SubmitSelectedMesh(std::shared_ptr<Mesh> mesh, const glm::mat4& transform = glm::mat4(1.0f));

	static std::pair<Ref<TextureCube>, Ref<TextureCube>> CreateEnvironmentMap(const std::string& filepath);

	static Ref<RenderPass> GetFinalRenderPass();
	static Ref<FramebufferTexture> GetFinalColorBuffer(); // originally returns Ref<Texture2D>

	// TODO: Temp
	static uint32_t GetFinalColorBufferRendererID();

	static SceneRendererOptionsLegacy& GetOptions();

	// Temporary methods from EditorLayerLegacy
	static Ref<TextureCube> GetRadianceMap();
	static Ref<TextureCube> GetIrradianceMap();
	static Ref<Texture2D> GetBRDFLUT();
	static Ref<MoravaShader> GetShaderComposite();
	static Ref<RenderPass> GetGeoPass();
	static Ref<RenderPass> GetCompositePass();
	static void CreateDrawCommand(std::string fileNameNoExt, Ref<Model> mesh);
	static SceneLightLegacy& GetActiveLight();
	static void SetActiveLight(SceneLightLegacy& light);
	static void AddToDrawList(std::string name, Ref<Model> mesh, EntityLegacy entity, glm::mat4 transform);
	static Environment Load(const std::string& filepath);
	static void SetEnvironment(Environment environment);
	static Ref<MoravaShader> GetShaderSkybox() { return s_ShaderSkybox; }
	static Ref<MoravaShader> GetShaderGrid() { return s_ShaderGrid; }
	static Ref<Texture2D> GetEnvEquirect() { return s_EnvEquirect; }
	static void SetupShaders();
	static SceneRendererCamera& GetCamera();

	static void SubmitEntity(EntityLegacy entity);

	static void SubmitEntityEnvMap(EntityLegacy entity);
	static glm::mat4 GetViewProjection();

	static void OnImGuiRender();

	// Moved from EditorLayerLegacy back to SceneRendererOpenGLLegacy
	static void FlushDrawList();
	static void GeometryPass();
	static void CompositePass();
	static void BloomBlurPass();
	static void ShadowMapPass();

private:
	static void RenderSkybox();
	static void RenderHazelGrid();
	static void RenderOutline(Ref<MoravaShader> shader, EntityLegacy entity, const glm::mat4& entityTransform, Ref<MeshPart> submesh);
	static void UpdateShaderPBRUniforms(Ref<MoravaShader> shaderHazelPBR, Ref<PBRMaterialLegacy> envMapMaterial);

public:
	static EditorLayerLegacy* s_EditorLayer;

	// From EnvironmentMap
	static Ref<MoravaShader> s_ShaderEquirectangularConversion;
	static Ref<MoravaShader> s_ShaderEnvFiltering;
	static Ref<MoravaShader> s_ShaderEnvIrradiance;
	static Ref<MoravaShader> s_ShaderGrid;
	static Ref<MoravaShader> s_ShaderSkybox;

	// Intermediate textures
	// static Ref<TextureCube> s_EnvUnfiltered;
	static Ref<Texture2D> s_EnvEquirect;
	// static Ref<TextureCube> s_EnvFiltered;
	// static Ref<TextureCube> s_IrradianceMap;

	static float s_GridScale;
	static float s_GridSize;

	static uint32_t s_FramebufferWidth;
	static uint32_t s_FramebufferHeight;

	// From SceneRenderer
	static Ref<RenderCommandBuffer> s_CommandBuffer;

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

	static Ref<Pipeline> s_GeometryPipeline;
	static Ref<Pipeline> s_SelectedGeometryPipeline;
	static Ref<Pipeline> s_GeometryWireframePipeline;
	static Ref<Pipeline> s_GeometryWireframeOnTopPipeline;
	static Ref<Pipeline> s_PreDepthPipeline;
	static Ref<Pipeline> s_CompositePipeline;
	static Ref<Pipeline> s_ShadowPassPipelines[4];
	static Ref<ShaderMaterial> s_ShadowPassMaterial;
	static Ref<ShaderMaterial> s_PreDepthMaterial;
	static Ref<Pipeline> s_SkyboxPipeline;
	static Ref<ShaderMaterial> s_SkyboxMaterial;
	static Ref<Pipeline> s_DOFPipeline;
	static Ref<ShaderMaterial> s_DOFMaterial;

	static EnvMapOptionsLegacy s_Options;

	// Bloom compute
	static Ref<Texture2D> s_BloomComputeTextures[3];

	static bool s_ResourcesCreated;

	static BloomSettingsLegacy s_BloomSettings;
	static Ref<Texture2D> s_BloomDirtTexture;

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

	static Ref<Renderer2D> s_Renderer2D;

};
