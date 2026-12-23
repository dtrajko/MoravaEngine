#include "EnvMapSceneRendererLegacy.h"
#include "Core/EnginePaths.h"

#include "H2M/Core/Assertions.h"
#include "H2M/ImGui/ImGuiH2M.h"
#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLRenderPassH2M.h"
#include "H2M/Platform/OpenGL/OpenGLShaderH2M.h"
#include "H2M/Platform/OpenGL/OpenGLTextureH2M.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#endif
#include "H2M/Renderer/Shader.h"
#include "H2M/Renderer/Renderer2D.h"
#include "H2M/Renderer/Model.h"
#include "H2M/Renderer/RenderServices.h"
#include "H2M/Scene/ComponentsLegacy.h"
#include "H2M/Scene/SceneLegacy.h"

#include "Core/Application.h"
#include "Core/Log.h"
#include "Core/ResourceManager.h"
#include "EnvMap/EditorLayerLegacy.h"
#include "ImGui/ImGuiWrapper.h"
#include "Material/MaterialLibraryLegacy.h"
#include "Renderer_Legacy/RendererBasic.h"
#include "Shader/MoravaShaderLibrary.h"


EditorLayerLegacy* EnvMapSceneRendererLegacy::s_EditorLayer;

H2M::Ref<MoravaShader> EnvMapSceneRendererLegacy::s_ShaderEquirectangularConversion;
H2M::Ref<MoravaShader> EnvMapSceneRendererLegacy::s_ShaderEnvFiltering;
H2M::Ref<MoravaShader> EnvMapSceneRendererLegacy::s_ShaderEnvIrradiance;
H2M::Ref<MoravaShader> EnvMapSceneRendererLegacy::s_ShaderGrid;
H2M::Ref<MoravaShader> EnvMapSceneRendererLegacy::s_ShaderSkybox;
// H2M::Ref<H2M::TextureCube> EnvMapSceneRendererLegacy::s_EnvUnfiltered;
H2M::Ref<H2M::Texture2D> EnvMapSceneRendererLegacy::s_EnvEquirect;
// H2M::Ref<H2M::TextureCube> EnvMapSceneRendererLegacy::s_EnvFiltered;
// H2M::Ref<H2M::TextureCube> EnvMapSceneRendererLegacy::s_IrradianceMap;
float EnvMapSceneRendererLegacy::s_GridScale = 16.025f;
float EnvMapSceneRendererLegacy::s_GridSize = 0.025f;
uint32_t EnvMapSceneRendererLegacy::s_FramebufferWidth = 1280;
uint32_t EnvMapSceneRendererLegacy::s_FramebufferHeight = 720;

// variables from SceneRenderer
H2M::Ref<H2M::RenderCommandBuffer> EnvMapSceneRendererLegacy::s_CommandBuffer;

EnvMapSceneRendererLegacy::UBRendererData EnvMapSceneRendererLegacy::s_RendererDataUB;

float EnvMapSceneRendererLegacy::s_CascadeSplitLambda = 0.92f;
float EnvMapSceneRendererLegacy::s_CascadeFarPlaneOffset = 50.0f;
float EnvMapSceneRendererLegacy::s_CascadeNearPlaneOffset = -50.0f;

H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_GeometryPipeline;
H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_SelectedGeometryPipeline;
H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_GeometryWireframePipeline;
H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_GeometryWireframeOnTopPipeline;
H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_PreDepthPipeline;
H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_CompositePipeline;
H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_ShadowPassPipelines[4];
H2M::Ref<H2M::ShaderMaterial> EnvMapSceneRendererLegacy::s_ShadowPassMaterial;
H2M::Ref<H2M::ShaderMaterial> EnvMapSceneRendererLegacy::s_PreDepthMaterial;
H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_SkyboxPipeline;
H2M::Ref<H2M::ShaderMaterial> EnvMapSceneRendererLegacy::s_SkyboxMaterial;
H2M::Ref<H2M::Pipeline> EnvMapSceneRendererLegacy::s_DOFPipeline;
H2M::Ref<H2M::ShaderMaterial> EnvMapSceneRendererLegacy::s_DOFMaterial;

EnvMapOptionsLegacy EnvMapSceneRendererLegacy::s_Options;

H2M::Ref<H2M::Texture2D> EnvMapSceneRendererLegacy::s_BloomComputeTextures[3];

bool EnvMapSceneRendererLegacy::s_ResourcesCreated = false;

BloomSettingsLegacy EnvMapSceneRendererLegacy::s_BloomSettings;
H2M::Ref<H2M::Texture2D> EnvMapSceneRendererLegacy::s_BloomDirtTexture;

EnvMapSceneRendererLegacy::GPUTimeQueries EnvMapSceneRendererLegacy::s_GPUTimeQueries;

H2M::Ref<H2M::Renderer2D> EnvMapSceneRendererLegacy::s_Renderer2D;


struct EnvMapSceneRendererData
{
    const H2M::SceneLegacy* ActiveScene = nullptr;
    struct SceneInfo
    {
        H2M::SceneRendererCamera SceneCamera;

        // Resources
        Ref<H2M::ShaderMaterial> HazelSkyboxMaterial;
        MaterialLegacy* SkyboxMaterial;
        H2M::Environment SceneEnvironment;
        H2M::SceneLightLegacy ActiveLight;
    } SceneData;

    H2M::Ref<H2M::Texture2D> BRDFLUT;

    H2M::Ref<MoravaShader> CompositeShader;

    H2M::Ref<H2M::RenderPass> GeoPass;
    H2M::Ref<H2M::RenderPass> CompositePass;
    H2M::Ref<H2M::RenderPass> ActiveRenderPass;

    struct DrawCommand
    {
        std::string Name;
        H2M::Ref<H2M::Model> MeshPtr;
        MaterialLegacy* MaterialPtr;
        glm::mat4 Transform;
    };
    std::vector<DrawCommand> DrawList;
    std::vector<DrawCommand> SelectedMeshDrawList;

    // Grid
    MaterialLegacy* GridMaterial;
    // Ref<Shader> HazelGridShader;
    // Ref<MoravaShader> GridShader;
    Ref<H2M::ShaderMaterial> OutlineMaterial;

    H2M::SceneRendererOptionsLegacy Options;

    // Renderer data
    H2M::RenderCommandQueue* m_CommandQueue;
};

static EnvMapSceneRendererData s_Data;

void EnvMapSceneRendererLegacy::Init(std::string filepath, H2M::SceneLegacy* scene, EditorLayerLegacy* editorLayer)
{
    H2M::SceneLegacy::s_SubmitEntity = &EnvMapSceneRendererLegacy::SubmitEntity; // the scene's meshes are drawn here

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
    // s_Data.OutlineMaterial = H2M::Ref<ShaderMaterial>::Create(s_ShaderGrid);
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

    H2M::RenderPassSpecification geoRenderPassSpec;
    geoRenderPassSpec.TargetFramebuffer = MoravaFramebuffer::Create(geoFramebufferSpec);

    auto targetFramebufferGeo = static_cast<H2M::Ref<MoravaFramebuffer>>(geoRenderPassSpec.TargetFramebuffer);

    targetFramebufferGeo->AddColorAttachment(geoFramebufferSpec);
    targetFramebufferGeo->AddDepthAttachment(geoFramebufferDepthSpec);
    Log::GetLogger()->debug("Generating the GEO RenderPass framebuffer with AttachmentFormat::RGBA16F");

    targetFramebufferGeo->Generate(geoFramebufferSpec.Width, geoFramebufferSpec.Height);

    s_Data.GeoPass = H2M::RenderPass::Create(geoRenderPassSpec);

    FramebufferSpecificationLegacy compFramebufferSpec;
    compFramebufferSpec.Width = s_FramebufferWidth;
    compFramebufferSpec.Height = s_FramebufferHeight;
    compFramebufferSpec.attachmentType = AttachmentType::Texture;
    compFramebufferSpec.attachmentFormat = AttachmentFormat::RGBA;
    compFramebufferSpec.ClearColor = { 0.5f, 0.1f, 0.1f, 1.0f };

    isMultisample = compFramebufferSpec.Samples > 1;

    H2M::RenderPassSpecification compRenderPassSpec;
    compRenderPassSpec.TargetFramebuffer = MoravaFramebuffer::Create(compFramebufferSpec);

    auto targetFramebufferComp = static_cast<H2M::Ref<MoravaFramebuffer>>(compRenderPassSpec.TargetFramebuffer);

    targetFramebufferComp->AddColorAttachment(compFramebufferSpec);

    FramebufferSpecificationLegacy compFramebufferDepthSpec;
    compFramebufferDepthSpec = compFramebufferSpec;
    compFramebufferDepthSpec.attachmentType = AttachmentType::Renderbuffer;
    compFramebufferDepthSpec.attachmentFormat = AttachmentFormat::Depth;
    targetFramebufferComp->AddDepthAttachment(compFramebufferDepthSpec);

    Log::GetLogger()->debug("Generating the COMPOSITE RenderPass framebuffer with AttachmentFormat::RGBA");
    targetFramebufferComp->Generate(compFramebufferSpec.Width, compFramebufferSpec.Height);
    s_Data.CompositePass = H2M::RenderPass::Create(compRenderPassSpec);

    s_Data.BRDFLUT = H2M::Texture2D::Create(TEXTURES_DIR "/Hazel/BRDF_LUT.tga", false);

    s_Renderer2D = H2M::Ref<H2M::Renderer2D>::Create();
}

void EnvMapSceneRendererLegacy::SetupShaders()
{
    MoravaShaderSpecification moravaShaderSpecification;
    moravaShaderSpecification.ShaderType = MoravaShaderSpecification::ShaderType::MoravaShader;
    moravaShaderSpecification.VertexShaderPath = SHADERS_DIR "/Hazel/SceneComposite.vs";
    moravaShaderSpecification.FragmentShaderPath = SHADERS_DIR "/Hazel/SceneComposite.fs";
    moravaShaderSpecification.ForceCompile = false;
    s_Data.CompositeShader = MoravaShader::Create(moravaShaderSpecification);
    Log::GetLogger()->info("EnvMapSceneRendererLegacy: s_ShaderComposite compiled [programID={0}]", s_Data.CompositeShader->GetProgramID());

    s_ShaderEquirectangularConversion = MoravaShader::Create(SHADERS_DIR "/Hazel/EquirectangularToCubeMap.cs");
    Log::GetLogger()->info("EnvMapSceneRendererLegacy: s_ShaderEquirectangularConversion compiled [programID={0}]", s_ShaderEquirectangularConversion->GetProgramID());

    s_ShaderEnvFiltering = MoravaShader::Create(SHADERS_DIR "/Hazel/EnvironmentMipFilter.cs");
    Log::GetLogger()->info("EnvMapSceneRendererLegacy: s_ShaderEnvFiltering compiled [programID={0}]", s_ShaderEnvFiltering->GetProgramID());

    s_ShaderEnvIrradiance = MoravaShader::Create(SHADERS_DIR "/Hazel/EnvironmentIrradiance.cs");
    Log::GetLogger()->info("EnvMapSceneRendererLegacy: s_ShaderEnvIrradiance compiled [programID={0}]", s_ShaderEnvIrradiance->GetProgramID());

    s_ShaderSkybox = MoravaShader::Create(SHADERS_DIR "/Hazel/Skybox.vs", SHADERS_DIR "/Hazel/Skybox.fs");
    Log::GetLogger()->info("EnvMapSceneRendererLegacy: s_ShaderSkybox compiled [programID={0}]", s_ShaderSkybox->GetProgramID());

    s_ShaderGrid = MoravaShader::Create(SHADERS_DIR "/Hazel/Grid.vs", SHADERS_DIR "/Hazel/Grid.fs");
    Log::GetLogger()->info("EnvMapSceneRendererLegacy: s_ShaderGrid compiled [programID={0}]", s_ShaderGrid->GetProgramID());

    ResourceManager::AddShader("Hazel/SceneComposite", s_Data.CompositeShader);
    ResourceManager::AddShader("Hazel/EquirectangularToCubeMap", s_ShaderEquirectangularConversion.Raw());
    ResourceManager::AddShader("Hazel/EnvironmentMipFilter", s_ShaderEnvFiltering.Raw());
    ResourceManager::AddShader("Hazel/EnvironmentIrradiance", s_ShaderEnvIrradiance.Raw());
    ResourceManager::AddShader("Hazel/Skybox", s_ShaderSkybox.Raw());
    ResourceManager::AddShader("Hazel/Grid", s_ShaderGrid.Raw());
}

// Moved from EnvironmentMap
H2M::Environment EnvMapSceneRendererLegacy::Load(const std::string& filepath)
{
    auto [radiance, irradiance] = CreateEnvironmentMap(filepath);
    // auto [radiance, irradiance] = H2M::RenderServices::CreateEnvironmentMap(filepath);
    return { radiance, irradiance };
}

void EnvMapSceneRendererLegacy::SetViewportSize(uint32_t width, uint32_t height)
{
    s_Data.GeoPass->GetSpecification().TargetFramebuffer->Resize(width, height, true);
    s_Data.CompositePass->GetSpecification().TargetFramebuffer->Resize(width, height, true);
}

void EnvMapSceneRendererLegacy::BeginScene(H2M::SceneLegacy* scene, const H2M::SceneRendererCamera& camera)
{
    // MORAVA_CORE_ASSERT(!s_Data.ActiveScene, "");

    s_Data.ActiveScene = scene;

    s_Data.SceneData.SceneCamera = camera;
}

void EnvMapSceneRendererLegacy::EndScene()
{
    MORAVA_CORE_ASSERT(s_Data.ActiveScene, "");

    s_Data.ActiveScene = nullptr;

    FlushDrawList();
}

void EnvMapSceneRendererLegacy::SubmitMesh(Ref<Mesh> mesh, const glm::mat4& transform, Ref<H2M::ShaderMaterial> overrideMaterial)
{
}

void EnvMapSceneRendererLegacy::SubmitSelectedMesh(Ref<Mesh> mesh, const glm::mat4& transform)
{
}

void EnvMapSceneRendererLegacy::SubmitEntity(H2M::EntityLegacy entity)
{
    // TODO: Culling, sorting, etc.

    auto& mesh = entity.GetComponent<H2M::MeshComponentLegacy>().Mesh;
    if (!mesh) {
        return;
    }

    // TODO: s_Data.DrawList.push_back({ mesh, entity->GetMaterial(), entity->GetTransform() });
}

H2M::SceneRendererCamera& EnvMapSceneRendererLegacy::GetCamera()
{
    return s_Data.SceneData.SceneCamera;
}

static Ref<H2M::Shader> equirectangularConversionShader, envFilteringShader, envIrradianceShader;

// Moved from EnvironmentMap
void EnvMapSceneRendererLegacy::SetEnvironment(H2M::Environment environment)
{
    s_Data.SceneData.SceneEnvironment = environment;
}

/****
 * HDR environment maps differ in absolute brightness by several stops, so one fixed exposure can't suit them all.
 * Returns the exposure that maps the log-average luminance of the equirectangular map to middle grey (0.18),
 * computed on a small mip level and weighted by the solid angle of each texel row.
 ****/
static float ComputeAutoExposure(const H2M::Ref<H2M::Texture2D>& equirect)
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
std::pair<H2M::Ref<H2M::TextureCube>, H2M::Ref<H2M::TextureCube>> EnvMapSceneRendererLegacy::CreateEnvironmentMap(const std::string& filepath)
{
    Log::GetLogger()->debug("ComputeEnvironmentMaps: {0}", H2M::RenderServices::GetConfig().ComputeEnvironmentMaps);

    if (!H2M::RenderServices::GetConfig().ComputeEnvironmentMaps)
    {
        return { H2M::RenderServices::GetBlackCubeTexture(), H2M::RenderServices::GetBlackCubeTexture() };
    }

#if defined(GRAPHICS_API_OPENGL)
    const uint32_t cubemapSize = H2M::RenderServices::GetConfig().EnvironmentMapResolution;
    const uint32_t irradianceMapSize = 32;

    H2M::Ref<H2M::OpenGLTextureCubeH2M> envUnfiltered = H2M::TextureCube::Create(H2M::ImageFormat::RGBA16F, cubemapSize, cubemapSize).As<H2M::OpenGLTextureCubeH2M>();
    // Ref<OpenGLShaderH2M> equirectangularConversionShader = RenderServices::GetShaderLibrary()->Get("EquirectangularToCubeMap").As<OpenGLShaderH2M>();
    H2M::Ref<H2M::OpenGLShaderH2M> equirectangularConversionShader = ResourceManager::GetShader("Hazel/EquirectangularToCubeMap").As<H2M::OpenGLShaderH2M>();
    s_EnvEquirect = H2M::Texture2D::Create(filepath, false);

    // MORAVA_CORE_ASSERT(envEquirect->GetFormat() == ImageFormat::RGBA32F, "Texture is not HDR!");
    if (s_EnvEquirect->GetFormat() != H2M::ImageFormat::RGBA32F)
    {
        Log::GetLogger()->error("Texture is not HDR!");
    }

    EnvMapSharedData::s_EnvMapAutoExposure = ComputeAutoExposure(s_EnvEquirect);

    equirectangularConversionShader->Bind();
    s_EnvEquirect->Bind(1);
    // RenderServices::Submit([envUnfiltered, cubemapSize, envEquirect]() {});
    {
        glBindImageTexture(0, envUnfiltered->GetRendererID(), 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(cubemapSize / 32, cubemapSize / 32, 6);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glGenerateTextureMipmap(envUnfiltered->GetRendererID());
    }

    // Ref<OpenGLShaderH2M> envFilteringShader = RenderServices::GetShaderLibrary()->Get("EnvironmentMipFilter").As<OpenGLShaderH2M>();
    H2M::Ref<H2M::OpenGLShaderH2M> envFilteringShader = ResourceManager::GetShader("Hazel/EnvironmentMipFilter").As<H2M::OpenGLShaderH2M>();

    // s_EnvFiltered = H2M::TextureCube::Create(H2M::ImageFormat::RGBA16F, cubemapSize, cubemapSize, true);
    H2M::Ref<H2M::OpenGLTextureCubeH2M> envFiltered = H2M::TextureCube::Create(H2M::ImageFormat::RGBA16F, cubemapSize, cubemapSize).As<H2M::OpenGLTextureCubeH2M>();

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

    // Ref<OpenGLShaderH2M> envIrradianceShader = RenderServices::GetShaderLibrary()->Get("EnvironmentIrradiance").As<OpenGLShaderH2M>();
    H2M::Ref<H2M::OpenGLShaderH2M> envIrradianceShader = ResourceManager::GetShader("Hazel/EnvironmentIrradiance").As<H2M::OpenGLShaderH2M>();

    // s_IrradianceMap = H2M::TextureCube::Create(H2M::ImageFormat::RGBA16F, irradianceMapSize, irradianceMapSize, true);
    H2M::Ref<H2M::OpenGLTextureCubeH2M> irradianceMap = H2M::TextureCube::Create(H2M::ImageFormat::RGBA16F, irradianceMapSize, irradianceMapSize).As<H2M::OpenGLTextureCubeH2M>();

    envIrradianceShader->Bind();
    envFiltered->Bind(1);

    // RenderServices::Submit([irradianceMap, envIrradianceShader]() {});
    {
        glBindImageTexture(0, irradianceMap->GetID(), 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);

        const GLint samplesUniformLocation = glGetUniformLocation(envIrradianceShader->GetRendererID(), "u_Uniforms.Samples");
        // MORAVA_CORE_ASSERT(samplesUniformLocation != -1);
        const uint32_t samples = H2M::RenderServices::GetConfig().IrradianceMapComputeSamples;
        glUniform1ui(samplesUniformLocation, samples);

        glDispatchCompute(irradianceMap->GetWidth() / 32, irradianceMap->GetHeight() / 32, 6);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glGenerateTextureMipmap(irradianceMap->GetID());
    }

    return { envFiltered, irradianceMap };
#else
    // The maps are computed with OpenGL compute shaders
    return { H2M::RenderServices::GetBlackCubeTexture(), H2M::RenderServices::GetBlackCubeTexture() };
#endif
}

void EnvMapSceneRendererLegacy::RenderSkybox()
{
    RendererBasic::DisableCulling();
    RendererBasic::DisableDepthTest();

    // render skybox (render as last to prevent overdraw)
    EnvMapSceneRendererLegacy::s_ShaderSkybox->Bind();

    EnvMapSceneRendererLegacy::GetRadianceMap()->Bind(EnvMapSharedData::s_SamplerSlots.at("u_Texture"));

    glm::mat4 viewProj = GetViewProjection();
    // Rotate skybox by 180 degrees
    viewProj = glm::rotate(viewProj, glm::radians(180.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    EnvMapSceneRendererLegacy::s_ShaderSkybox->SetMat4("u_InverseVP", glm::inverse(viewProj));

    s_ShaderSkybox->SetInt("u_Texture", EnvMapSharedData::s_SamplerSlots.at("u_Texture"));
    s_ShaderSkybox->SetFloat("u_TextureLod", s_EditorLayer->GetActiveScene()->GetSkyboxLod());
    s_ShaderSkybox->SetFloat("u_Exposure", s_EditorLayer->GetMainCameraComponent().Camera.GetExposure() * EnvMapSharedData::GetAutoExposure() * EnvMapSharedData::s_SkyboxExposureFactor); // originally used in Shaders/Hazel/SceneComposite
    s_ShaderSkybox->SetFloat("u_Gamma", EnvMapSharedData::s_DisplayGamma);

    EnvMapSharedData::s_SkyboxCube->Render();

    EnvMapSceneRendererLegacy::s_ShaderSkybox->Unbind();
}

void EnvMapSceneRendererLegacy::RenderHazelGrid()
{
    // Grid
    // -- Shaders/Hazel/Grid.vs
    // ---- uniform mat4 u_ViewProjection;
    // ---- uniform mat4 u_Transform;
    // -- Shaders/Hazel/Grid.fs
    // ---- uniform float u_Scale;
    // ---- uniform float u_Res;

    s_ShaderGrid->Bind();
    s_ShaderGrid->SetFloat("u_Scale", EnvMapSceneRendererLegacy::s_GridScale);
    s_ShaderGrid->SetFloat("u_Res", EnvMapSceneRendererLegacy::s_GridSize);

    glm::mat4 viewProj = GetViewProjection();
    s_ShaderGrid->SetMat4("u_ViewProjection", viewProj);

    bool depthTest = true;

    glm::mat4 transform = glm::mat4(1.0f);
    transform = glm::scale(transform, glm::vec3(16.0f, 1.0f, 16.0f));
    transform = glm::rotate(transform, glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    s_ShaderGrid->SetMat4("u_Transform", transform);

    EnvMapSharedData::s_Quad->Render();

    RendererBasic::EnableTransparency();
    RendererBasic::EnableMSAA();
}

void EnvMapSceneRendererLegacy::RenderOutline(H2M::Ref<MoravaShader> shader, H2M::EntityLegacy entity, const glm::mat4& entityTransform, H2M::Ref<H2M::MeshPart> submesh)
{
    if (!EnvMapSharedData::s_DisplayOutline) return;

    auto& meshComponent = entity.GetComponent<H2M::MeshComponentLegacy>();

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

void EnvMapSceneRendererLegacy::UpdateShaderPBRUniforms(H2M::Ref<MoravaShader> shaderHazelPBR, H2M::Ref<PBRMaterialLegacy> envMapMaterial)
{
    /**** BEGIN Shaders/Hazel/HazelPBR_Anim / Shaders/Hazel/HazelPBR_Static ***/

    shaderHazelPBR->Bind();

    shaderHazelPBR->SetInt("u_AlbedoTexture", EnvMapSharedData::s_SamplerSlots.at("albedo"));
    shaderHazelPBR->SetInt("u_NormalTexture", EnvMapSharedData::s_SamplerSlots.at("normal"));
    shaderHazelPBR->SetInt("u_MetalnessTexture", EnvMapSharedData::s_SamplerSlots.at("metalness"));
    shaderHazelPBR->SetInt("u_RoughnessTexture", EnvMapSharedData::s_SamplerSlots.at("roughness"));
    shaderHazelPBR->SetInt("u_EmissiveTexture", EnvMapSharedData::s_SamplerSlots.at("emissive"));
    shaderHazelPBR->SetInt("u_AOTexture", EnvMapSharedData::s_SamplerSlots.at("ao"));

    shaderHazelPBR->SetFloat3("u_MaterialUniforms.AlbedoColor", envMapMaterial->GetAlbedoInput().Color);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.Metalness", envMapMaterial->GetMetalnessInput().Value);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.Roughness", envMapMaterial->GetRoughnessInput().Value);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.Emissive", envMapMaterial->GetEmissiveInput().Value);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.AO", envMapMaterial->GetAOInput().Value);

    shaderHazelPBR->SetFloat("u_MaterialUniforms.EnvMapRotation", EnvMapSharedData::s_EnvMapRotation);

    // shaderHazelPBR->SetFloat("u_MaterialUniforms.RadiancePrefilter", EnvMapSharedData::s_RadiancePrefilter ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.AlbedoTexToggle", envMapMaterial->GetAlbedoInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.NormalTexToggle", envMapMaterial->GetNormalInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.MetalnessTexToggle", envMapMaterial->GetMetalnessInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.RoughnessTexToggle", envMapMaterial->GetRoughnessInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.EmissiveTexToggle", envMapMaterial->GetEmissiveInput().UseTexture ? 1.0f : 0.0f);
    shaderHazelPBR->SetFloat("u_MaterialUniforms.AOTexToggle", envMapMaterial->GetAOInput().UseTexture ? 1.0f : 0.0f);

    // apply exposure to Shaders/Hazel/HazelPBR_Anim, considering that Shaders/Hazel/SceneComposite is not yet enabled
    shaderHazelPBR->SetFloat("u_Exposure", s_EditorLayer->GetMainCameraComponent().Camera.GetExposure() * EnvMapSharedData::GetAutoExposure()); // originally used in Shaders/Hazel/SceneComposite
    shaderHazelPBR->SetFloat("u_Gamma", EnvMapSharedData::s_DisplayGamma);

    shaderHazelPBR->SetFloat("u_TilingFactor", envMapMaterial->GetTilingFactor());

    glm::mat4 viewProj = GetViewProjection();
    shaderHazelPBR->SetMat4("u_ViewProjectionMatrix", viewProj);
    shaderHazelPBR->SetFloat3("u_CameraPosition", s_EditorLayer->GetActiveCamera()->GetPosition());
    shaderHazelPBR->SetMat4("u_DirLightTransform", EnvMapSharedData::s_DirLightTransform);

    // Environment (TODO: don't do this per mesh)
    shaderHazelPBR->SetInt("u_EnvRadianceTex", EnvMapSharedData::s_SamplerSlots.at("radiance"));
    shaderHazelPBR->SetInt("u_EnvIrradianceTex", EnvMapSharedData::s_SamplerSlots.at("irradiance"));
    shaderHazelPBR->SetInt("u_BRDFLUTTexture", EnvMapSharedData::s_SamplerSlots.at("BRDF_LUT"));

    // Set lights (TODO: move to light environment and don't do per mesh)
    shaderHazelPBR->SetFloat3("u_DirectionalLights.Direction", EnvMapSceneRendererLegacy::GetActiveLight().Direction);
    shaderHazelPBR->SetFloat3("u_DirectionalLights.Radiance", EnvMapSceneRendererLegacy::GetActiveLight().Radiance);
    shaderHazelPBR->SetFloat("u_DirectionalLights.Multiplier", EnvMapSceneRendererLegacy::GetActiveLight().Multiplier);

    shaderHazelPBR->SetInt("pointLightCount", 1);
    shaderHazelPBR->SetInt("spotLightCount", 1);

    // Point lights / Omni directional shadows
    if (s_EditorLayer->GetPointLightEntities().size() > 0)
    {
        if (s_EditorLayer->GetPointLightEntities().at(0).HasComponent<H2M::PointLightComponentLegacy>())
        {
            auto& plc = s_EditorLayer->GetPointLightEntities().at(0).GetComponent<H2M::PointLightComponentLegacy>();
            auto& tc = s_EditorLayer->GetPointLightEntities().at(0).GetComponent<H2M::TransformComponentLegacy>();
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
        if (s_EditorLayer->GetSpotLightEntities().at(0).HasComponent<H2M::SpotLightComponentLegacy>())
        {
            auto& slc = s_EditorLayer->GetSpotLightEntities().at(0).GetComponent<H2M::SpotLightComponentLegacy>();
            auto& tc = s_EditorLayer->GetSpotLightEntities().at(0).GetComponent<H2M::TransformComponentLegacy>();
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

glm::mat4 EnvMapSceneRendererLegacy::GetViewProjection()
{
    glm::mat4 viewProjECS = s_EditorLayer->GetActiveCamera()->GetViewProjection();
    glm::mat4 viewProj = s_EditorLayer->GetActiveCamera()->GetViewProjection();
    return viewProj;
}

void EnvMapSceneRendererLegacy::OnImGuiRender()
{
    // HZ_PROFILE_FUNC();

    ImGui::Begin("Scene Renderer");

    if (ImGui::TreeNode("Shaders"))
    {
        auto& shaders = H2M::Shader::s_AllShaders;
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

    if (H2M::UI::BeginTreeNode("Visualization"))
    {
        H2M::UI::BeginPropertyGrid();
        H2M::UI::Property("Show Light Complexity", s_RendererDataUB.ShowLightComplexity);
        H2M::UI::Property("Show Shadow Cascades", s_RendererDataUB.ShowCascades);
        static int maxDrawCall = 1000;
        H2M::UI::Property("Max Draw Call", maxDrawCall);
        H2M::UI::EndPropertyGrid();
        H2M::UI::EndTreeNode();
    }

    if (H2M::UI::BeginTreeNode("Render Statistics"))
    {
        // uint32_t frameIndex = H2M::RenderServices::GetCurrentFrameIndex();
        // ImGui::Text("GPU time: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex));

        // ImGui::Text("Shadow Map Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.ShadowMapPassQuery));
        // ImGui::Text("Depth Pre-Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.DepthPrePassQuery));
        // ImGui::Text("Light Culling Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.LightCullingPassQuery));
        // ImGui::Text("Geometry Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.GeometryPassQuery));
        // ImGui::Text("HBAO Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.HBAOPassQuery));
        // ImGui::Text("Bloom Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.BloomComputePassQuery));
        // ImGui::Text("Jump Flood Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.JumpFloodPassQuery));
        // ImGui::Text("Composite Pass: %.3fms", s_CommandBuffer->GetExecutionGPUTime(frameIndex, s_GPUTimeQueries.CompositePassQuery));

        if (H2M::UI::BeginTreeNode("Pipeline Statistics"))
        {
            // const H2M::PipelineStatistics& pipelineStats = s_CommandBuffer->GetPipelineStatistics(frameIndex);
            // ImGui::Text("Input Assembly Vertices: %llu", pipelineStats.InputAssemblyVertices);
            // ImGui::Text("Input Assembly Primitives: %llu", pipelineStats.InputAssemblyPrimitives);
            // ImGui::Text("Vertex Shader Invocations: %llu", pipelineStats.VertexShaderInvocations);
            // ImGui::Text("Clipping Invocations: %llu", pipelineStats.ClippingInvocations);
            // ImGui::Text("Clipping Primitives: %llu", pipelineStats.ClippingPrimitives);
            // ImGui::Text("Fragment Shader Invocations: %llu", pipelineStats.FragmentShaderInvocations);
            // ImGui::Text("Compute Shader Invocations: %llu", pipelineStats.ComputeShaderInvocations);
            H2M::UI::EndTreeNode();
        }

        H2M::UI::EndTreeNode();
    }

    if (H2M::UI::BeginTreeNode("Bloom Settings"))
    {
        H2M::UI::BeginPropertyGrid();
        H2M::UI::Property("Bloom Enabled", s_BloomSettings.Enabled);
        H2M::UI::Property("Threshold", s_BloomSettings.Threshold);
        H2M::UI::Property("Knee", s_BloomSettings.Knee);
        H2M::UI::Property("Upsample Scale", s_BloomSettings.UpsampleScale);
        H2M::UI::Property("Intensity", s_BloomSettings.Intensity, 0.05f, 0.0f, 20.0f);
        H2M::UI::Property("Dirt Intensity", s_BloomSettings.DirtIntensity, 0.05f, 0.0f, 20.0f);

        // TODO(Yan): move this to somewhere else
        // H2M::UI::Image(s_BloomDirtTexture, ImVec2(64, 64));
        if (ImGui::IsItemHovered())
        {
            if (ImGui::IsItemClicked())
            {
                std::wstring filenameW = Application::Get()->OpenFile(L"");
                std::string filename = Util::ToUtf8(filenameW);
                if (!filename.empty())
                {
                    s_BloomDirtTexture = H2M::Texture2D::Create(filename, false);
                }
            }
        }

        H2M::UI::EndPropertyGrid();
        H2M::UI::EndTreeNode();
    }

    if (H2M::UI::BeginTreeNode("Horizon-Based Ambient Occlusion"))
    {
        H2M::UI::BeginPropertyGrid();
        H2M::UI::Property("Enable", s_Options.EnableHBAO);
        H2M::UI::Property("Intensity", s_Options.HBAOIntensity, 0.05f, 0.1f, 4.0f);
        H2M::UI::Property("Radius", s_Options.HBAORadius, 0.05f, 0.0f, 4.0f);
        H2M::UI::Property("Bias", s_Options.HBAOBias, 0.02f, 0.0f, 0.95f);
        H2M::UI::Property("Blur Sharpness", s_Options.HBAOBlurSharpness, 0.5f, 0.0f, 100.f);
        H2M::UI::EndPropertyGrid();

        float size = ImGui::GetContentRegionAvail().x;
        if (s_ResourcesCreated)
        {
            float size = ImGui::GetContentRegionAvail().x;
            auto image = s_GeometryPipeline->GetSpecification().RenderPass->GetSpecification().TargetFramebuffer->GetImage(1);
            // H2M::UI::Image(image, { size, size * (1.0f / image->GetAspectRatio()) }, { 0, 1 }, { 1, 0 });
        }
        H2M::UI::EndTreeNode();
    }

    if (H2M::UI::BeginTreeNode("Shadows"))
    {
        H2M::UI::BeginPropertyGrid();
        H2M::UI::Property("Soft Shadows", s_RendererDataUB.SoftShadows);
        H2M::UI::Property("DirLight Size", s_RendererDataUB.LightSize, 0.01f);
        H2M::UI::Property("Max Shadow Distance", s_RendererDataUB.MaxShadowDistance, 1.0f);
        H2M::UI::Property("Shadow Fade", s_RendererDataUB.ShadowFade, 5.0f);
        H2M::UI::EndPropertyGrid();
        if (H2M::UI::BeginTreeNode("Cascade Settings"))
        {
            H2M::UI::BeginPropertyGrid();
            H2M::UI::Property("Cascade Fading", s_RendererDataUB.CascadeFading);
            H2M::UI::Property("Cascade Transition Fade", s_RendererDataUB.CascadeTransitionFade, 0.05f, 0.0f, FLT_MAX);
            H2M::UI::Property("Cascade Split", s_CascadeSplitLambda, 0.01f);
            H2M::UI::Property("CascadeNearPlaneOffset", s_CascadeNearPlaneOffset, 0.1f, -FLT_MAX, 0.0f);
            H2M::UI::Property("CascadeFarPlaneOffset", s_CascadeFarPlaneOffset, 0.1f, 0.0f, FLT_MAX);
            H2M::UI::EndPropertyGrid();
            H2M::UI::EndTreeNode();
        }

        if (H2M::UI::BeginTreeNode("Shadow Map", false))
        {
            static int cascadeIndex = 0;
            // auto fb = s_ShadowPassPipelines[cascadeIndex]->GetSpecification().RenderPass->GetSpecification().TargetFramebuffer;
            // auto image = fb->GetDepthImage();

            float size = ImGui::GetContentRegionAvail().x; // (float)fb->GetWidth() * 0.5f, (float)fb->GetHeight() * 0.5f
            H2M::UI::BeginPropertyGrid();
            H2M::UI::PropertySlider("Cascade Index", cascadeIndex, 0, 3);
            H2M::UI::EndPropertyGrid();
            if (s_ResourcesCreated)
            {
                // H2M::UI::Image(image, (uint32_t)cascadeIndex, { size, size }, { 0, 1 }, { 1, 0 });
            }
            H2M::UI::EndTreeNode();
        }

        H2M::UI::EndTreeNode();
    }

    if (H2M::UI::BeginTreeNode("Compute Bloom"))
    {
        float size = ImGui::GetContentRegionAvail().x;
        if (s_ResourcesCreated)
        {
            static int tex = 0;
            H2M::UI::PropertySlider("Texture", tex, 0, 2);
            static int mip = 0;
            auto [mipWidth, mipHeight] = s_BloomComputeTextures[tex]->GetMipSize(mip);
            std::string label = fmt::format("Mip ({0}x{1})", mipWidth, mipHeight);
            H2M::UI::PropertySlider(label.c_str(), mip, 0, s_BloomComputeTextures[tex]->GetMipLevelCount() - 1);
            // H2M::UI::ImageMip(s_BloomComputeTextures[tex]->GetImage(), mip, { size, size * (1.0f / s_BloomComputeTextures[tex]->GetImage()->GetAspectRatio()) }, { 0, 1 }, { 1, 0 });
        }
        H2M::UI::EndTreeNode();
    }

    ImGui::End();
}

void EnvMapSceneRendererLegacy::GeometryPass()
{
    RendererBasic::EnableTransparency();
    RendererBasic::EnableMSAA();

    glm::mat4 viewProj = GetViewProjection();

    GetRadianceMap()->Bind(EnvMapSharedData::s_SamplerSlots.at("radiance"));
    GetIrradianceMap()->Bind(EnvMapSharedData::s_SamplerSlots.at("irradiance"));
    GetBRDFLUT()->Bind(EnvMapSharedData::s_SamplerSlots.at("BRDF_LUT"));

    uint32_t samplerSlot = EnvMapSharedData::s_SamplerSlots.at("albedo");

    RenderSkybox();

    if (EnvMapSharedData::s_DisplayHazelGrid) {
        RenderHazelGrid();
    }

    auto meshEntities = s_EditorLayer->GetActiveScene()->GetAllEntitiesWith<H2M::MeshComponentLegacy>();
    // auto meshEntities = m_SceneHierarchyPanel->GetContext()->GetAllEntitiesWith<H2M::MeshComponentLegacy>();

    // Render all entities with mesh component
    if (meshEntities.size())
    {
        for (auto entt : meshEntities)
        {
            H2M::EntityLegacy entity = { entt, s_EditorLayer->GetActiveScene().Raw() };
            auto& meshComponent = entity.GetComponent<H2M::MeshComponentLegacy>();

            if (meshComponent.Mesh)
            {
                glm::mat4 entityTransform = glm::mat4(1.0f);
                if (entity && entity.HasComponent<H2M::TransformComponentLegacy>()) {
                    entityTransform = entity.GetComponent<H2M::TransformComponentLegacy>().GetTransform();
                }

                EnvMapSharedData::s_ShaderHazelPBR = meshComponent.Mesh->IsAnimated() ? MoravaShaderLibrary::Get("HazelPBR_Anim") : MoravaShaderLibrary::Get("HazelPBR_Static");

                EnvMapSharedData::s_ShaderHazelPBR->Bind();

                EnvMapSharedData::s_ShaderHazelPBR->SetBool("u_ShowCascades", true);

                EnvMapSharedData::s_ShadowMapDirLight->ReadTexture(EnvMapSharedData::s_SamplerSlots.at("shadow"));
                EnvMapSharedData::s_ShaderHazelPBR->SetInt("u_ShadowMap", EnvMapSharedData::s_SamplerSlots.at("shadow"));

                {
                    EnvMapSharedData::s_OmniShadowMapPointLight->ReadTexture(EnvMapSharedData::s_SamplerSlots.at("shadow_omni"));
                    EnvMapSharedData::s_ShaderHazelPBR->SetInt("u_OmniShadowMaps[0].shadowMap", EnvMapSharedData::s_SamplerSlots.at("shadow_omni"));

                    float farPlane = 1000.0f;
                    if (s_EditorLayer->GetPointLightEntities().size() > 0)
                    {
                        if (s_EditorLayer->GetPointLightEntities().at(0).HasComponent<H2M::PointLightComponentLegacy>())
                        {
                            farPlane = s_EditorLayer->GetPointLightEntities().at(0).GetComponent<H2M::PointLightComponentLegacy>().FarPlane;
                        }
                    }
                    EnvMapSharedData::s_ShaderHazelPBR->SetFloat("u_OmniShadowMaps[0].farPlane", farPlane);
                }

                {
                    EnvMapSharedData::s_OmniShadowMapSpotLight->ReadTexture(EnvMapSharedData::s_SamplerSlots.at("shadow_omni") + 1);
                    EnvMapSharedData::s_ShaderHazelPBR->SetInt("u_OmniShadowMaps[1].shadowMap", EnvMapSharedData::s_SamplerSlots.at("shadow_omni") + 1);

                    float farPlane = 1000.0f;
                    if (s_EditorLayer->GetSpotLightEntities().size() > 0)
                    {
                        if (s_EditorLayer->GetSpotLightEntities().at(0).HasComponent<H2M::SpotLightComponentLegacy>())
                        {
                            farPlane = s_EditorLayer->GetSpotLightEntities().at(0).GetComponent<H2M::SpotLightComponentLegacy>().FarPlane;
                        }
                    }
                    EnvMapSharedData::s_ShaderHazelPBR->SetFloat("u_OmniShadowMaps[1].farPlane", farPlane);
                }

                H2M::Ref<PBRMaterialLegacy> envMapMaterial = H2M::Ref<PBRMaterialLegacy>();
                std::string materialUUID;

                for (H2M::Ref<H2M::MeshPart> submesh : meshComponent.Mesh->GetMeshes())
                {
                    materialUUID = MaterialLibraryLegacy::GetSubmeshMaterialUUID(meshComponent.Mesh.Raw(), submesh, entity);

                    RenderOutline(EnvMapSharedData::s_ShaderOutline, entity, entityTransform, submesh);

                    // Render Submesh
                    // load submesh materials for each specific submesh from the s_EnvMapMaterials list
                    if (MaterialLibraryLegacy::s_EnvMapMaterials.find(materialUUID) != MaterialLibraryLegacy::s_EnvMapMaterials.end())
                    {
                        envMapMaterial = MaterialLibraryLegacy::s_EnvMapMaterials.at(materialUUID);
                        UpdateShaderPBRUniforms(EnvMapSharedData::s_ShaderHazelPBR, envMapMaterial);
                    }

                    bool wireframeEnabledScene = EnvMapSharedData::s_Scene->IsWireframeEnabled();
                    bool wireframeEnabledModel = EnvMapSharedData::s_DisplayWireframe;

                    // Log::GetLogger()->debug("wireframeEnabledScene: {0}, wireframeEnabledModel: {1}", wireframeEnabledScene, wireframeEnabledModel);

                    submesh->Render(meshComponent.Mesh, EnvMapSharedData::s_ShaderHazelPBR, entityTransform, samplerSlot,
                        MaterialLibraryLegacy::s_EnvMapMaterials, entity, wireframeEnabledScene, wireframeEnabledModel);
                }
            }
        }
    }

    // BEGIN Draw Lines Renderer2D
    H2M::Renderer2D::BeginScene(viewProj, true);
    {
        // BEGIN Draw Lines
        if (EnvMapSharedData::s_DisplayRay)
        {
            glm::vec3 camPosition = s_EditorLayer->GetActiveCamera()->GetPosition();
            H2M::Renderer2D::DrawLine(EnvMapSharedData::s_NewRay, EnvMapSharedData::s_NewRay + glm::vec3(1.0f, 0.0f, 0.0f) * 100.0f, glm::vec4(0.0f, 1.0f, 1.0f, 1.0f));
        }
        // END Draw Lines

        // BEGIN Draw AABB Bounding Boxes
        if (EntitySelection::s_SelectionContext.size())
        {
            for (auto selection : EntitySelection::s_SelectionContext)
            {
                if (selection.Mesh) {
                    H2M::EntityLegacy meshEntity = selection.Entity;
                    glm::mat4 transform = glm::mat4(1.0f);
                    if (meshEntity.HasComponent<H2M::TransformComponentLegacy>())
                    {
                        transform = meshEntity.GetComponent<H2M::TransformComponentLegacy>().GetTransform();
                    }
                    glm::vec4 color = EditorLayerLegacy::s_SelectionMode == SelectionMode::Entity ? glm::vec4(1.0f, 1.0f, 1.0f, 1.0f) : glm::vec4(0.2f, 0.9f, 0.2f, 1.0f);
                    H2M::RenderServices::DrawAABB(selection.Mesh->BoundingBox, transform * selection.Mesh->Transform, color);
                }
            }
        }
        // END Draw AABB Bounding Boxes
    }
    H2M::Renderer2D::EndScene();
    // END Draw Lines Renderer2D

    // BEGIN Renderer2D
    H2M::Renderer2D::BeginScene(viewProj, true);
    {
        // RendererBasic::SetLineThickness(2.0f);
        RendererBasic::EnableDepthTest();

        // BEGIN Draw Sprites
        {
            auto view = s_EditorLayer->GetActiveScene()->GetRegistry().view<H2M::TransformComponentLegacy, H2M::SpriteRendererComponentLegacy>();
            for (auto entity : view)
            {
                auto [transform, sprite] = view.get<H2M::TransformComponentLegacy, H2M::SpriteRendererComponentLegacy>(entity);

                H2M::Renderer2D::DrawSprite(transform.GetTransform(), sprite, (int)entity);
                // H2M::Renderer2D::DrawRect(transform.GetTransform(), glm::vec4(8.0f, 6.0f, 4.0f, 1.0f), (int)entity);
            }
        }
        // END Draw Sprites

        // BEGIN Draw Circles
        {
            auto view = s_EditorLayer->GetActiveScene()->GetRegistry().view<H2M::TransformComponentLegacy, H2M::CircleRendererComponentLegacy>();
            for (auto entity : view)
            {
                auto [transform, circle] = view.get<H2M::TransformComponentLegacy, H2M::CircleRendererComponentLegacy>(entity);

                H2M::Renderer2D::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, (int)entity);
            }
        }
        // END Draw Circles

        // BEGIN Draw Lines
        {
            //  H2M::Renderer2D::DrawLine(glm::vec3(0.0f, 0.0f, 8.0f), glm::vec3(0.0f, 0.0f, -16.0f), glm::vec4(0.6f, 0.2f, 0.8f, 1.0f), -1);
            //  H2M::Renderer2D::DrawRect(glm::vec3(0.0f), glm::vec3(5.0f), glm::vec4(0.4f, 0.6f, 0.8f, 1.0f), -1);
            //  H2M::Renderer2D::DrawRect(glm::mat4(1.0f), glm::vec4(4.0f, 8.0f, 4.0f, 1.0f), -1);

            // H2M::Renderer2D::DrawLineWithTriangles(glm::vec3(0.0f), glm::vec3(5.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f), -1);

            //  auto view = s_EditorLayer->GetActiveScene()->GetRegistry().view<H2M::TransformComponentLegacy, H2M::CircleRendererComponentLegacy>();
            //  for (auto entity : view)
            //  {
            //      auto [transform, circle] = view.get<H2M::TransformComponentLegacy, H2M::CircleRendererComponentLegacy>(entity);
            //  
            //      H2M::Renderer2D::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, (int)entity);
            //  }
        }
        // END Draw Lines

    }
    H2M::Renderer2D::EndScene();
    // END Renderer2D

    /**** BEGIN EditorLayerLegacy::OnOverlayRender ****/
    // H2M::Renderer2D::BeginScene(*s_EditorLayer->m_EditorCamera);
    {    
        // NOT WORKING
        if (s_EditorLayer->m_SceneState == EditorLayerLegacy::SceneState::Play)
        {
            H2M::EntityLegacy camera = s_EditorLayer->GetActiveScene()->GetPrimaryCameraEntity();
            // H2M::Renderer2D::BeginScene(camera.GetComponent<H2M::CameraComponentLegacy>().Camera, camera.GetComponent<H2M::TransformComponentLegacy>().GetTransform());
        }
        else
        {
            // H2M::Renderer2D::BeginScene(*s_EditorLayer->m_EditorCamera);
        }

        // NOT WORKING
        // H2M::Camera camera = *s_EditorLayer->GetActiveCamera();
        // H2M::Renderer2D::BeginScene(camera, camera.GetViewMatrix());

        // NOT WORKING
        // H2M::Renderer2D::BeginScene(*s_EditorLayer->GetEditorCamera());

        // NOT WORKING
        // H2M::Renderer2D::BeginScene(s_EditorLayer->GetEditorCamera()->GetViewProjection(), true);

        // WORKING
        glm::mat4 viewProj = s_EditorLayer->GetActiveCamera()->GetViewProjection();
        H2M::Renderer2D::BeginScene(viewProj, true);


        if (s_EditorLayer->m_ShowPhysicsColliders)
        {
            // BEGIN Box Colliders
            {
                auto view = s_EditorLayer->GetActiveScene()->GetAllEntitiesWith<H2M::TransformComponentLegacy, H2M::BoxCollider2DComponentLegacy>();

                for (auto entity : view)
                {
                    auto [tc, bc2d] = view.get<H2M::TransformComponentLegacy, H2M::BoxCollider2DComponentLegacy>(entity);

                    glm::vec3 translation = tc.Translation + glm::vec3(bc2d.Offset, 0.05f);
                    float rotation = tc.Rotation.z;
                    glm::vec3 scale = tc.Scale * glm::vec3(bc2d.Size * 2.0f, 1.0f);

                    glm::mat4 transform = glm::translate(glm::mat4(1.0f), translation);
                    transform = glm::rotate(transform, rotation, glm::vec3(0.0f, 0.0f, 1.0f));
                    transform = glm::scale(transform, scale);

                    H2M::Renderer2D::DrawRect(transform, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), -1);
                    // H2M::Renderer2D::DrawRectWithTriangles(transform, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), -1);
                }
            }
            // END Box Colliders

            // BEGIN Circle Colliders
            {
                auto view = s_EditorLayer->GetActiveScene()->GetAllEntitiesWith<H2M::TransformComponentLegacy, H2M::CircleCollider2DComponentLegacy>();

                for (auto entity : view)
                {
                    auto [tc, cc2d] = view.get<H2M::TransformComponentLegacy, H2M::CircleCollider2DComponentLegacy>(entity);

                    glm::vec3 translation = tc.Translation + glm::vec3(cc2d.Offset, 0.05f);
                    glm::vec3 scale = tc.Scale * glm::vec3(cc2d.Radius * 2.0f);

                    glm::mat4 transform = glm::translate(glm::mat4(1.0f), translation);
                    transform = glm::scale(transform, scale);

                    H2M::Renderer2D::DrawCircle(transform, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), /*thickness=*/0.1f, /*fade=*/0.01f, -1);
                }
            }
            // END Circle Colliders
        }

        H2M::Renderer2D::EndScene();
    }
    /**** BEGIN EditorLayerLegacy::OnOverlayRender ****/

    // s_EditorLayer->OnOverlayRender();

    GetGeoPass()->GetSpecification().TargetFramebuffer->Bind();
}

void EnvMapSceneRendererLegacy::CompositePass()
{
    // H2M::RenderServices::BeginRenderPass(s_Data.CompositePass, false); // should we clear the framebuffer at this stage?

    s_Data.CompositeShader->Bind();

    auto targetFramebuffer = static_cast<H2M::Ref<MoravaFramebuffer>>(s_Data.GeoPass->GetSpecification().TargetFramebuffer);

    targetFramebuffer->GetTextureAttachmentColor()->Bind(EnvMapSharedData::s_SamplerSlots.at("u_Texture"));
    s_Data.CompositeShader->SetInt("u_Texture", EnvMapSharedData::s_SamplerSlots.at("u_Texture"));

    // ERROR: OpenGLMoravaShader::SetFloat() failed [name='u_Exposure', location='-1']
    // s_Data.CompositeShader->SetFloat("u_Exposure", EditorLayerLegacy::GetMainCameraComponent().Camera.GetExposure()); // s_Data.SceneData.SceneCamera.Camera

    s_Data.CompositeShader->SetInt("u_TextureSamples", s_Data.GeoPass->GetSpecification().TargetFramebuffer->GetSpecification().Samples);
    s_Data.CompositeShader->Validate();

    // H2M::RenderServices::SubmitFullscreenQuad(H2M::Ref<H2M::HazelMaterial>());
    // H2M::RenderServices::EndRenderPass();
}

void EnvMapSceneRendererLegacy::BloomBlurPass()
{
}

void EnvMapSceneRendererLegacy::ShadowMapPass()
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
            Ref<Shader> shader = dc.Mesh->IsAnimated() ? s_Data.ShadowMapAnimShader : s_Data.ShadowMapShader;
            shader->SetMat4("u_ViewProjection", shadowMapVP);
            RenderServices::SubmitMeshWithShader(dc.Mesh, dc.Transform, shader);
        }

        RenderServices::EndRenderPass();
    }
    ****/
}

void EnvMapSceneRendererLegacy::SubmitEntityEnvMap(H2M::EntityLegacy entity)
{
    auto mesh = entity.GetComponent<H2M::MeshComponentLegacy>().Mesh;
    if (!mesh) {
        return;
    }

    auto transform = entity.GetComponent<H2M::TransformComponentLegacy>().GetTransform();

    auto name = entity.GetComponent<H2M::TagComponentLegacy>().Tag;
    AddToDrawList(name, mesh, entity, transform);
}

void EnvMapSceneRendererLegacy::FlushDrawList()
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

uint32_t EnvMapSceneRendererLegacy::GetFinalColorBufferRendererID()
{
    auto targetFramebuffer = static_cast<H2M::Ref<MoravaFramebuffer>>(s_Data.CompositePass->GetSpecification().TargetFramebuffer);

    return (uint32_t)targetFramebuffer->GetTextureAttachmentColor()->GetID();
}

H2M::SceneRendererOptionsLegacy& EnvMapSceneRendererLegacy::GetOptions()
{
    return s_Data.Options;
}

H2M::Ref<H2M::TextureCube> EnvMapSceneRendererLegacy::GetRadianceMap()
{
    return s_Data.SceneData.SceneEnvironment.RadianceMap;
}

H2M::Ref<H2M::TextureCube> EnvMapSceneRendererLegacy::GetIrradianceMap()
{
    return s_Data.SceneData.SceneEnvironment.IrradianceMap;
}

H2M::Ref<H2M::Texture2D> EnvMapSceneRendererLegacy::GetBRDFLUT()
{
    return s_Data.BRDFLUT;
}

H2M::Ref<MoravaShader> EnvMapSceneRendererLegacy::GetShaderComposite()
{
    return s_Data.CompositeShader;
}

H2M::Ref<H2M::RenderPass> EnvMapSceneRendererLegacy::GetGeoPass()
{
    return s_Data.GeoPass;
}

H2M::Ref<H2M::RenderPass> EnvMapSceneRendererLegacy::GetCompositePass()
{
    return s_Data.CompositePass;
}

void EnvMapSceneRendererLegacy::CreateDrawCommand(std::string fileNameNoExt, H2M::Ref<H2M::Model> mesh)
{
    // s_Data.DrawList.clear(); // doesn't work for multiple meshes on the scene
    EnvMapSceneRendererData::DrawCommand drawCommand;

    drawCommand.Name = fileNameNoExt;
    drawCommand.MeshPtr = mesh;
    drawCommand.Transform = glm::mat4(1.0f);

    s_Data.DrawList.push_back(drawCommand);
}

H2M::SceneLightLegacy& EnvMapSceneRendererLegacy::GetActiveLight()
{
    return s_Data.SceneData.ActiveLight;
}

void EnvMapSceneRendererLegacy::SetActiveLight(H2M::SceneLightLegacy& light)
{
    s_Data.SceneData.ActiveLight = light;
}

void EnvMapSceneRendererLegacy::AddToDrawList(std::string name, H2M::Ref<H2M::Model> mesh, H2M::EntityLegacy entity, glm::mat4 transform)
{
    s_Data.DrawList.push_back({ name, mesh.Raw(), entity.GetMaterial(), transform });
}

H2M::Ref<H2M::RenderPass> EnvMapSceneRendererLegacy::GetFinalRenderPass()
{
    return s_Data.CompositePass;
}

H2M::Ref<FramebufferTexture> EnvMapSceneRendererLegacy::GetFinalColorBuffer()
{
    auto targetFramebuffer = static_cast<H2M::Ref<MoravaFramebuffer>>(s_Data.CompositePass->GetSpecification().TargetFramebuffer);

    return targetFramebuffer->GetTextureAttachmentColor();
}
