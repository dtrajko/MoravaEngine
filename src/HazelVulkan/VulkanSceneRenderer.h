#pragma once

#include "Core/Ref.h"
#include "Legacy/Editor/EditorCameraLegacy.h"
#include "Renderer/Resources/ShaderMaterial.h"
#include "Renderer/Resources/Texture.h"
#include "Renderer/Resources/RenderCommandQueue.h"
#include "Renderer/Resources/RenderPass.h"
#include "Renderer/Resources/SceneEnvironment.h"
#include "Legacy/Renderer/SceneRendererLegacy.h"
#include "Legacy/Scene/EntityLegacy.h"

#include "Camera/FlyCamera.h"
#include "EnvMap/EnvMapSharedData.h"
#include "Mesh/HazelFullscreenQuad.h"


class VulkanSceneRenderer
{
public:
	static void Init(std::string filepath, H2M::SceneLegacy* scene);

	static void SetViewportSize(uint32_t width, uint32_t height);

	static void BeginScene(H2M::SceneLegacy* scene, const H2M::SceneRendererCamera& camera);
	static void EndScene();

	static void SubmitMesh(H2M::Ref<H2M::Model> mesh, const glm::mat4& transform = glm::mat4(1.0f), H2M::Ref<H2M::ShaderMaterial> overrideMaterial = H2M::Ref<H2M::ShaderMaterial>());
	static void SubmitSelectedMesh(H2M::Ref<H2M::Model> mesh, const glm::mat4& transform = glm::mat4(1.0f));

	static std::pair<H2M::Ref<H2M::TextureCube>, H2M::Ref<H2M::TextureCube>> CreateEnvironmentMap(const std::string& filepath);

	static H2M::Ref<H2M::RenderPass> GetFinalRenderPass();
	static FramebufferTexture* GetFinalColorBuffer(); // originally returns H2M::Ref<H2M::Texture2D>

	// TODO: Temp
	static uint32_t GetFinalColorBufferRendererID();

	static H2M::SceneRendererOptionsLegacy& GetOptions();

	// Temporary methods from EditorLayerLegacy
	static H2M::Ref<H2M::TextureCube> GetRadianceMap();
	static H2M::Ref<H2M::TextureCube> GetIrradianceMap();
	static H2M::Ref<H2M::Texture2D> GetBRDFLUT();
	static H2M::Ref<H2M::Shader> GetShaderComposite();
	static H2M::Ref<H2M::RenderPass> GetGeoPass();
	static H2M::Ref<H2M::RenderPass> GetCompositePass();
	static void CreateDrawCommand(std::string fileNameNoExt, H2M::Model* mesh);
	static H2M::SceneLightLegacy& GetActiveLight();
	static void SetActiveLight(H2M::SceneLightLegacy& light);
	static void AddToDrawList(std::string name, H2M::Ref<H2M::Model> mesh, H2M::EntityLegacy entity, glm::mat4 transform);
	static H2M::Environment Load(const std::string& filepath);
	static void SetEnvironment(H2M::Environment environment);
	static H2M::Ref<H2M::Shader> GetShaderSkybox() { return s_ShaderSkybox; }
	static H2M::Ref<H2M::Shader> GetShaderGrid() { return s_ShaderGrid; }
	static H2M::Ref<H2M::Texture2D> GetEnvEquirect() { return s_EnvEquirect; }
	static void SetupShaders();
	static H2M::SceneRendererCamera& GetCamera();

	static void SubmitEntity(H2M::EntityLegacy entity);

private:
	static void FlushDrawList();

// Moved from EditorLayerLegacy back to EnvMapSceneRendererLegacy
public:
	static void GeometryPass();
	static void CompositePass();

	static void SubmitEntityEnvMap(H2M::EntityLegacy entity);
	static glm::mat4 GetViewProjection();

private:
	static void RenderSkybox();
	static void RenderHazelGrid();
	static void RenderOutline(H2M::Ref<H2M::Shader> shader, H2M::EntityLegacy entity, const glm::mat4& entityTransform, H2M::MeshPart& submesh);
	static void UpdateShaderPBRUniforms(H2M::Ref<H2M::Shader> shaderHazelPBR, H2M::Ref<PBRMaterialLegacy> envMapMaterial);

public:
	// From EnvironmentMap
	static H2M::Ref<H2M::Shader> s_ShaderEquirectangularConversion;
	static H2M::Ref<H2M::Shader> s_ShaderEnvFiltering;
	static H2M::Ref<H2M::Shader> s_ShaderEnvIrradiance;
	static H2M::Ref<H2M::Shader> s_ShaderGrid;
	static H2M::Ref<H2M::Shader> s_ShaderSkybox;

	// Intermediate textures
	static H2M::Ref<H2M::TextureCube> s_EnvUnfiltered;
	static H2M::Ref<H2M::Texture2D> s_EnvEquirect;
	static H2M::Ref<H2M::TextureCube> s_EnvFiltered;
	static H2M::Ref<H2M::TextureCube> s_IrradianceMap;

	static float s_GridScale;
	static float s_GridSize;

	static uint32_t s_FramebufferWidth;
	static uint32_t s_FramebufferHeight;

};
