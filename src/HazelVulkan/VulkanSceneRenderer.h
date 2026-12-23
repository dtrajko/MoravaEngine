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
#include "EnvMap/EditorSharedDataLegacy.h"
#include "Mesh/HazelFullscreenQuad.h"


class VulkanSceneRenderer
{
public:
	static void Init(std::string filepath, SceneLegacy* scene);

	static void SetViewportSize(uint32_t width, uint32_t height);

	static void BeginScene(SceneLegacy* scene, const SceneRendererCamera& camera);
	static void EndScene();

	static void SubmitMesh(Ref<Model> mesh, const glm::mat4& transform = glm::mat4(1.0f), Ref<ShaderMaterial> overrideMaterial = Ref<ShaderMaterial>());
	static void SubmitSelectedMesh(Ref<Model> mesh, const glm::mat4& transform = glm::mat4(1.0f));

	static std::pair<Ref<TextureCube>, Ref<TextureCube>> CreateEnvironmentMap(const std::string& filepath);

	static Ref<RenderPass> GetFinalRenderPass();
	static FramebufferTexture* GetFinalColorBuffer(); // originally returns Ref<Texture2D>

	// TODO: Temp
	static uint32_t GetFinalColorBufferRendererID();

	static SceneRendererOptionsLegacy& GetOptions();

	// Temporary methods from EditorLayerLegacy
	static Ref<TextureCube> GetRadianceMap();
	static Ref<TextureCube> GetIrradianceMap();
	static Ref<Texture2D> GetBRDFLUT();
	static Ref<Shader> GetShaderComposite();
	static Ref<RenderPass> GetGeoPass();
	static Ref<RenderPass> GetCompositePass();
	static void CreateDrawCommand(std::string fileNameNoExt, Model* mesh);
	static SceneLightLegacy& GetActiveLight();
	static void SetActiveLight(SceneLightLegacy& light);
	static void AddToDrawList(std::string name, Ref<Model> mesh, EntityLegacy entity, glm::mat4 transform);
	static Environment Load(const std::string& filepath);
	static void SetEnvironment(Environment environment);
	static Ref<Shader> GetShaderSkybox() { return s_ShaderSkybox; }
	static Ref<Shader> GetShaderGrid() { return s_ShaderGrid; }
	static Ref<Texture2D> GetEnvEquirect() { return s_EnvEquirect; }
	static void SetupShaders();
	static SceneRendererCamera& GetCamera();

	static void SubmitEntity(EntityLegacy entity);

private:
	static void FlushDrawList();

// Moved from EditorLayerLegacy back to SceneRendererOpenGLLegacy
public:
	static void GeometryPass();
	static void CompositePass();

	static void SubmitEntityEnvMap(EntityLegacy entity);
	static glm::mat4 GetViewProjection();

private:
	static void RenderSkybox();
	static void RenderHazelGrid();
	static void RenderOutline(Ref<Shader> shader, EntityLegacy entity, const glm::mat4& entityTransform, MeshPart& submesh);
	static void UpdateShaderPBRUniforms(Ref<Shader> shaderHazelPBR, Ref<PBRMaterialLegacy> envMapMaterial);

public:
	// From EnvironmentMap
	static Ref<Shader> s_ShaderEquirectangularConversion;
	static Ref<Shader> s_ShaderEnvFiltering;
	static Ref<Shader> s_ShaderEnvIrradiance;
	static Ref<Shader> s_ShaderGrid;
	static Ref<Shader> s_ShaderSkybox;

	// Intermediate textures
	static Ref<TextureCube> s_EnvUnfiltered;
	static Ref<Texture2D> s_EnvEquirect;
	static Ref<TextureCube> s_EnvFiltered;
	static Ref<TextureCube> s_IrradianceMap;

	static float s_GridScale;
	static float s_GridSize;

	static uint32_t s_FramebufferWidth;
	static uint32_t s_FramebufferHeight;

};
