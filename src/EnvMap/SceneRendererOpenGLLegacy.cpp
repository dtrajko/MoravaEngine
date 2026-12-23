#include "SceneRendererOpenGLLegacy.h"
#include "Core/EnginePaths.h"

#include "Core/Assertions.h"
#include "Legacy/Editor/ImGuiProperties.h"
#if defined(GRAPHICS_API_OPENGL)
#include "Platform/OpenGL/OpenGLRenderPass.h"
#include "Platform/OpenGL/OpenGLShader.h"
#include "Platform/OpenGL/OpenGLTexture.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#endif
#include "Renderer/Resources/Shader.h"
#include "Renderer/Resources/Renderer2D.h"
#include "Renderer/Resources/Model.h"
#include "Renderer/Resources/RenderServices.h"
#include "Legacy/Scene/ComponentsLegacy.h"
#include "Legacy/Scene/SceneLegacy.h"

#include "Core/Application.h"
#include "Core/Log.h"
#include "Core/ResourceManager.h"
#include "EnvMap/EditorLayerLegacy.h"
#include "ImGui/ImGuiWrapper.h"
#include "Material/MaterialLibraryLegacy.h"
#include "Legacy/Renderer/RendererBasic.h"
#include "Shader/MoravaShaderLibrary.h"


EditorLayerLegacy* SceneRendererOpenGLLegacy::s_EditorLayer;

Ref<MoravaShader> SceneRendererOpenGLLegacy::s_ShaderEquirectangularConversion;
Ref<MoravaShader> SceneRendererOpenGLLegacy::s_ShaderEnvFiltering;
Ref<MoravaShader> SceneRendererOpenGLLegacy::s_ShaderEnvIrradiance;
Ref<MoravaShader> SceneRendererOpenGLLegacy::s_ShaderGrid;
Ref<MoravaShader> SceneRendererOpenGLLegacy::s_ShaderSkybox;
// Ref<TextureCube> SceneRendererOpenGLLegacy::s_EnvUnfiltered;
Ref<Texture2D> SceneRendererOpenGLLegacy::s_EnvEquirect;
// Ref<TextureCube> SceneRendererOpenGLLegacy::s_EnvFiltered;
// Ref<TextureCube> SceneRendererOpenGLLegacy::s_IrradianceMap;
float SceneRendererOpenGLLegacy::s_GridScale = 16.025f;
float SceneRendererOpenGLLegacy::s_GridSize = 0.025f;
uint32_t SceneRendererOpenGLLegacy::s_FramebufferWidth = 1280;
uint32_t SceneRendererOpenGLLegacy::s_FramebufferHeight = 720;

// variables from SceneRenderer
Ref<RenderCommandBuffer> SceneRendererOpenGLLegacy::s_CommandBuffer;

SceneRendererOpenGLLegacy::UBRendererData SceneRendererOpenGLLegacy::s_RendererDataUB;

float SceneRendererOpenGLLegacy::s_CascadeSplitLambda = 0.92f;
float SceneRendererOpenGLLegacy::s_CascadeFarPlaneOffset = 50.0f;
float SceneRendererOpenGLLegacy::s_CascadeNearPlaneOffset = -50.0f;

Ref<Pipeline> SceneRendererOpenGLLegacy::s_GeometryPipeline;
Ref<Pipeline> SceneRendererOpenGLLegacy::s_SelectedGeometryPipeline;
Ref<Pipeline> SceneRendererOpenGLLegacy::s_GeometryWireframePipeline;
Ref<Pipeline> SceneRendererOpenGLLegacy::s_GeometryWireframeOnTopPipeline;
Ref<Pipeline> SceneRendererOpenGLLegacy::s_PreDepthPipeline;
Ref<Pipeline> SceneRendererOpenGLLegacy::s_CompositePipeline;
Ref<Pipeline> SceneRendererOpenGLLegacy::s_ShadowPassPipelines[4];
Ref<ShaderMaterial> SceneRendererOpenGLLegacy::s_ShadowPassMaterial;
Ref<ShaderMaterial> SceneRendererOpenGLLegacy::s_PreDepthMaterial;
Ref<Pipeline> SceneRendererOpenGLLegacy::s_SkyboxPipeline;
Ref<ShaderMaterial> SceneRendererOpenGLLegacy::s_SkyboxMaterial;
Ref<Pipeline> SceneRendererOpenGLLegacy::s_DOFPipeline;
Ref<ShaderMaterial> SceneRendererOpenGLLegacy::s_DOFMaterial;

EnvMapOptionsLegacy SceneRendererOpenGLLegacy::s_Options;

Ref<Texture2D> SceneRendererOpenGLLegacy::s_BloomComputeTextures[3];

bool SceneRendererOpenGLLegacy::s_ResourcesCreated = false;

BloomSettingsLegacy SceneRendererOpenGLLegacy::s_BloomSettings;
Ref<Texture2D> SceneRendererOpenGLLegacy::s_BloomDirtTexture;

SceneRendererOpenGLLegacy::GPUTimeQueries SceneRendererOpenGLLegacy::s_GPUTimeQueries;

Ref<Renderer2D> SceneRendererOpenGLLegacy::s_Renderer2D;


struct SceneRendererOpenGLData
{
    const SceneLegacy* ActiveScene = nullptr;
    struct SceneInfo
    {
        SceneRendererCamera SceneCamera;

        // Resources
        std::shared_ptr<ShaderMaterial> HazelSkyboxMaterial;
        MaterialLegacy* SkyboxMaterial;
        Environment SceneEnvironment;
        SceneLightLegacy ActiveLight;
    } SceneData;

    Ref<Texture2D> BRDFLUT;

    Ref<MoravaShader> CompositeShader;

    Ref<RenderPass> GeoPass;
    Ref<RenderPass> CompositePass;
    Ref<RenderPass> ActiveRenderPass;

    struct DrawCommand
    {
        std::string Name;
        Ref<Model> MeshPtr;
        MaterialLegacy* MaterialPtr;
        glm::mat4 Transform;
    };
    std::vector<DrawCommand> DrawList;
    std::vector<DrawCommand> SelectedMeshDrawList;

    // Grid
    MaterialLegacy* GridMaterial;
    // std::shared_ptr<Shader> HazelGridShader;
    // std::shared_ptr<MoravaShader> GridShader;
    std::shared_ptr<ShaderMaterial> OutlineMaterial;

    SceneRendererOptionsLegacy Options;

    // Renderer data
    RenderCommandQueue* m_CommandQueue;
};

static SceneRendererOpenGLData s_Data;

void SceneRendererOpenGLLegacy::Init(std::string filepath, SceneLegacy* scene, EditorLayerLegacy* editorLayer)
{
    SceneLegacy::s_SubmitEntity = &SceneRendererOpenGLLegacy::SubmitEntity; // the scene's meshes are drawn here

    s_EditorLayer = editorLayer;

    s_Data.ActiveScene = scene;

    SetupShaders();

    s_Data.SceneData.SceneEnvironment = Load(filepath);
    SetEnvironment(s_Data.SceneData.SceneEnvironment);

    // Set lights
    s_Data.SceneData.ActiveLight.Direction = { 0.0f, -1.0f, 0.0f };
    s_Data.SceneData.ActiveLight.Radiance = { 1.0f, 1.0f, 1.0f };
    s_Data.SceneData.ActiveLight.Multiplier = 1.0f;

    // Grid
    // s_Data.OutlineMaterial = Ref<ShaderMaterial>::Create(s_ShaderGrid);
    s_Data.GridMaterial = new MaterialLegacy(s_ShaderGrid);
    s_ShaderGrid->Bind();
    s_ShaderGrid->SetFloat("u_Scale", s_GridScale);
    s_ShaderGrid->SetFloat("u_Res", s_GridSize);

    s_Data.SceneData.SkyboxMaterial = new MaterialLegacy(s_ShaderSkybox);
    s_Data.SceneData.SkyboxMaterial->SetFlag(MaterialFlagLegacy::DepthTest, true); // false

    // s_Data.ActiveScene->m_ViewportWidth = Application::Get()->GetWindow()->GetWidth();
    // s_Data.ActiveScene->m_ViewportHeight = Application::Get()->GetWindow()->GetHeight();

    bool isMultisample = false;

    FramebufferSpecificationLegacy geoFramebufferSpec;
    geoFramebufferSpec.Width = s_FramebufferWidth;
    geoFramebufferSpec.Height = s_FramebufferHeight;
    geoFramebufferSpec.attachmentType = AttachmentType::Texture;
    geoFramebufferSpec.attachmentFormat = AttachmentFormat::RGBA16F;
    geoFramebufferSpec.Samples = 8;
    geoFramebufferSpec.ClearColor = { 0.1f, 0.1f, 0.1f, 1.0f };

    isMultisample = geoFramebufferSpec.Samples > 1;

    FramebufferSpecificationLegacy geoFramebufferDepthSpec;
    geoFramebufferDepthSpec = geoFramebufferSpec;
    geoFramebufferDepthSpec.attachmentType = AttachmentType::Texture;
    geoFramebufferDepthSpec.attachmentFormat = AttachmentFormat::Depth_24_Stencil_8;

    RenderPassSpecification geoRenderPassSpec;
    geoRenderPassSpec.TargetFramebuffer = MoravaFramebuffer::Create(geoFramebufferSpec);

    auto targetFramebufferGeo = static_cast<Ref<MoravaFramebuffer>>(geoRenderPassSpec.TargetFramebuffer);

    targetFramebufferGeo->AddColorAttachment(geoFramebufferSpec);
    targetFramebufferGeo->AddDepthAttachment(geoFramebufferDepthSpec);
    Log::GetLogger()->debug("Generating the GEO RenderPass framebuffer with AttachmentFormat::RGBA16F");

    targetFramebufferGeo->Generate(geoFramebufferSpec.Width, geoFramebufferSpec.Height);

    s_Data.GeoPass = RenderPass::Create(geoRenderPassSpec);

    FramebufferSpecificationLegacy compFramebufferSpec;
    compFramebufferSpec.Width = s_FramebufferWidth;
    compFramebufferSpec.Height = s_FramebufferHeight;
    compFramebufferSpec.attachmentType = AttachmentType::Texture;
    compFramebufferSpec.attachmentFormat = AttachmentFormat::RGBA;
    compFramebufferSpec.ClearColor = { 0.5f, 0.1f, 0.1f, 1.0f };

    isMultisample = compFramebufferSpec.Samples > 1;

    RenderPassSpecification compRenderPassSpec;
    compRenderPassSpec.TargetFramebuffer = MoravaFramebuffer::Create(compFramebufferSpec);

    auto targetFramebufferComp = static_cast<Ref<MoravaFramebuffer>>(compRenderPassSpec.TargetFramebuffer);

    targetFramebufferComp->AddColorAttachment(compFramebufferSpec);

    FramebufferSpecificationLegacy compFramebufferDepthSpec;
    compFramebufferDepthSpec = compFramebufferSpec;
    compFramebufferDepthSpec.attachmentType = AttachmentType::Renderbuffer;
    compFramebufferDepthSpec.attachmentFormat = AttachmentFormat::Depth;
    targetFramebufferComp->AddDepthAttachment(compFramebufferDepthSpec);

    Log::GetLogger()->debug("Generating the COMPOSITE RenderPass framebuffer with AttachmentFormat::RGBA");
    targetFramebufferComp->Generate(compFramebufferSpec.Width, compFramebufferSpec.Height);
    s_Data.CompositePass = RenderPass::Create(compRenderPassSpec);

    s_Data.BRDFLUT = Texture2D::Create(TEXTURES_DIR "/Hazel/BRDF_LUT.tga", false);

    s_Renderer2D = Ref<Renderer2D>::Create();
}

void SceneRendererOpenGLLegacy::SetupShaders()
{
    MoravaShaderSpecification moravaShaderSpecification;
    moravaShaderSpecification.ShaderType = MoravaShaderSpecification::ShaderType::MoravaShader;
    moravaShaderSpecification.VertexShaderPath = SHADERS_DIR "/Hazel/SceneComposite.vs";
    moravaShaderSpecification.FragmentShaderPath = SHADERS_DIR "/Hazel/SceneComposite.fs";
    moravaShaderSpecification.ForceCompile = false;
    s_Data.CompositeShader = MoravaShader::Create(moravaShaderSpecification);
    Log::GetLogger()->info("SceneRendererOpenGLLegacy: s_ShaderComposite compiled [programID={0}]", s_Data.CompositeShader->GetProgramID());

    s_ShaderEquirectangularConversion = MoravaShader::Create(SHADERS_DIR "/Hazel/EquirectangularToCubeMap.cs");
    Log::GetLogger()->info("SceneRendererOpenGLLegacy: s_ShaderEquirectangularConversion compiled [programID={0}]", s_ShaderEquirectangularConversion->GetProgramID());

    s_ShaderEnvFiltering = MoravaShader::Create(SHADERS_DIR "/Hazel/EnvironmentMipFilter.cs");
    Log::GetLogger()->info("SceneRendererOpenGLLegacy: s_ShaderEnvFiltering compiled [programID={0}]", s_ShaderEnvFiltering->GetProgramID());

    s_ShaderEnvIrradiance = MoravaShader::Create(SHADERS_DIR "/Hazel/EnvironmentIrradiance.cs");
    Log::GetLogger()->info("SceneRendererOpenGLLegacy: s_ShaderEnvIrradiance compiled [programID={0}]", s_ShaderEnvIrradiance->GetProgramID());

    s_ShaderSkybox = MoravaShader::Create(SHADERS_DIR "/Hazel/Skybox.vs", SHADERS_DIR "/Hazel/Skybox.fs");
    Log::GetLogger()->info("SceneRendererOpenGLLegacy: s_ShaderSkybox compiled [programID={0}]", s_ShaderSkybox->GetProgramID());

    s_ShaderGrid = MoravaShader::Create(SHADERS_DIR "/Hazel/Grid.vs", SHADERS_DIR "/Hazel/Grid.fs");
    Log::GetLogger()->info("SceneRendererOpenGLLegacy: s_ShaderGrid compiled [programID={0}]", s_ShaderGrid->GetProgramID());

    ResourceManager::AddShader("Hazel/SceneComposite", s_Data.CompositeShader);
    ResourceManager::AddShader("Hazel/EquirectangularToCubeMap", s_ShaderEquirectangularConversion.Raw());
    ResourceManager::AddShader("Hazel/EnvironmentMipFilter", s_ShaderEnvFiltering.Raw());
    ResourceManager::AddShader("Hazel/EnvironmentIrradiance", s_ShaderEnvIrradiance.Raw());
    ResourceManager::AddShader("Hazel/Skybox", s_ShaderSkybox.Raw());
    ResourceManager::AddShader("Hazel/Grid", s_ShaderGrid.Raw());
}

// Moved from EnvironmentMap
Environment SceneRendererOpenGLLegacy::Load(const std::string& filepath)
{
    auto [radiance, irradiance] = CreateEnvironmentMap(filepath);
    // auto [radiance, irradiance] = RenderServices::CreateEnvironmentMap(filepath);
    return { radiance, irradiance };
}

void SceneRendererOpenGLLegacy::SetViewportSize(uint32_t width, uint32_t height)
{
    s_Data.GeoPass->GetSpecification().TargetFramebuffer->Resize(width, height, true);
    s_Data.CompositePass->GetSpecification().TargetFramebuffer->Resize(width, height, true);
}

void SceneRendererOpenGLLegacy::BeginScene(SceneLegacy* scene, const SceneRendererCamera& camera)
{
    // MORAVA_CORE_ASSERT(!s_Data.ActiveScene, "");

    s_Data.ActiveScene = scene;

    s_Data.SceneData.SceneCamera = camera;
}

void SceneRendererOpenGLLegacy::EndScene()
{
    MORAVA_CORE_ASSERT(s_Data.ActiveScene, "");

    s_Data.ActiveScene = nullptr;

    FlushDrawList();
}

void SceneRendererOpenGLLegacy::SubmitMesh(std::shared_ptr<Mesh> mesh, const glm::mat4& transform, std::shared_ptr<ShaderMaterial> overrideMaterial)
{
}

void SceneRendererOpenGLLegacy::SubmitSelectedMesh(std::shared_ptr<Mesh> mesh, const glm::mat4& transform)
{
}

void SceneRendererOpenGLLegacy::SubmitEntity(EntityLegacy entity)
{
    // TODO: Culling, sorting, etc.

    auto& mesh = entity.GetComponent<MeshComponentLegacy>().Mesh;
    if (!mesh) {
        return;
    }

    // TODO: s_Data.DrawList.push_back({ mesh, entity->GetMaterial(), entity->GetTransform() });
}

SceneRendererCamera& SceneRendererOpenGLLegacy::GetCamera()
{
    return s_Data.SceneData.SceneCamera;
}

static std::shared_ptr<Shader> equirectangularConversionShader, envFilteringShader, envIrradianceShader;

// Moved from EnvironmentMap
void SceneRendererOpenGLLegacy::SetEnvironment(Environment environment)
{
    s_Data.SceneData.SceneEnvironment = environment;
}

/****
 * HDR environment maps differ in absolute brightness by several stops, so one fixed exposure can't suit them all.
 * Returns the exposure that maps the log-average luminance of the equirectangular map to middle grey (0.18),
 * computed on a small mip level and weighted by the solid angle of each texel row.
 ****/
static float ComputeAutoExposure(const Ref<Texture2D>& equirect)
{
    uint32_t width = equirect->GetWidth();
    uint32_t height = equirect->GetHeight();
    if (width == 0 || height == 0) return 1.0f;

    GLint level = 0;
    while ((width >> level) > 128 && (height >> level) > 1) level++;
    GLint levelWidth = 0, levelHeight = 0;
    glGetTextureLevelParameteriv(equirect->GetID(), level, GL_TEXTURE_WIDTH, &levelWidth);
    glGetTextureLevelParameteriv(equirect->GetID(), level, GL_TEXTURE_HEIGHT, &levelHeight);
    if (levelWidth <= 0 || levelHeight <= 0) return 1.0f; // the texture has no mip chain this deep

    std::vector<float> pixels((size_t)levelWidth * levelHeight * 3);
    glGetTextureImage(equirect->GetID(), level, GL_RGB, GL_FLOAT, (GLsizei)(pixels.size() * sizeof(float)), pixels.data());

    double sumLogLuminance = 0.0, sumWeight = 0.0;
    for (GLint y = 0; y < levelHeight; y++)
    {
        const double weight = glm::sin(glm::pi<double>() * (y + 0.5) / levelHeight); // equirect rows shrink towards the poles
        for (GLint x = 0; x < levelWidth; x++)
        {
            const float* p = &pixels[((size_t)y * levelWidth + x) * 3];
            const double luminance = 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2];
            sumLogLuminance += weight * glm::log(glm::max(luminance, 0.0) + 1e-4);
            sumWeight += weight;
        }
    }

    const double averageLuminance = glm::exp(sumLogLuminance / sumWeight);
    const float exposure = glm::clamp((float)(0.18 / averageLuminance), 0.05f, 20.0f);
    Log::GetLogger()->info("Environment map auto exposure: average luminance {0}, exposure {1}", averageLuminance, exposure);
    return exposure;
}

/****
 * Moved from EnvironmentMap
 * This version doesn't give satisfying results, OpenGLRenderer::CreateEnvironmentMap() is probably better
 ****/
std::pair<Ref<TextureCube>, Ref<TextureCube>> SceneRendererOpenGLLegacy::CreateEnvironmentMap(const std::string& filepath)
{
    Log::GetLogger()->debug("ComputeEnvironmentMaps: {0}", RenderServices::GetConfig().ComputeEnvironmentMaps);

    if (!RenderServices::GetConfig().ComputeEnvironmentMaps)
    {
        return { RenderServices::GetBlackCubeTexture(), RenderServices::GetBlackCubeTexture() };
    }

#if defined(GRAPHICS_API_OPENGL)
    const uint32_t cubemapSize = RenderServices::GetConfig().EnvironmentMapResolution;
    const uint32_t irradianceMapSize = 32;

    Ref<OpenGLTextureCube> envUnfiltered = TextureCube::Create(ImageFormat::RGBA16F, cubemapSize, cubemapSize).As<OpenGLTextureCube>();
    // std::shared_ptr<OpenGLShader> equirectangularConversionShader = RenderServices::GetShaderLibrary()->Get("EquirectangularToCubeMap").As<OpenGLShader>();
    Ref<OpenGLShader> equirectangularConversionShader = ResourceManager::GetShader("Hazel/EquirectangularToCubeMap").As<OpenGLShader>();
    s_EnvEquirect = Texture2D::Create(filepath, false);

    // MORAVA_CORE_ASSERT(envEquirect->GetFormat() == ImageFormat::RGBA32F, "Texture is not HDR!");
    if (s_EnvEquirect->GetFormat() != ImageFormat::RGBA32F)
    {
        Log::GetLogger()->error("Texture is not HDR!");
    }

    EditorSharedDataLegacy::s_EnvMapAutoExposure = ComputeAutoExposure(s_EnvEquirect);

    equirectangularConversionShader->Bind();
    s_EnvEquirect->Bind(1);
    // RenderServices::Submit([envUnfiltered, cubemapSize, envEquirect]() {});
    {
        glBindImageTexture(0, envUnfiltered->GetRendererID(), 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(cubemapSize / 32, cubemapSize / 32, 6);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glGenerateTextureMipmap(envUnfiltered->GetRendererID());
    }

    // std::shared_ptr<OpenGLShader> envFilteringShader = RenderServices::GetShaderLibrary()->Get("EnvironmentMipFilter").As<OpenGLShader>();
    Ref<OpenGLShader> envFilteringShader = ResourceManager::GetShader("Hazel/EnvironmentMipFilter").As<OpenGLShader>();

    // s_EnvFiltered = TextureCube::Create(ImageFormat::RGBA16F, cubemapSize, cubemapSize, true);
    Ref<OpenGLTextureCube> envFiltered = TextureCube::Create(ImageFormat::RGBA16F, cubemapSize, cubemapSize).As<OpenGLTextureCube>();

    // RenderServices::Submit([envUnfiltered, envFiltered]() {});
    {
        glCopyImageSubData(envUnfiltered->GetRendererID(), GL_TEXTURE_CUBE_MAP, 0, 0, 0, 0,
            envFiltered->GetRendererID(), GL_TEXTURE_CUBE_MAP, 0, 0, 0, 0,
            envFiltered->GetWidth(), envFiltered->GetHeight(), 6);
    }

    envFilteringShader->Bind();
    envFiltered->Bind(1);

    // RenderServices::Submit([envFilteringShader, envUnfiltered, envFiltered, cubemapSize]() {});
    {
        const float deltaRoughness = 1.0f / glm::max((float)(envFiltered->GetMipLevelCount() - 1.0f), 1.0f);
        for (uint32_t level = 1, size = cubemapSize / 2; level < envFiltered->GetMipLevelCount(); level++, size /= 2) // <= ?
        {
            Log::GetLogger()->debug("BEGIN EnvFiltering size {0} level {1}/{2}", size, level, envFiltered->GetMipLevelCount());

            glBindImageTexture(0, envFiltered->GetRendererID(), level, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);

            const GLint roughnessUniformLocation = glGetUniformLocation(envFilteringShader->GetRendererID(), "u_Uniforms.Roughness");
            // MORAVA_CORE_ASSERT(roughnessUniformLocation != -1);
            glUniform1f(roughnessUniformLocation, (float)level * deltaRoughness);

            // glProgramUniform1f(envFilteringShader->GetRendererID(), roughnessUniformLocation, (float)(level * deltaRoughness));

            const GLuint numGroups = glm::max(1u, size / 32);
            glDispatchCompute(numGroups, numGroups, 6);
            glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
            Log::GetLogger()->debug("END EnvFiltering size {0} numGroups {1} level {2}/{3}", size, numGroups, level, envFiltered->GetMipLevelCount());
        }
    }

    // std::shared_ptr<OpenGLShader> envIrradianceShader = RenderServices::GetShaderLibrary()->Get("EnvironmentIrradiance").As<OpenGLShader>();
    Ref<OpenGLShader> envIrradianceShader = ResourceManager::GetShader("Hazel/EnvironmentIrradiance").As<OpenGLShader>();

    // s_IrradianceMap = TextureCube::Create(ImageFormat::RGBA16F, irradianceMapSize, irradianceMapSize, true);
    Ref<OpenGLTextureCube> irradianceMap = TextureCube::Create(ImageFormat::RGBA16F, irradianceMapSize, irradianceMapSize).As<OpenGLTextureCube>();

    envIrradianceShader->Bind();
    envFiltered->Bind(1);

    // RenderServices::Submit([irradianceMap, envIrradianceShader]() {});
    {
        glBindImageTexture(0, irradianceMap->GetID(), 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);

        const GLint samplesUniformLocation = glGetUniformLocation(envIrradianceShader->GetRendererID(), "u_Uniforms.Samples");
        // MORAVA_CORE_ASSERT(samplesUniformLocation != -1);
        const uint32_t samples = RenderServices::GetConfig().IrradianceMapComputeSamples;
        glUniform1ui(samplesUniformLocation, samples);

        glDispatchCompute(irradianceMap->GetWidth() / 32, irradianceMap->GetHeight() / 32, 6);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glGenerateTextureMipmap(irradianceMap->GetID());
    }

    return { envFiltered, irradianceMap };
#else
    // The maps are computed with OpenGL compute shaders
    return { RenderServices::GetBlackCubeTexture(), RenderServices::GetBlackCubeTexture() };
#endif
}

void SceneRendererOpenGLLegacy::RenderSkybox()
{
    RendererBasic::DisableCulling();
    RendererBasic::DisableDepthTest();

    // render skybox (render as last to prevent overdraw)
    SceneRendererOpenGLLegacy::s_ShaderSkybox->Bind();

    SceneRendererOpenGLLegacy::GetRadianceMap()->Bind(EditorSharedDataLegacy::s_SamplerSlots.at("u_Texture"));

    glm::mat4 viewProj = GetViewProjection();
    // Rotate skybox by 180 degrees
    viewProj = glm::rotate(viewProj, glm::radians(180.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    SceneRendererOpenGLLegacy::s_ShaderSkybox->SetMat4("u_InverseVP", glm::inverse(viewProj));

    s_ShaderSkybox->SetInt("u_Texture", EditorSharedDataLegacy::s_SamplerSlots.at("u_Texture"));
    s_ShaderSkybox->SetFloat("u_TextureLod", s_EditorLayer->GetActiveScene()->GetSkyboxLod());
    s_ShaderSkybox->SetFloat("u_Exposure", s_EditorLayer->GetMainCameraComponent().Camera.GetExposure() * EditorSharedDataLegacy::GetAutoExposure() * EditorSharedDataLegacy::s_SkyboxExposureFactor); // originally used in Shaders/Hazel/SceneComposite
    s_ShaderSkybox->SetFloat("u_Gamma", EditorSharedDataLegacy::s_DisplayGamma);

    EditorSharedDataLegacy::s_SkyboxCube->Render();

    SceneRendererOpenGLLegacy::s_ShaderSkybox->Unbind();
}

void SceneRendererOpenGLLegacy::RenderHazelGrid()
{
    // Grid
    // -- Shaders/Hazel/Grid.vs
    // ---- uniform mat4 u_ViewProjection;
    // ---- uniform mat4 u_Transform;
    // -- Shaders/Hazel/Grid.fs
    // ---- uniform float u_Scale;
    // ---- uniform float u_Res;

    s_ShaderGrid->Bind();
    s_ShaderGrid->SetFloat("u_Scale", SceneRendererOpenGLLegacy::s_GridScale);
    s_ShaderGrid->SetFloat("u_Res", SceneRendererOpenGLLegacy::s_GridSize);

    glm::mat4 viewProj = GetViewProjection();
    s_ShaderGrid->SetMat4("u_ViewProjection", viewProj);

    bool depthTest = true;

    glm::mat4 transform = glm::mat4(1.0f);
    transform = glm::scale(transform, glm::vec3(16.0f, 1.0f, 16.0f));
    transform = glm::rotate(transform, glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    s_ShaderGrid->SetMat4("u_Transform", transform);

    EditorSharedDataLegacy::s_Quad->Render();

    RendererBasic::EnableTransparency();
    RendererBasic::EnableMSAA();
}

void SceneRendererOpenGLLegacy::RenderOutline(Ref<MoravaShader> shader, EntityLegacy entity, const glm::mat4& entityTransform, Ref<MeshPart> submesh)
{
    if (!EditorSharedDataLegacy::s_DisplayOutline) return;

    auto& meshComponent = entity.GetComponent<MeshComponentLegacy>();

    // Render outline
    if (EntitySelection::s_SelectionContext.size()) {
        for (auto selection : EntitySelection::s_SelectionContext)
        {
            if (selection.Mesh && submesh == selection.Mesh) {
                submesh->RenderOutline(meshComponent.Mesh, shader, entityTransform, entity);
            }
        }
    }
}

void SceneRendererOpenGLLegacy::UpdateShaderPBRUniforms(Ref<MoravaShader> shaderHazelPBR, Ref<PBRMaterialLegacy> envMapMaterial)
{
    /**** BEGIN Shaders/Hazel/HazelPBR_Anim / Shaders/Hazel/HazelPBR_Static ***/

    shaderHazelPBR->Bind();

    shaderHazelPBR->SetInt("u_AlbedoTexture", EditorSharedDataLegacy::s_SamplerSlots.at("albedo"));
    shaderHazelPBR->SetInt("u_NormalTexture", EditorSharedDataLegacy::s_SamplerSlots.at("normal"));
    shaderHazelPBR->SetInt("u_MetalnessTexture", EditorSharedDataLegacy::s_SamplerSlots.at("metalness"));
    shaderHazelPBR->SetInt("u_RoughnessTexture", EditorSharedDataLegacy::s_SamplerSlots.at("roughness"));
    shaderHazelPBR->SetInt("u_EmissiveTexture", EditorSharedDataLegacy::s_SamplerSlots.at("emissive"));
    shaderHazelPBR->SetInt("u_AOTexture", EditorSharedDataLegacy::s_SamplerSlots.at("ao"));

    shaderHazelPBR->SetFloat3("u_MaterialUniforms.AlbedoColor", envMapMaterial->GetAlbedoInput().Color);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.Metalness", envMapMaterial->GetMetalnessInput().Value);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.Roughness", envMapMaterial->GetRoughnessInput().Value);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.Emissive", envMapMaterial->GetEmissiveInput().Value);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.AO", envMapMaterial->GetAOInput().Value);

    shaderHazelPBR->SetFloat("u_MaterialUniforms.EnvMapRotation", EditorSharedDataLegacy::s_EnvMapRotation);

    // shaderHazelPBR->SetFloat("u_MaterialUniforms.RadiancePrefilter", EditorSharedDataLegacy::s_RadiancePrefilter ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.AlbedoTexToggle", envMapMaterial->GetAlbedoInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.NormalTexToggle", envMapMaterial->GetNormalInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.MetalnessTexToggle", envMapMaterial->GetMetalnessInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.RoughnessTexToggle", envMapMaterial->GetRoughnessInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.EmissiveTexToggle", envMapMaterial->GetEmissiveInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.AOTexToggle", envMapMaterial->GetAOInput().UseTexture ? 1.0f : 0.0f);

    // apply exposure to Shaders/Hazel/HazelPBR_Anim, considering that Shaders/Hazel/SceneComposite is not yet enabled
    shaderHazelPBR->SetFloat("u_Exposure", s_EditorLayer->GetMainCameraComponent().Camera.GetExposure() * EditorSharedDataLegacy::GetAutoExposure()); // originally used in Shaders/Hazel/SceneComposite
    shaderHazelPBR->SetFloat("u_Gamma", EditorSharedDataLegacy::s_DisplayGamma);

    shaderHazelPBR->SetFloat("u_TilingFactor", envMapMaterial->GetTilingFactor());

    glm::mat4 viewProj = GetViewProjection();
    shaderHazelPBR->SetMat4("u_ViewProjectionMatrix", viewProj);
    shaderHazelPBR->SetFloat3("u_CameraPosition", s_EditorLayer->GetActiveCamera()->GetPosition());
    shaderHazelPBR->SetMat4("u_DirLightTransform", EditorSharedDataLegacy::s_DirLightTransform);

    // Environment (TODO: don't do this per mesh)
    shaderHazelPBR->SetInt("u_EnvRadianceTex", EditorSharedDataLegacy::s_SamplerSlots.at("radiance"));
    shaderHazelPBR->SetInt("u_EnvIrradianceTex", EditorSharedDataLegacy::s_SamplerSlots.at("irradiance"));
    shaderHazelPBR->SetInt("u_BRDFLUTTexture", EditorSharedDataLegacy::s_SamplerSlots.at("BRDF_LUT"));

    // Set lights (TODO: move to light environment and don't do per mesh)
    shaderHazelPBR->SetFloat3("u_DirectionalLights.Direction", SceneRendererOpenGLLegacy::GetActiveLight().Direction);
    shaderHazelPBR->SetFloat3("u_DirectionalLights.Radiance", SceneRendererOpenGLLegacy::GetActiveLight().Radiance);
    shaderHazelPBR->SetFloat("u_DirectionalLights.Multiplier", SceneRendererOpenGLLegacy::GetActiveLight().Multiplier);

    shaderHazelPBR->SetInt("pointLightCount", 1);
    shaderHazelPBR->SetInt("spotLightCount", 1);

    // Point lights / Omni directional shadows
    if (s_EditorLayer->GetPointLightEntities().size() > 0)
    {
        if (s_EditorLayer->GetPointLightEntities().at(0).HasComponent<PointLightComponentLegacy>())
        {
            auto& plc = s_EditorLayer->GetPointLightEntities().at(0).GetComponent<PointLightComponentLegacy>();
            auto& tc = s_EditorLayer->GetPointLightEntities().at(0).GetComponent<TransformComponentLegacy>();
            shaderHazelPBR->SetBool("pointLights[0].base.enabled", plc.Enabled);
            shaderHazelPBR->SetFloat3("pointLights[0].base.color", plc.Color);
            shaderHazelPBR->SetFloat("pointLights[0].base.ambientIntensity", plc.AmbientIntensity);
            shaderHazelPBR->SetFloat("pointLights[0].base.diffuseIntensity", plc.DiffuseIntensity);
            shaderHazelPBR->SetFloat3("pointLights[0].position", tc.Translation);
            shaderHazelPBR->SetFloat("pointLights[0].constant", plc.Constant);
            shaderHazelPBR->SetFloat("pointLights[0].linear", plc.Linear);
            shaderHazelPBR->SetFloat("pointLights[0].exponent", plc.Exponent);
        }
    }

    // Spot lights / Omni directional shadows
    if (s_EditorLayer->GetSpotLightEntities().size() > 0)
    {
        if (s_EditorLayer->GetSpotLightEntities().at(0).HasComponent<SpotLightComponentLegacy>())
        {
            auto& slc = s_EditorLayer->GetSpotLightEntities().at(0).GetComponent<SpotLightComponentLegacy>();
            auto& tc = s_EditorLayer->GetSpotLightEntities().at(0).GetComponent<TransformComponentLegacy>();
            shaderHazelPBR->SetBool("spotLights[0].base.base.enabled", slc.Enabled);
            shaderHazelPBR->SetFloat3("spotLights[0].base.base.color", slc.Color);
            shaderHazelPBR->SetFloat("spotLights[0].base.base.ambientIntensity", slc.AmbientIntensity);
            shaderHazelPBR->SetFloat("spotLights[0].base.base.diffuseIntensity", slc.DiffuseIntensity);
            shaderHazelPBR->SetFloat3("spotLights[0].base.position", tc.Translation);
            shaderHazelPBR->SetFloat("spotLights[0].base.constant", slc.Constant);
            shaderHazelPBR->SetFloat("spotLights[0].base.linear", slc.Linear);
            shaderHazelPBR->SetFloat("spotLights[0].base.exponent", slc.Exponent);
            shaderHazelPBR->SetFloat3("spotLights[0].direction", tc.Rotation);
            shaderHazelPBR->SetFloat("spotLights[0].edge", slc.Edge);
        }
    }

    shaderHazelPBR->Validate();
    shaderHazelPBR->Unbind();

    /**** END Shaders/Hazel/HazelPBR_Anim / Shaders/Hazel/HazelPBR_Static ***/
}

glm::mat4 SceneRendererOpenGLLegacy::GetViewProjection()
{
    glm::mat4 viewProjECS = s_EditorLayer->GetActiveCamera()->GetViewProjection();
    glm::mat4 viewProj = s_EditorLayer->GetActiveCamera()->GetViewProjection();
    return viewProj;
}

void SceneRendererOpenGLLegacy::OnImGuiRender()
{
    // HZ_PROFILE_FUNC();

    ImGui::Begin("Scene Renderer");

    if (ImGui::TreeNode("Shaders"))
    {
        auto& shaders = Shader::s_AllShaders;
        for (auto& shader : shaders)
        {
            if (ImGui::TreeNode(shader->GetName().c_str()))
            {
                std::string buttonName = "Reload##" + shader->GetName();
                if (ImGui::Button(buttonName.c_str()))
                    shader->Reload(true);
                ImGui::TreePop();
            }
        }
        ImGui::TreePop();
    }

    if (UI::BeginTreeNode("Visualization"))
    {
        UI::BeginPropertyGrid();
        UI::Property("Show Light Complexity", s_RendererDataUB.ShowLightComplexity);
        UI::Property("Show Shadow Cascades", s_RendererDataUB.ShowCascades);
        static int maxDrawCall = 1000;
        UI::Property("Max Draw Call", maxDrawCall);
        UI::EndPropertyGrid();
        UI::EndTreeNode();
    }

    if (UI::BeginTreeNode("Render Statistics"))
    {
        // uint32_t frameIndex = RenderServices::GetCurrentFrameIndex();
        // ImGui::Text("GPU time: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex));

        // ImGui::Text("Shadow Map Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.ShadowMapPassQuery));
        // ImGui::Text("Depth Pre-Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.DepthPrePassQuery));
        // ImGui::Text("Light Culling Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.LightCullingPassQuery));
        // ImGui::Text("Geometry Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.GeometryPassQuery));
        // ImGui::Text("HBAO Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.HBAOPassQuery));
        // ImGui::Text("Bloom Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.BloomComputePassQuery));
        // ImGui::Text("Jump Flood Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.JumpFloodPassQuery));
        // ImGui::Text("Composite Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.CompositePassQuery));

        if (UI::BeginTreeNode("Pipeline Statistics"))
        {
            // const PipelineStatistics& pipelineStats = s_CommandBuffer->GetPipelineStatistics(frameIndex);
            // ImGui::Text("Input Assembly Vertices: %llu", pipelineStats.InputAssemblyVertices);
            // ImGui::Text("Input Assembly Primitives: %llu", pipelineStats.InputAssemblyPrimitives);
            // ImGui::Text("Vertex Shader Invocations: %llu", pipelineStats.VertexShaderInvocations);
            // ImGui::Text("Clipping Invocations: %llu", pipelineStats.ClippingInvocations);
            // ImGui::Text("Clipping Primitives: %llu", pipelineStats.ClippingPrimitives);
            // ImGui::Text("Fragment Shader Invocations: %llu", pipelineStats.FragmentShaderInvocations);
            // ImGui::Text("Compute Shader Invocations: %llu", pipelineStats.ComputeShaderInvocations);
            UI::EndTreeNode();
        }

        UI::EndTreeNode();
    }

    if (UI::BeginTreeNode("Bloom Settings"))
    {
        UI::BeginPropertyGrid();
        UI::Property("Bloom Enabled", s_BloomSettings.Enabled);
        UI::Property("Threshold", s_BloomSettings.Threshold);
        UI::Property("Knee", s_BloomSettings.Knee);
        UI::Property("Upsample Scale", s_BloomSettings.UpsampleScale);
        UI::Property("Intensity", s_BloomSettings.Intensity, 0.05f, 0.0f, 20.0f);
        UI::Property("Dirt Intensity", s_BloomSettings.DirtIntensity, 0.05f, 0.0f, 20.0f);

        // TODO(Yan): move this to somewhere else
        // UI::Image(s_BloomDirtTexture, ImVec2(64, 64));
        if (ImGui::IsItemHovered())
        {
            if (ImGui::IsItemClicked())
            {
                std::wstring filenameW = Application::Get()->OpenFile(L"");
                std::string filename = Util::ToUtf8(filenameW);
                if (!filename.empty())
                {
                    s_BloomDirtTexture = Texture2D::Create(filename, false);
                }
            }
        }

        UI::EndPropertyGrid();
        UI::EndTreeNode();
    }

    if (UI::BeginTreeNode("Horizon-Based Ambient Occlusion"))
    {
        UI::BeginPropertyGrid();
        UI::Property("Enable", s_Options.EnableHBAO);
        UI::Property("Intensity", s_Options.HBAOIntensity, 0.05f, 0.1f, 4.0f);
        UI::Property("Radius", s_Options.HBAORadius, 0.05f, 0.0f, 4.0f);
        UI::Property("Bias", s_Options.HBAOBias, 0.02f, 0.0f, 0.95f);
        UI::Property("Blur Sharpness", s_Options.HBAOBlurSharpness, 0.5f, 0.0f, 100.f);
        UI::EndPropertyGrid();

        float size = ImGui::GetContentRegionAvail().x;
        if (s_ResourcesCreated)
        {
            float size = ImGui::GetContentRegionAvail().x;
            auto image = s_GeometryPipeline->GetSpecification().RenderPass->GetSpecification().TargetFramebuffer->GetImage(1);
            // UI::Image(image, { size, size * (1.0f / image->GetAspectRatio()) }, { 0, 1 }, { 1, 0 });
        }
        UI::EndTreeNode();
    }

    if (UI::BeginTreeNode("Shadows"))
    {
        UI::BeginPropertyGrid();
        UI::Property("Soft Shadows", s_RendererDataUB.SoftShadows);
        UI::Property("DirLight Size", s_RendererDataUB.LightSize, 0.01f);
        UI::Property("Max Shadow Distance", s_RendererDataUB.MaxShadowDistance, 1.0f);
        UI::Property("Shadow Fade", s_RendererDataUB.ShadowFade, 5.0f);
        UI::EndPropertyGrid();
        if (UI::BeginTreeNode("Cascade Settings"))
        {
            UI::BeginPropertyGrid();
            UI::Property("Cascade Fading", s_RendererDataUB.CascadeFading);
            UI::Property("Cascade Transition Fade", s_RendererDataUB.CascadeTransitionFade, 0.05f, 0.0f, FLT_MAX);
            UI::Property("Cascade Split", s_CascadeSplitLambda, 0.01f);
            UI::Property("CascadeNearPlaneOffset", s_CascadeNearPlaneOffset, 0.1f, -FLT_MAX, 0.0f);
            UI::Property("CascadeFarPlaneOffset", s_CascadeFarPlaneOffset, 0.1f, 0.0f, FLT_MAX);
            UI::EndPropertyGrid();
            UI::EndTreeNode();
        }

        if (UI::BeginTreeNode("Shadow Map", false))
        {
            static int cascadeIndex = 0;
            // auto fb = s_ShadowPassPipelines[cascadeIndex]->GetSpecification().RenderPass->GetSpecification().TargetFramebuffer;
            // auto image = fb->GetDepthImage();

            float size = ImGui::GetContentRegionAvail().x; // (float)fb->GetWidth() * 0.5f, (float)fb->GetHeight() * 0.5f
            UI::BeginPropertyGrid();
            UI::PropertySlider("Cascade Index", cascadeIndex, 0, 3);
            UI::EndPropertyGrid();
            if (s_ResourcesCreated)
            {
                // UI::Image(image, (uint32_t)cascadeIndex, { size, size }, { 0, 1 }, { 1, 0 });
            }
            UI::EndTreeNode();
        }

        UI::EndTreeNode();
    }

    if (UI::BeginTreeNode("Compute Bloom"))
    {
        float size = ImGui::GetContentRegionAvail().x;
        if (s_ResourcesCreated)
        {
            static int tex = 0;
            UI::PropertySlider("Texture", tex, 0, 2);
            static int mip = 0;
            auto [mipWidth, mipHeight] = s_BloomComputeTextures[tex]->GetMipSize(mip);
            std::string label = fmt::format("Mip ({0}x{1})", mipWidth, mipHeight);
            UI::PropertySlider(label.c_str(), mip, 0, s_BloomComputeTextures[tex]->GetMipLevelCount() - 1);
            // UI::ImageMip(s_BloomComputeTextures[tex]->GetImage(), mip, { size, size * (1.0f / s_BloomComputeTextures[tex]->GetImage()->GetAspectRatio()) }, { 0, 1 }, { 1, 0 });
        }
        UI::EndTreeNode();
    }

    ImGui::End();
}

void SceneRendererOpenGLLegacy::GeometryPass()
{
    RendererBasic::EnableTransparency();
    RendererBasic::EnableMSAA();

    glm::mat4 viewProj = GetViewProjection();

    GetRadianceMap()->Bind(EditorSharedDataLegacy::s_SamplerSlots.at("radiance"));
    GetIrradianceMap()->Bind(EditorSharedDataLegacy::s_SamplerSlots.at("irradiance"));
    GetBRDFLUT()->Bind(EditorSharedDataLegacy::s_SamplerSlots.at("BRDF_LUT"));

    uint32_t samplerSlot = EditorSharedDataLegacy::s_SamplerSlots.at("albedo");

    RenderSkybox();

    if (EditorSharedDataLegacy::s_DisplayHazelGrid) {
        RenderHazelGrid();
    }

    auto meshEntities = s_EditorLayer->GetActiveScene()->GetAllEntitiesWith<MeshComponentLegacy>();
    // auto meshEntities = m_SceneHierarchyPanel->GetContext()->GetAllEntitiesWith<MeshComponentLegacy>();

    // Render all entities with mesh component
    if (meshEntities.size())
    {
        for (auto entt : meshEntities)
        {
            EntityLegacy entity = { entt, s_EditorLayer->GetActiveScene().Raw() };
            auto& meshComponent = entity.GetComponent<MeshComponentLegacy>();

            if (meshComponent.Mesh)
            {
                glm::mat4 entityTransform = glm::mat4(1.0f);
                if (entity && entity.HasComponent<TransformComponentLegacy>()) {
                    entityTransform = entity.GetComponent<TransformComponentLegacy>().GetTransform();
                }

                EditorSharedDataLegacy::s_ShaderHazelPBR = meshComponent.Mesh->IsAnimated() ? MoravaShaderLibrary::Get("HazelPBR_Anim") : MoravaShaderLibrary::Get("HazelPBR_Static");

                EditorSharedDataLegacy::s_ShaderHazelPBR->Bind();

                EditorSharedDataLegacy::s_ShaderHazelPBR->SetBool("u_ShowCascades", true);

                EditorSharedDataLegacy::s_ShadowMapDirLight->ReadTexture(EditorSharedDataLegacy::s_SamplerSlots.at("shadow"));
                EditorSharedDataLegacy::s_ShaderHazelPBR->SetInt("u_ShadowMap", EditorSharedDataLegacy::s_SamplerSlots.at("shadow"));

                {
                    EditorSharedDataLegacy::s_OmniShadowMapPointLight->ReadTexture(EditorSharedDataLegacy::s_SamplerSlots.at("shadow_omni"));
                    EditorSharedDataLegacy::s_ShaderHazelPBR->SetInt("u_OmniShadowMaps[0].shadowMap", EditorSharedDataLegacy::s_SamplerSlots.at("shadow_omni"));

                    float farPlane = 1000.0f;
                    if (s_EditorLayer->GetPointLightEntities().size() > 0)
                    {
                        if (s_EditorLayer->GetPointLightEntities().at(0).HasComponent<PointLightComponentLegacy>())
                        {
                            farPlane = s_EditorLayer->GetPointLightEntities().at(0).GetComponent<PointLightComponentLegacy>().FarPlane;
                        }
                    }
                    EditorSharedDataLegacy::s_ShaderHazelPBR->SetFloat("u_OmniShadowMaps[0].farPlane", farPlane);
                }

                {
                    EditorSharedDataLegacy::s_OmniShadowMapSpotLight->ReadTexture(EditorSharedDataLegacy::s_SamplerSlots.at("shadow_omni") + 1);
                    EditorSharedDataLegacy::s_ShaderHazelPBR->SetInt("u_OmniShadowMaps[1].shadowMap", EditorSharedDataLegacy::s_SamplerSlots.at("shadow_omni") + 1);

                    float farPlane = 1000.0f;
                    if (s_EditorLayer->GetSpotLightEntities().size() > 0)
                    {
                        if (s_EditorLayer->GetSpotLightEntities().at(0).HasComponent<SpotLightComponentLegacy>())
                        {
                            farPlane = s_EditorLayer->GetSpotLightEntities().at(0).GetComponent<SpotLightComponentLegacy>().FarPlane;
                        }
                    }
                    EditorSharedDataLegacy::s_ShaderHazelPBR->SetFloat("u_OmniShadowMaps[1].farPlane", farPlane);
                }

                Ref<PBRMaterialLegacy> envMapMaterial = Ref<PBRMaterialLegacy>();
                std::string materialUUID;

                for (Ref<MeshPart> submesh : meshComponent.Mesh->GetMeshes())
                {
                    materialUUID = MaterialLibraryLegacy::GetSubmeshMaterialUUID(meshComponent.Mesh.Raw(), submesh, entity);

                    RenderOutline(EditorSharedDataLegacy::s_ShaderOutline, entity, entityTransform, submesh);

                    // Render Submesh
                    // load submesh materials for each specific submesh from the s_EnvMapMaterials list
                    if (MaterialLibraryLegacy::s_EnvMapMaterials.find(materialUUID) != MaterialLibraryLegacy::s_EnvMapMaterials.end())
                    {
                        envMapMaterial = MaterialLibraryLegacy::s_EnvMapMaterials.at(materialUUID);
                        UpdateShaderPBRUniforms(EditorSharedDataLegacy::s_ShaderHazelPBR, envMapMaterial);
                    }

                    bool wireframeEnabledScene = EditorSharedDataLegacy::s_Scene->IsWireframeEnabled();
                    bool wireframeEnabledModel = EditorSharedDataLegacy::s_DisplayWireframe;

                    // Log::GetLogger()->debug("wireframeEnabledScene: {0}, wireframeEnabledModel: {1}", wireframeEnabledScene, wireframeEnabledModel);

                    submesh->Render(meshComponent.Mesh, EditorSharedDataLegacy::s_ShaderHazelPBR, entityTransform, samplerSlot,
                        MaterialLibraryLegacy::s_EnvMapMaterials, entity, wireframeEnabledScene, wireframeEnabledModel);
                }
            }
        }
    }

    // BEGIN Draw Lines Renderer2D
    Renderer2D::BeginScene(viewProj, true);
    {
        // BEGIN Draw Lines
        if (EditorSharedDataLegacy::s_DisplayRay)
        {
            glm::vec3 camPosition = s_EditorLayer->GetActiveCamera()->GetPosition();
            Renderer2D::DrawLine(EditorSharedDataLegacy::s_NewRay, EditorSharedDataLegacy::s_NewRay + glm::vec3(1.0f, 0.0f, 0.0f) * 100.0f, glm::vec4(0.0f, 1.0f, 1.0f, 1.0f));
        }
        // END Draw Lines

        // BEGIN Draw AABB Bounding Boxes
        if (EntitySelection::s_SelectionContext.size())
        {
            for (auto selection : EntitySelection::s_SelectionContext)
            {
                if (selection.Mesh) {
                    EntityLegacy meshEntity = selection.Entity;
                    glm::mat4 transform = glm::mat4(1.0f);
                    if (meshEntity.HasComponent<TransformComponentLegacy>())
                    {
                        transform = meshEntity.GetComponent<TransformComponentLegacy>().GetTransform();
                    }
                    glm::vec4 color = EditorLayerLegacy::s_SelectionMode == SelectionMode::Entity ? glm::vec4(1.0f, 1.0f, 1.0f, 1.0f) : glm::vec4(0.2f, 0.9f, 0.2f, 1.0f);
                    RenderServices::DrawAABB(selection.Mesh->BoundingBox, transform * selection.Mesh->Transform, color);
                }
            }
        }
        // END Draw AABB Bounding Boxes
    }
    Renderer2D::EndScene();
    // END Draw Lines Renderer2D

    // BEGIN Renderer2D
    Renderer2D::BeginScene(viewProj, true);
    {
        // RendererBasic::SetLineThickness(2.0f);
        RendererBasic::EnableDepthTest();

        // BEGIN Draw Sprites
        {
            auto view = s_EditorLayer->GetActiveScene()->GetRegistry().view<TransformComponentLegacy, SpriteRendererComponentLegacy>();
            for (auto entity : view)
            {
                auto [transform, sprite] = view.get<TransformComponentLegacy, SpriteRendererComponentLegacy>(entity);

                Renderer2D::DrawSprite(transform.GetTransform(), sprite, (int)entity);
                // Renderer2D::DrawRect(transform.GetTransform(), glm::vec4(8.0f, 6.0f, 4.0f, 1.0f), (int)entity);
            }
        }
        // END Draw Sprites

        // BEGIN Draw Circles
        {
            auto view = s_EditorLayer->GetActiveScene()->GetRegistry().view<TransformComponentLegacy, CircleRendererComponentLegacy>();
            for (auto entity : view)
            {
                auto [transform, circle] = view.get<TransformComponentLegacy, CircleRendererComponentLegacy>(entity);

                Renderer2D::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, (int)entity);
            }
        }
        // END Draw Circles

        // BEGIN Draw Lines
        {
            //  Renderer2D::DrawLine(glm::vec3(0.0f, 0.0f, 8.0f), glm::vec3(0.0f, 0.0f, -16.0f), glm::vec4(0.6f, 0.2f, 0.8f, 1.0f), -1);
            //  Renderer2D::DrawRect(glm::vec3(0.0f), glm::vec3(5.0f), glm::vec4(0.4f, 0.6f, 0.8f, 1.0f), -1);
            //  Renderer2D::DrawRect(glm::mat4(1.0f), glm::vec4(4.0f, 8.0f, 4.0f, 1.0f), -1);

            // Renderer2D::DrawLineWithTriangles(glm::vec3(0.0f), glm::vec3(5.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f), -1);

            //  auto view = s_EditorLayer->GetActiveScene()->GetRegistry().view<TransformComponentLegacy, CircleRendererComponentLegacy>();
            //  for (auto entity : view)
            //  {
            //      auto [transform, circle] = view.get<TransformComponentLegacy, CircleRendererComponentLegacy>(entity);
            //  
            //      Renderer2D::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, (int)entity);
            //  }
        }
        // END Draw Lines

    }
    Renderer2D::EndScene();
    // END Renderer2D

    /**** BEGIN EditorLayerLegacy::OnOverlayRender ****/
    // Renderer2D::BeginScene(*s_EditorLayer->m_EditorCamera);
    {    
        // NOT WORKING
        if (s_EditorLayer->m_SceneState == EditorLayerLegacy::SceneState::Play)
        {
            EntityLegacy camera = s_EditorLayer->GetActiveScene()->GetPrimaryCameraEntity();
            // Renderer2D::BeginScene(camera.GetComponent<CameraComponentLegacy>().Camera, camera.GetComponent<TransformComponentLegacy>().GetTransform());
        }
        else
        {
            // Renderer2D::BeginScene(*s_EditorLayer->m_EditorCamera);
        }

        // NOT WORKING
        // Camera camera = *s_EditorLayer->GetActiveCamera();
        // Renderer2D::BeginScene(camera, camera.GetViewMatrix());

        // NOT WORKING
        // Renderer2D::BeginScene(*s_EditorLayer->GetEditorCamera());

        // NOT WORKING
        // Renderer2D::BeginScene(s_EditorLayer->GetEditorCamera()->GetViewProjection(), true);

        // WORKING
        glm::mat4 viewProj = s_EditorLayer->GetActiveCamera()->GetViewProjection();
        Renderer2D::BeginScene(viewProj, true);


        if (s_EditorLayer->m_ShowPhysicsColliders)
        {
            // BEGIN Box Colliders
            {
                auto view = s_EditorLayer->GetActiveScene()->GetAllEntitiesWith<TransformComponentLegacy, BoxCollider2DComponentLegacy>();

                for (auto entity : view)
                {
                    auto [tc, bc2d] = view.get<TransformComponentLegacy, BoxCollider2DComponentLegacy>(entity);

                    glm::vec3 translation = tc.Translation + glm::vec3(bc2d.Offset, 0.05f);
                    float rotation = tc.Rotation.z;
                    glm::vec3 scale = tc.Scale * glm::vec3(bc2d.Size * 2.0f, 1.0f);

                    glm::mat4 transform = glm::translate(glm::mat4(1.0f), translation);
                    transform = glm::rotate(transform, rotation, glm::vec3(0.0f, 0.0f, 1.0f));
                    transform = glm::scale(transform, scale);

                    Renderer2D::DrawRect(transform, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), -1);
                    // Renderer2D::DrawRectWithTriangles(transform, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), -1);
                }
            }
            // END Box Colliders

            // BEGIN Circle Colliders
            {
                auto view = s_EditorLayer->GetActiveScene()->GetAllEntitiesWith<TransformComponentLegacy, CircleCollider2DComponentLegacy>();

                for (auto entity : view)
                {
                    auto [tc, cc2d] = view.get<TransformComponentLegacy, CircleCollider2DComponentLegacy>(entity);

                    glm::vec3 translation = tc.Translation + glm::vec3(cc2d.Offset, 0.05f);
                    glm::vec3 scale = tc.Scale * glm::vec3(cc2d.Radius * 2.0f);

                    glm::mat4 transform = glm::translate(glm::mat4(1.0f), translation);
                    transform = glm::scale(transform, scale);

                    Renderer2D::DrawCircle(transform, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), /*thickness=*/0.1f, /*fade=*/0.01f, -1);
                }
            }
            // END Circle Colliders
        }

        Renderer2D::EndScene();
    }
    /**** BEGIN EditorLayerLegacy::OnOverlayRender ****/

    // s_EditorLayer->OnOverlayRender();

    GetGeoPass()->GetSpecification().TargetFramebuffer->Bind();
}

void SceneRendererOpenGLLegacy::CompositePass()
{
    // RenderServices::BeginRenderPass(s_Data.CompositePass, false); // should we clear the framebuffer at this stage?

    s_Data.CompositeShader->Bind();

    auto targetFramebuffer = static_cast<Ref<MoravaFramebuffer>>(s_Data.GeoPass->GetSpecification().TargetFramebuffer);

    targetFramebuffer->GetTextureAttachmentColor()->Bind(EditorSharedDataLegacy::s_SamplerSlots.at("u_Texture"));
    s_Data.CompositeShader->SetInt("u_Texture", EditorSharedDataLegacy::s_SamplerSlots.at("u_Texture"));

    // ERROR: OpenGLMoravaShader::SetFloat() failed [name='u_Exposure', location='-1']
    // s_Data.CompositeShader->SetFloat("u_Exposure", EditorLayerLegacy::GetMainCameraComponent().Camera.GetExposure()); // s_Data.SceneData.SceneCamera.Camera

    s_Data.CompositeShader->SetInt("u_TextureSamples", s_Data.GeoPass->GetSpecification().TargetFramebuffer->GetSpecification().Samples);
    s_Data.CompositeShader->Validate();

    // RenderServices::SubmitFullscreenQuad(Ref<HazelMaterial>());
    // RenderServices::EndRenderPass();
}

void SceneRendererOpenGLLegacy::BloomBlurPass()
{
}

void SceneRendererOpenGLLegacy::ShadowMapPass()
{
    /****
    auto& directionalLights = s_Data.SceneData.SceneLightEnvironment.DirectionalLights;
    if (directionalLights[0].Multiplier == 0.0f || !directionalLights[0].CastShadows)
    {
        for (int i = 0; i < 4; i++)
        {
            RenderServices::BeginRenderPass(s_Data.ShadowMapRenderPass[i]);
            RenderServices::EndRenderPass();
        }
        return;
    }

    CascadeData cascades[4];
    CalculateCascades(cascades, directionalLights[0].Direction);
    s_Data.LightViewMatrix = cascades[0].View;

    // RenderServices::Submit([](){});
    {
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
    }

    for (int i = 0; i < 4; i++)
    {
        s_Data.CascadeSplits[i] = cascades[i].SplitDepth;

        RenderServices::BeginRenderPass(s_Data.ShadowMapRenderPass[i]);

        glm::mat4 shadowMapVP = cascades[i].ViewProj;

        static glm::mat4 scaleBiasMatrix = glm::scale(glm::mat4(1.0f), { 0.5f, 0.5f, 0.5f }) * glm::translate(glm::mat4(1.0f), { 1, 1, 1 });
        s_Data.LightMatrices[i] = scaleBiasMatrix * cascades[i].ViewProj;


        // Render entities
        for (auto& dc : s_Data.ShadowPassDrawList)
        {
            std::shared_ptr<Shader> shader = dc.Mesh->IsAnimated() ? s_Data.ShadowMapAnimShader : s_Data.ShadowMapShader;
            shader->SetMat4("u_ViewProjection", shadowMapVP);
            RenderServices::SubmitMeshWithShader(dc.Mesh, dc.Transform, shader);
        }

        RenderServices::EndRenderPass();
    }
    ****/
}

void SceneRendererOpenGLLegacy::SubmitEntityEnvMap(EntityLegacy entity)
{
    auto mesh = entity.GetComponent<MeshComponentLegacy>().Mesh;
    if (!mesh) {
        return;
    }

    auto transform = entity.GetComponent<TransformComponentLegacy>().GetTransform();

    auto name = entity.GetComponent<TagComponentLegacy>().Tag;
    AddToDrawList(name, mesh, entity, transform);
}

void SceneRendererOpenGLLegacy::FlushDrawList()
{
    // MORAVA_CORE_ASSERT(!s_Data.ActiveScene, "");

    //  if (!s_Data.ActiveScene) {
    //      Log::GetLogger()->error("Active scene is not specified!");
    //  }

    GeometryPass();
    // Log::GetLogger()->debug("EnvironmentMap::FlushDrawList GeometryPass executed...");
    // CompositePass(framebuffer?);
    // Log::GetLogger()->debug("EnvironmentMap::FlushDrawList CompositePass executed...");

    // m_Data.DrawList.clear(); // TODO: make DrawList update every tick
    //  m_Data.SceneData = {};   // TODO: make SceneData update every tick
}

uint32_t SceneRendererOpenGLLegacy::GetFinalColorBufferRendererID()
{
    auto targetFramebuffer = static_cast<Ref<MoravaFramebuffer>>(s_Data.CompositePass->GetSpecification().TargetFramebuffer);

    return (uint32_t)targetFramebuffer->GetTextureAttachmentColor()->GetID();
}

SceneRendererOptionsLegacy& SceneRendererOpenGLLegacy::GetOptions()
{
    return s_Data.Options;
}

Ref<TextureCube> SceneRendererOpenGLLegacy::GetRadianceMap()
{
    return s_Data.SceneData.SceneEnvironment.RadianceMap;
}

Ref<TextureCube> SceneRendererOpenGLLegacy::GetIrradianceMap()
{
    return s_Data.SceneData.SceneEnvironment.IrradianceMap;
}

Ref<Texture2D> SceneRendererOpenGLLegacy::GetBRDFLUT()
{
    return s_Data.BRDFLUT;
}

Ref<MoravaShader> SceneRendererOpenGLLegacy::GetShaderComposite()
{
    return s_Data.CompositeShader;
}

Ref<RenderPass> SceneRendererOpenGLLegacy::GetGeoPass()
{
    return s_Data.GeoPass;
}

Ref<RenderPass> SceneRendererOpenGLLegacy::GetCompositePass()
{
    return s_Data.CompositePass;
}

void SceneRendererOpenGLLegacy::CreateDrawCommand(std::string fileNameNoExt, Ref<Model> mesh)
{
    // s_Data.DrawList.clear(); // doesn't work for multiple meshes on the scene
    SceneRendererOpenGLData::DrawCommand drawCommand;

    drawCommand.Name = fileNameNoExt;
    drawCommand.MeshPtr = mesh;
    drawCommand.Transform = glm::mat4(1.0f);

    s_Data.DrawList.push_back(drawCommand);
}

SceneLightLegacy& SceneRendererOpenGLLegacy::GetActiveLight()
{
    return s_Data.SceneData.ActiveLight;
}

void SceneRendererOpenGLLegacy::SetActiveLight(SceneLightLegacy& light)
{
    s_Data.SceneData.ActiveLight = light;
}

void SceneRendererOpenGLLegacy::AddToDrawList(std::string name, Ref<Model> mesh, EntityLegacy entity, glm::mat4 transform)
{
    s_Data.DrawList.push_back({ name, mesh.Raw(), entity.GetMaterial(), transform });
}

Ref<RenderPass> SceneRendererOpenGLLegacy::GetFinalRenderPass()
{
    return s_Data.CompositePass;
}

Ref<FramebufferTexture> SceneRendererOpenGLLegacy::GetFinalColorBuffer()
{
    auto targetFramebuffer = static_cast<Ref<MoravaFramebuffer>>(s_Data.CompositePass->GetSpecification().TargetFramebuffer);

    return targetFramebuffer->GetTextureAttachmentColor();
}
