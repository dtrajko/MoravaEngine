/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "Antialiasing.h"
#include "Bindings.h"
#include "Assets/AssetFiles.h"
#include "Renderer.h"
#include "PassHelpers.h"
#include "Core/CpuStats.h"
#include "Core/EnginePaths.h"
#include "Core/FrameLimiter.h"

#include "Scene/Prefab.h"
#include "Lights.h"
#include "Shadows.h"
#include "MaterialLibrary.h"
#include "Profiler.h"
#include "Quality.h"
#include "RenderSettings.h"
#include "Glass.h"
#include "GBuffer.h"
#include "ScenePass.h"
#include "MaterialBuffer.h"
#include "Probes.h"
#include "RayTracing.h"
#include "LightGrid.h"
#include "AutoRenderScale.h"
#include "LongCompute.h"
#include "PathTracer.h"
#include "Reflections.h"
#include "SSAO.h"
#include "FoliageRenderer.h"
#include "GpuSpeedTest.h"
#include "MeshInstancing.h"
#include "Particles.h"
#include "Decals.h"
#include "EyeAdaptation.h"
#include "OcclusionCulling.h"
#include "Trails.h"
#include "DebugDrawPass.h"
#include "OverlayPass.h"
#include "TerrainRenderer.h"
#include "TextureViews.h"
#include "UIRenderer.h"
#include "Upscaler.h"
#include "VolumetricLight.h"
#include "Water.h"
#include "Scene/Scene.h"
#include "Scene/SceneData.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneSerializer.h"
#include "ViewOptions.h"


#include "Animation/AnimationSelfTest.h"
#include "Audio/RoomAcoustics.h"
#include "Assets/ModelCook.h"
#include "Assets/TextureCook.h"
#include "Input/InputBackend.h"
#include "Input/InputSystem.h"
#include "UI/DebugOverlay.h"
#include "UI/SceneUI.h"
#include "UI/UIFont.h"
#include "UI/UILayout.h"

#include "Core/ResourceManager.h"
#include "Platform/RHI/RHITexture.h"

#include "Upload.h"
#include "Renderer/Resources/RenderServices.h"
#include "Renderer/Resources/Renderer2D.h"


#include "Renderer/SkyboxCube.h"

#include "stb_image.h"
#include "RHI/GpuChoice.h"
#include "RHI/GpuFeatures.h"
#include "RHI/GpuHealth.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/component_wise.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <optional>
#include <set>
#include <unordered_map>


bool Renderer::s_MipMapsEnabled = true;
bool Renderer::s_ViewportFBNeedsResize = false;

// The frame (docs/rendering/RHI_Plan.html, R2.3a): one RHI command list a frame, opened when the frame's recording starts
// (GeometryPass, RecordEmptyFrame), executed at its end (CompositePass)
static RHI::CommandListHandle s_FrameList;
// The frame's slot (0 .. frames in flight - 1): the per-frame resources that one frame on the GPU may still read
static uint32_t FrameSlot()
{
	return RHI::GetDevice()->GetFrameIndex();
}
static Ref<Framebuffer> s_Framebuffer;          // to be removed from VulkanRenderer
// The Viewport panel shows this image: s_Framebuffer (linear HDR scene) after exposure, tonemapping and gamma
static Ref<Framebuffer> s_ViewportCompositeFramebuffer;
// Its tone mapping, drawn through the RHI (docs/rendering/RHI_Plan.html, R2.1: the first pass ported): ViewportComposite.glsl
// as RHI shaders, its binding layout and samplers, a pipeline per target format (the composite's, the antialiasing input's),
// its binding set (made again when one of its textures is another one); recorded into the frame's command list
struct ViewportCompositeRHI
{
	static constexpr uint32_t TextureCount = 11; // bindings 0 to 10 (the samplers: Include/Samplers.glslh's)
	RHI::ShaderHandle VertexShader, FragmentShader;
	RHI::VertexInputLayoutHandle VertexInput;
	RHI::BindingLayoutHandle BindingLayout;
	RHI::SamplerHandle LinearClamp, LinearRepeat, NearestClamp;
	std::vector<std::pair<RHI::FramebufferInfo, RHI::GraphicsPipelineHandle>> Pipelines;
	RHI::BindingSetHandle BindingSet;
	std::array<RHI::Texture*, TextureCount> SetTextures = {};
};
static ViewportCompositeRHI s_CompositeRHI;
static void CreateViewportCompositeRHI();
static void CreatePresentRHI();
// The window shows that image too, under the user interface (all of the window in the player): see CompositePass. Drawn
// through the RHI into the back buffer (Present.glsl); its binding set made again when the image is another one
struct PresentRHI
{
	RHI::ShaderHandle VertexShader, FragmentShader;
	RHI::BindingLayoutHandle BindingLayout;
	RHI::SamplerHandle LinearClamp;
	RHI::GraphicsPipelineHandle Pipeline;      // for the back buffer's format
	RHI::BindingSetHandle BindingSet;
	RHI::Texture* SetTexture = nullptr;
};
static PresentRHI s_PresentRHI;
// With antialiasing, the composite draws into the target's image, and the smoothed picture and the UI into the framebuffer above
static Antialiasing s_Antialiasing;
static Antialiasing::Target s_AntialiasingTarget;
static Antialiasing::TemporalFrame s_TemporalFrame; // TAA, this frame's (UpdateFrameUniforms)
// The render scale (docs/rendering/RHI_Plan.html, G2.1): the scene's own size, s_Framebuffer's, at most the view's (UpdateRenderSize),
// and what makes the finished picture as large as the view. The composite's framebuffer, the bloom, the overlay, the selection mask
// and the UI have the view's size
static Upscaler s_Upscaler;
static float s_RenderScale = 0.0f; // the player's (SetRenderScale); 0: the quality tier's
// Automatic: the quality tier's, and less while the GPU can't keep up with this frame rate (SetAutoRenderScale; 0: not lowered)
static AutoRenderScale s_AutoRenderScale;
static int s_AutoRenderScaleFps = 0;

// How the scene is drawn: shadows, ray tracing, reflections, ambient occlusion, bloom (see RenderSettings).
// This frame's copy of the scene owner's settings, as the quality tier draws them (Quality).
static RenderSettings s_RenderSettings;
static QualityTier s_QualityTier = QualityTier::High;
static bool s_GameRunning = false;   // SetGameTime
static float s_GameTimeScale = 1.0f;

// Bloom (Resources/Shaders/BloomPass.glsl), with the settings of SceneHazelEnvMap's "Bloom Settings" panel
static const uint32_t s_MaxBloomLevels = 6; // level i is 1/2^(i+1) of the viewport size (small: 1/2^(i+2), one level less, as wide a glow)
// Its chain, through the RHI (R2.3b): RHI textures the passes draw into and the composite samples
struct BloomRHI
{
	RHI::TextureHandle Down[s_MaxBloomLevels];
	RHI::TextureHandle Up[s_MaxBloomLevels - 1]; // the result is Up[0]
	bool Small = false;      // as made (RenderSettings::SmallBloom)
	uint32_t GetLevelCount() const { return Small ? s_MaxBloomLevels - 1 : s_MaxBloomLevels; }
	RHIPass Pass;
	std::vector<RHI::BindingSetHandle> Sets; // one per pass: prefilter, downsamples, upsamples
	RHI::Texture* SetsScene = nullptr;       // the scene's texture the sets read (made again for another one)
};
static BloomRHI s_Bloom;
static bool s_BloomChainRendered = false; // the composite samples the chain, so it is rendered at least once even when disabled
static Ref<Texture2D> s_BloomDirtTexture;
static std::string s_PendingBloomDirtFilename; // requested from the UI, loaded at the start of the next Draw

static void CreateBloomResources();
static void ResizeBloomResources();
static void RecordBloomPasses();

// Editor grid on the ground plane (Resources/Shaders/Grid.glsl), as in SceneHazelEnvMap
// The debug view, the grid, the selection and its overlays (see ViewOptions): this frame's copy of the scene
// owner's, with a ray-traced debug view turned off when no rays can be traced
static ViewOptions s_ViewOptions;

static Ref<Framebuffer> s_OverlayFramebuffer;
static Ref<Framebuffer> s_SelectionMaskFramebuffer;
static bool s_OverlayImagesEmpty = false; // both cleared, with nothing drawn since (RecordEditorOverlayPasses)
static bool s_DebugDrawingsDrawn = false; // in the overlay, this frame
// The overlay's and the selection mask's pipelines and their passes (R3.4: through the RHI)
static OverlayPass s_OverlayPass;

static void CreateEditorOverlayResources();
// The view-projection the scene is drawn with this frame (with TAA's jitter): the debug drawings test against its depth
static glm::mat4 s_DrawnViewProjection(1.0f);
static void RecordEditorOverlayPasses(RHI::CommandList* commandList);

// An image for the user interface (ImGui::Image): a texture's layer as ImGui's ID, asked for every frame it is shown (0:
// no user interface, the player). The texture is in ShaderResource when the window's pass draws the interface
static uint64_t GetUIImage(RHI::Texture* texture, uint32_t arraySlice = 0, RHI::ImGuiImageChannels channels = RHI::ImGuiImageChannels::RGBA)
{
	RHI::Device* device = RHI::GetDevice();
	RHI::ImGuiRenderer* ui = device ? device->GetImGuiRenderer() : nullptr;
	return ui && texture ? ui->GetTextureId(texture, nullptr, 0, arraySlice, channels) : 0;
}
static uint32_t s_ViewportWidth = 1280;              // to be removed from VulkanRenderer
static uint32_t s_ViewportHeight = 720;              // to be removed from VulkanRenderer
static glm::uvec2 s_RenderSize(1280, 720);           // the scene's: the viewport's times the render scale
// Models submitted for this frame, with their transforms and the material of each mesh
struct SubmittedModel
{
	Ref<::Model> Model;
	glm::mat4 Transform;
	std::vector<Ref<Material>> Materials; // of its meshes at its level of detail (Model::GetDrawMeshes)
	uint32_t FirstDraw = 0; // its first mesh in s_PreviousDrawTransforms (mesh s is at FirstDraw + s)
	bool HiddenInMainView = false; // ModelComponent's: out of the main view's passes (CullMainView), in all others
	// At a level of detail above 0: level 0's materials, from which a coarser level's are found (CoarserLod)
	std::vector<Ref<Material>> BaseMaterials;
	bool CastShadows = true; // ModelComponent's: out of the shadow maps, and no obstacle for the rays towards a light
};
static std::vector<SubmittedModel> s_SubmittedModels;
// The view models (ModelComponent::ViewModel, Shooter E2) while the game camera shows the main view (SetViewModelView): apart
// from s_SubmittedModels, so no other pass sees them (shadows, rays, probes, the water's reflection, render textures); the
// G-buffer prepass and the scene pass draw them last, with the view models' camera (Include/FrameCamera.glslh). Their meshes'
// previous transforms are in s_PreviousDrawTransforms too, among the others'
static std::vector<SubmittedModel> s_SubmittedViewModels;
static bool s_ViewModelViewActive = false;         // SetViewModelView: the game camera shows the main view
static float s_ViewModelFieldOfView = 55.0f;       // degrees, vertical
static float s_DetailZoom = 1.0f;                  // SetDetailZoom: the main view's level of detail distances' scale (E10)
// Models' levels of detail (Model::GetLodCount): level n is drawn from LodDistances[n] times the model's size (its
// GetLodRadius, times its scale) away from the main view's camera, times s_DetailZoom (a scope's zoom brings them nearer). A
// guard (a radius of about 1.2 m) is at LOD1 from about 15 m, at LOD2 from 36 m. Back to a finer level only 10% nearer than
// it was left, so a model at the distance doesn't switch every frame. The lower quality tiers bring the distances nearer
// (RenderSettings::ModelLodScale)
static constexpr float LodDistances[::Model::MaxLods] = { 0.0f, 12.0f, 30.0f, 60.0f };
static constexpr float LodHysteresis = 0.1f;
// A model hidden in the main view (ModelComponent::HiddenInMainView: the first-person player's own body) is seen only in
// its shadow, the water's reflection and the render textures: at this level at least, whatever its distance (its shadow
// is in every cascade, near the camera: the full body's 24 000 triangles cost the shadows more than all the far guards)
static constexpr uint32_t HiddenModelLod = 1;
// In the sun's cascades: at this level at least, as a cascade's texels are that coarse (a guard near the camera is in all
// four: at level 0 its 34 000 triangles were drawn four times over). The nearest cascade keeps the main view's level: the
// shadows a model casts on itself there are seen up close
static constexpr uint32_t CascadeModelLods[ShadowCascadeCount] = { 0, 1, 1, 2 };
// A mesh whose box is smaller than this many texels of a cascade (half its diagonal) isn't drawn in it: its shadow would be
// a faint dot (the far cascade had every chair and lamp inside the buildings). In the two far ones the quality level can ask for
// more (RenderSettings::LeastFarCaster)
static constexpr float LeastCasterTexels = 2.0f;
static Renderer::LodStats s_LodStats;
static constexpr float ViewModelDepthScale = 0.1f; // their depth, of what it would be: in front of everything but what nearly touches the near plane (Include/SSAO.glslh: ViewModelDepthMax)
// For the motion vectors: where every mesh of the submitted models was drawn in the previous frame (GetMeshTransform then),
// one matrix per mesh in the order of s_SubmittedModels. The G-buffer prepass reads them per draw (see GBuffer).
static std::vector<glm::mat4> s_PreviousDrawTransforms;
// Where every mesh is drawn in this frame, in the same order: worked out once, when its model is submitted (the bounds, the
// culling, the instancing, the main view's passes, the glass and the rays read them)
static std::vector<glm::mat4> s_DrawTransforms;
// Frustum culling of the main view (see CullMainView): whether each mesh of the submitted models is drawn, in the order of
// s_PreviousDrawTransforms; the boxes of the culled ones (Show Culled), and the frustum culled against
static std::vector<uint8_t> s_MeshInView;
// Of those in view, the ones drawn instanced (MeshInstancing: InstanceStaticMeshes), in the same order: the
// prepass and the scene pass draw them apart, not one by one
static std::vector<uint8_t> s_MeshInstanced;
static std::vector<MeshInstancing::Copy> s_InstancingCopies; // (reused from frame to frame)
static std::vector<uint32_t> s_InstancedDraws;
static std::vector<glm::mat4> s_CulledBoxes; // the unit cube (0..1) to each culled mesh's box in the world
static std::vector<glm::mat4> s_HiddenBoxes; // the same of those hidden behind others
static Renderer::CullingStats s_CullingStats;
static glm::mat4 s_CullingViewProjection = glm::mat4(1.0f);
static bool s_CullingFrozen = false; // s_CullingViewProjection is kept from an earlier frame (FreezeCulling)


struct VulkanRendererData
{
	Ref<Texture2D> BRDFLut;
	// Per-frame set of the mesh shaders (set 0, Bindings): camera, scene data, environment maps, BRDF LUT,
	// lights, shadows, probes... An RHI binding set, made again when what it holds changed (UpdateFrameSet, every frame
	// before anything is recorded); bound once per frame for all meshes (see GeometryPass)
	Bindings::FrameSet FrameSet;
	Bindings::FrameContents FrameContents; // what it holds this frame (the water's reflection and the texture views start from it)
	Ref<Environment> FrameEnvironment;  // its environment maps (SetSceneEnvironment)
	// std::unordered_map<SceneRenderer*, std::vector<VulkanShader::ShaderMaterialDescriptorSet>> RendererDescriptorSet;

	Ref<VertexBuffer> QuadVertexBuffer;
	Ref<IndexBuffer> QuadIndexBuffer;

	// float Exposure = 0.8f; // to be removed from VulkanRenderer

	struct SceneInfo
	{
		SceneRendererCamera SceneCamera;
		Environment SceneEnvironment;
		float SkyboxLod;
	} SceneData;

	std::pair<Ref<TextureCube>, Ref<TextureCube>> EnvironmentMap;

	/**** BEGIN dtrajko Keep smart references alive ****/
	Ref<TextureCube> envUnfiltered;
	Ref<Texture2D> envEquirect;
	Ref<TextureCube> envFiltered;
	Ref<TextureCube> irradianceMap;
	/**** END dtrajko Keep smart references alive ****/

	RendererCapabilities RenderCaps;

	std::vector<uint32_t> DescriptorPoolAllocationCount;

	// UniformBufferSet -> Shader Hash -> Frame -> WriteDescriptor
	// std::unordered_map<UniformBufferSet*, std::unordered_map<uint64_t, std::vector<std::vector<VkWriteDescriptorSet>>>> UniformBufferWriteDescriptorCache;
	// std::unordered_map<StorageBufferSet*, std::unordered_map<uint64_t, std::vector<std::vector<VkWriteDescriptorSet>>>> StorageBufferWriteDescriptorCache;

	// Default samplers

	int32_t SelectedDrawCall = -1;
	int32_t DrawCallCount = 0;

	// Ref<HazelShaderLibrary> m_ShaderLibrary;

	// dtrajko vulkan skybox
	Ref<::SkyboxCube> SkyboxCube;
	RHI::BindingSetHandle SkyboxSet;          // the main view's skybox set (made again when its cube is new)
	RHI::Texture* SkyboxSetCube = nullptr;


	SceneRendererOptionsLegacy Options;
	/**** END temporary properties from VulkanTestLayer, while moving logic from VulkanTestLayer to VulkanRenderer ****/
};

static VulkanRendererData s_Data;

// The compute passes of CreateEnvironmentMap, through the RHI: made on the first call and reused by every later load (the
// output cubes are reused too). Their shaders bind a mip of the cube they write (all six faces) at 0, the texture they
// read at 1, and the shared linear sampler
struct ComputeResources
{
	RHI::BindingLayoutHandle Layout;
	RHI::ComputePipelineHandle EquirectPipeline;
	RHI::ComputePipelineHandle MipFilterPipeline;  // a dispatch per mip of envFiltered, its roughness in the draw constants
	RHI::ComputePipelineHandle IrradiancePipeline;
	std::vector<RHI::BindingSetHandle> Sets;       // the last load's (freed after the frames in flight when replaced)
	std::vector<RHI::TextureHandle> TrackedCubes;  // whose state is known to the RHI (permanent ShaderResource)
};
static ComputeResources s_EnvMapCompute;

// The skybox descriptor set is allocated once; it is (re)written only when the environment map changes,
// never while frames that use it may still be in flight
static ScenePass::SkyboxConstants GetSkyboxConstants();

// The environment map loaded (shown in the Environment panel), and whether its sun was taken out of it (see ExtractSun).
// The scene's environment entity says which map it wants: another one is loaded at the start of the next Draw.
static std::string s_EnvMapFilename;
static bool s_EnvMapSunExtracted = true;
static std::string s_FailedEnvMapFilename; // a map that could not be loaded is not tried again every frame
// A real sun is taken out of a loaded environment map and moved to the directional sun (see ExtractSun)
static bool s_ExtractSunFromEnvironment = true;
static ExtractedSun s_ExtractedSun;   // of the current environment map
// The environment's Intensity (EnvironmentComponent), wanted and loaded with the map; the last load changed only it (the
// map's sun is the one it was: the editor doesn't turn the sun to it again)
static float s_EnvMapIntensity = 1.0f;
static float s_EnvMapLoadedIntensity = 1.0f;
static bool s_EnvMapIntensityOnlyLoad = false;
// Low has smaller textures (SetReducedTextures): the cube map of the environment that reflections read has half the size. The sky is
// drawn from the other cube, which keeps its own
static bool s_ReducedTextures = false;
static uint32_t s_EnvMapReflectionSize = 0; // of the last load
static uint32_t GetReflectionCubeSize() { return s_ReducedTextures ? 512 : 1024; }
// The environment made at the start stands in until a scene says which one it has: its reflections in this size take no time (in
// the full size 3.6 s on a phone, for a sky the first scene replaced at once)
static constexpr uint32_t StandInReflectionSize = 64;
static bool s_EnvMapIsStandIn = false;
// The environment's Sun Glow (EnvironmentComponent): the extracted sun on the skybox only (GetSkyboxConstants)
static float s_EnvMapSunGlow = 1.0f;
static float s_EnvMapSunDiscSize = 0.3f;       // degrees
static float s_EnvMapSunDiscBrightness = 1.0f;

// Exposure applied in the composite pass: user exposure * auto exposure (from the loaded environment map)
static float s_Exposure = 1.0f;
static float s_TonemapHuePreservation = 0.5f; // 0: ACES per channel (bright colors turn white), 1: hue-preserving (ViewportComposite.glsl)
static bool s_AutoExposureEnabled = true;
static float s_EnvMapAutoExposure = 1.0f;
// The change of the exposure that follows the picture (the environment's Eye Adaptation)
static EyeAdaptation s_EyeAdaptation;
static EyeAdaptation::Settings s_EyeAdaptationSettings;
// The lamps' beams in the air (the environment's Volumetric Light)
static VolumetricLight s_VolumetricLight;
static VolumetricLight::Settings s_VolumetricLightSettings;
// What is hidden behind others in the main view (CullHiddenMeshes)
static OcclusionCulling s_OcclusionCulling;

/****
 * HDR environment maps differ in absolute brightness by several stops, so one fixed exposure can't suit them all.
 * Returns the exposure that maps the log-average luminance of the equirectangular map to middle grey (0.18),
 * weighted by the solid angle of each row (rows shrink towards the poles). Samples at most ~256x128 pixels.
 ****/
static float ComputeAutoExposure(Ref<Texture2D> equirect, const float* edited = nullptr)
{
	ByteBuffer pixels = equirect->GetWriteableBuffer();
	uint32_t width = equirect->GetWidth(), height = equirect->GetHeight();
	if (!pixels.Data || width == 0 || height == 0 || equirect->GetFormat() != ImageFormat::RGBA32F ||
		pixels.Size < (uint64_t)width * height * 4 * sizeof(float))
	{
		return 1.0f;
	}

	// (edited: the pixels as they are being edited, the texture's own not yet replaced)
	const float* rgba = edited ? edited : (const float*)pixels.Data;
	uint32_t stepX = glm::max(1u, width / 256), stepY = glm::max(1u, height / 128);
	double sumLogLuminance = 0.0, sumWeight = 0.0;
	for (uint32_t y = 0; y < height; y += stepY)
	{
		const double weight = glm::sin(glm::pi<double>() * (y + 0.5) / height);
		for (uint32_t x = 0; x < width; x += stepX)
		{
			const float* p = &rgba[((size_t)y * width + x) * 4];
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

// Loads an .hdr file as the scene environment (called at the start of a frame, see Draw)
static void LoadEnvironmentMap(const std::string& filepath)
{
	const bool isHdr = AssetFiles::IsPackMounted() ? GetAssetTypeOfFile(filepath) == AssetType::EnvironmentMap : stbi_is_hdr(filepath.c_str()) != 0;
	if (!AssetFiles::Exists(filepath) || !isHdr)
	{
		Log::GetLogger()->error("Environment map '{0}' was not loaded: the file does not exist or is not an HDR image. Keeping the current one.", filepath);
		s_FailedEnvMapFilename = filepath;
		return;
	}
	s_FailedEnvMapFilename.clear();
	s_EnvMapIntensityOnlyLoad = filepath == s_EnvMapFilename && s_ExtractSunFromEnvironment == s_EnvMapSunExtracted;

	// (The environment cubes are rewritten in place, on a command list after the frames in flight that sample them: the GPU
	// keeps the order)
	s_Data.EnvironmentMap = RenderServices::CreateEnvironmentMap(filepath);
	RenderServices::SetSceneEnvironment(Ref<Environment>::Create(s_Data.EnvironmentMap.first, s_Data.EnvironmentMap.second), Ref<Image2D>());
	s_EnvMapFilename = filepath;
}

// The scene's lights (the Lights uniform buffer of the PBR shaders) and the environment map rotation
static LightEnvironment s_Lights;
// Cascaded shadow maps of the sun (see Shadows.h)
static ShadowMap s_ShadowMap;
// The shadow passes' pipelines, through the RHI (made once, CreateShadowPipelines): a pipeline per depth bias asked for
static ShadowPipeline s_ShadowPipeline;     // ShadowDepth.glsl (static models)
static ShadowPipeline s_ShadowPipelineAnim; // ShadowDepth_Anim.glsl (skinned models)
// Meshes with a cutout material (ShadowDepth_Cutout*.glsl): the holes let the light through. With the frame and material
// sets, as the scene pass binds them
static ShadowPipeline s_ShadowPipelineCutout;
static ShadowPipeline s_ShadowPipelineAnimCutout;
// The foliage's copies (ShadowDepth_Instanced.glsl, ShadowDepth_Cutout_Instanced.glsl): their transforms from the instance buffer
static ShadowPipeline s_ShadowPipelineInstanced;
static ShadowPipeline s_ShadowPipelineInstancedCutout;
// Shadow maps of the spot and point lights (see Shadows.h): a layer per shadowed spot light, a cube per
// shadowed point light (only when the GPU supports cube map arrays)
static ShadowMap s_SpotShadowMaps;
static ShadowMap s_PointShadowMaps;
// Tinted glass beside those maps, and beside the probes' map of the sun (see GlassShadowMap)
static GlassShadowMap s_ShadowGlass;
static GlassShadowMap s_SpotGlass;
static GlassShadowMap s_PointGlass;
static GlassShadowMap s_ProbeSunGlass;
static ShadowPipeline s_GlassTransmittancePipeline; // ShadowTransmittance.glsl, with the frame and material sets
static bool s_FrameHasTintedGlass = false; // a submitted model has tinted glass this frame (ComputeShadowCasterBounds)
static bool s_TintedGlassSeen = false;     // since then the maps are full size: they cost memory only in the scenes that use them

// World bounds of each submitted model (same order as s_SubmittedModels), for the shadow passes: the cascades are fitted around all
// of them, and a spot or point light draws only the models within its range. Computed once per frame.
static std::vector<std::pair<glm::vec3, glm::vec3>> s_ShadowCasterBounds;
// Their union, this frame (min > max: no models)
static glm::vec3 s_ShadowCasterBoundsMin = glm::vec3(1.0f);
static glm::vec3 s_ShadowCasterBoundsMax = glm::vec3(-1.0f);
// The spot / point shadow map viewer of the Lights panel: requested while the panel shows it, recorded with the next frame
static ShadowMapViewer s_ShadowMapViewer;
struct ShadowMapViewerRequest
{
	bool Active = false;
	bool Cube = false;      // a point light's cube (or a spot light's map)
	uint32_t BaseLayer = 0;
	float Near = 0.0f;
	float Far = 1.0f;
};
static ShadowMapViewerRequest s_ShadowMapViewerRequest;

// This frame's shadow slots of the spot and point lights: which light (index into s_Lights.SpotLights / PointLights) has
// which layer of s_SpotShadowMaps / which cube of s_PointShadowMaps, and their matrices. Any number of lights may have Cast
// Shadows on: of those that shine (enabled, intensity above 0), the ones nearest the camera get the slots (see
// PickShadowedLights).
struct LocalShadowSlots
{
	uint32_t SpotCount = 0;
	uint32_t PointCount = 0;
	std::array<int, MaxShadowedSpotLights> SpotLight = {};
	std::array<int, MaxShadowedPointLights> PointLight = {};
	std::array<glm::mat4, MaxShadowedSpotLights> SpotViewProjection = {};
	std::array<std::array<glm::mat4, 6>, MaxShadowedPointLights> PointFaceViewProjection = {};
	uint32_t SpotsSeen = 0, PointsSeen = 0; // of the lights that cast shadows, those whose light can be seen this frame
	uint32_t ModelsDrawn = 0; // over all local light passes, this frame
};
static LocalShadowSlots s_LocalShadowSlots;

static void GetFrustumPlanes(const glm::mat4& viewProjection, glm::vec4 planes[6]); // (below)
static bool IsBoxOutsideFrustum(const glm::vec4 planes[6], const glm::vec3& center, const glm::vec3& half);

// The box around what a light can reach
static void GetLightBounds(const SpotLight& light, glm::vec3& boundsMin, glm::vec3& boundsMax)
{
	GetSpotLightBounds(light.Position, light.GetDirection(), light.OuterAngle, light.Range, boundsMin, boundsMax);
}

static void GetLightBounds(const PointLight& light, glm::vec3& boundsMin, glm::vec3& boundsMax)
{
	boundsMin = light.Position + (light.Bounded ? glm::max(light.BoundsMin, glm::vec3(-light.Range)) : glm::vec3(-light.Range));
	boundsMax = light.Position + (light.Bounded ? glm::min(light.BoundsMax, glm::vec3(light.Range)) : glm::vec3(light.Range));
}

// Which of the lights get the most shadow slots. First those whose light can be seen: the box around what it reaches is in
// view and, as far as the occlusion culling knows (last frame's), not hidden behind walls. The nearest of them first: how
// far the camera is from that box (0 inside it), and a little by how far the light itself is, so of several that reach the
// camera the nearest light wins. Then the others, for what sees them besides the camera (the water's reflection, the
// probes), while fewer than maxUnseen slots are taken. A light that had a slot last frame counts as a third nearer, so two
// lights about as near don't take it in turns (a shadow that comes and goes each frame). Returns the lights' indices, at
// most maxSlots; seen: how many of the lights that cast shadows can be seen.
template<typename Light>
static std::vector<int> PickShadowedLights(const std::vector<Light>& lights, const glm::vec3& camera, const glm::vec4 planes[6],
	const int* previous, uint32_t previousCount, uint32_t maxSlots, uint32_t maxUnseen, uint32_t& seen)
{
	struct Candidate { float Score; int Index; };
	constexpr float unseen = 1.0e6f; // added to the score: after every light seen
	std::vector<Candidate> candidates;
	seen = 0;
	for (int i = 0; i < (int)lights.size(); i++)
	{
		const Light& light = lights[i];
		if (!light.Enabled || !light.CastShadows || light.Intensity <= 0.0f)
		{
			continue;
		}
		glm::vec3 boundsMin, boundsMax;
		GetLightBounds(light, boundsMin, boundsMax);
		float score = glm::length(glm::clamp(camera, boundsMin, boundsMax) - camera) + 0.1f * glm::length(light.Position - camera);
		if (std::find(previous, previous + previousCount, i) != previous + previousCount)
		{
			score *= 0.67f;
		}
		if (IsBoxOutsideFrustum(planes, (boundsMin + boundsMax) * 0.5f, (boundsMax - boundsMin) * 0.5f) ||
			s_OcclusionCulling.IsHidden(glm::mat4(1.0f), AABB(boundsMin, boundsMax)))
		{
			score += unseen;
		}
		else
		{
			seen++;
		}
		candidates.push_back({ score, i });
	}
	maxSlots = std::min(maxSlots, std::max(seen, maxUnseen));
	const size_t count = std::min<size_t>(candidates.size(), maxSlots);
	std::partial_sort(candidates.begin(), candidates.begin() + count, candidates.end(),
		[](const Candidate& a, const Candidate& b) { return a.Score < b.Score || (a.Score == b.Score && a.Index < b.Index); });
	std::vector<int> picked;
	for (size_t i = 0; i < count; i++)
	{
		picked.push_back(candidates[i].Index);
	}
	return picked;
}

static void AssignLocalShadowSlots(const glm::vec3& camera, const glm::mat4& viewProjection)
{
	LocalShadowSlots& slots = s_LocalShadowSlots;
	glm::vec4 planes[6];
	GetFrustumPlanes(viewProjection, planes);
	// (the quality tier's number of them; of the spot lights' slots half at most for the ones that aren't seen: each costs a pass)
	const uint32_t maxSpots = std::min(s_RenderSettings.ShadowedSpotLights, s_SpotShadowMaps.GetLayerCount());
	const uint32_t maxPoints = std::min(s_RenderSettings.ShadowedPointLights, MaxShadowedPointLights);
	slots.SpotsSeen = slots.PointsSeen = 0;
	const std::vector<int> spots = s_SpotShadowMaps.IsValid() ? PickShadowedLights(s_Lights.SpotLights, camera, planes,
		slots.SpotLight.data(), slots.SpotCount, maxSpots, maxSpots / 2, slots.SpotsSeen) : std::vector<int>();
	const std::vector<int> points = s_PointShadowMaps.IsValid() ? PickShadowedLights(s_Lights.PointLights, camera, planes,
		slots.PointLight.data(), slots.PointCount, maxPoints, maxPoints, slots.PointsSeen) : std::vector<int>();
	slots.SpotCount = 0;
	for (int i : spots)
	{
		const SpotLight& light = s_Lights.SpotLights[i];
		slots.SpotViewProjection[slots.SpotCount] = ComputeSpotShadowViewProjection(light.Position, light.GetDirection(), light.OuterAngle, light.Range);
		slots.SpotLight[slots.SpotCount++] = i;
	}
	slots.PointCount = 0;
	for (int i : points)
	{
		const PointLight& light = s_Lights.PointLights[i];
		slots.PointFaceViewProjection[slots.PointCount] = ComputePointShadowFaceViewProjections(light.Position, light.Range);
		slots.PointLight[slots.PointCount++] = i;
	}
}

// Each light's shadow slot (same order as s_Lights.PointLights / SpotLights), -1 without one: for packing the Lights buffer
static void GetShadowSlotsPerLight(std::vector<int>& pointSlots, std::vector<int>& spotSlots)
{
	pointSlots.assign(s_Lights.PointLights.size(), -1);
	spotSlots.assign(s_Lights.SpotLights.size(), -1);
	for (uint32_t slot = 0; slot < s_LocalShadowSlots.PointCount; slot++)
	{
		pointSlots[s_LocalShadowSlots.PointLight[slot]] = (int)slot;
	}
	for (uint32_t slot = 0; slot < s_LocalShadowSlots.SpotCount; slot++)
	{
		spotSlots[s_LocalShadowSlots.SpotLight[slot]] = (int)slot;
	}
}

static std::array<ShadowCascade, ShadowCascadeCount> s_ShadowCascades; // this frame's, see RecordShadowPasses
static bool s_ShadowsRendered = false; // the shadow map holds this frame's cascades
static void CreateGlassShadowMaps();
static float s_EnvMapRotation = 0.0f; // degrees, applied to the PBR environment lookups (as in SceneHazelEnvMap)
static uint32_t s_EnvironmentVersion = 0; // changes whenever the environment's cube maps get new contents (CreateEnvironmentMap)

// The scene (Scene, see Components.h): the renderer reads it every frame. Terms: a model is a
// loaded model file (an Model), an entity with a ModelComponent; a mesh is one part of it (an MeshPart), a
// child entity of the model with a MeshPartComponent. Every model entity has its own Model, so editing its parts
// changes only that model.
static Scene* s_Scene = nullptr; // the scene drawn, its owner's (see SetScene)
static const RenderSettings* s_OwnerRenderSettings = nullptr; // copied into s_RenderSettings at the start of Draw
static const ViewOptions* s_OwnerViewOptions = nullptr;       // copied into s_ViewOptions at the start of Draw
static std::function<void(RHI::CommandList*)> s_RecordUserInterface; // the editor's windows (see SetUserInterface)
static SceneData::FrameEntities s_FrameEntities; // the scene's models and lights, collected once a frame (ExtractLights)
static SceneData::LightEntities s_LightEntities; // the entities of s_Lights' lights (see ExtractLights)
static size_t s_FlashLightCount = 0; // the last of s_Lights.PointLights: a running game's flash lights (not the scene's)

template<typename T>
static bool Contains(const std::vector<T>& values, const T& value)
{
	return std::find(values.begin(), values.end(), value) != values.end();
}

// The environment is an entity with an EnvironmentComponent (one per scene). Every frame ExtractEnvironment reads it into
// the renderer's environment settings (s_EnvMapRotation, s_Exposure...), and UpdateEnvironmentMap loads the map it names
// when that isn't the map loaded. The Environment panel edits the component.
static EntityID s_EnvironmentEntity = NoEntity;
// The distance haze as the shaders take it (SceneDataGPU::HazeParams): zero without one
static glm::vec4 s_HazeParams = glm::vec4(0.0f);

static void ExtractEnvironment()
{
	s_EnvironmentEntity = s_Scene->FindFirst<EnvironmentComponent>();
	const EnvironmentComponent* environment = s_Scene->TryGet<EnvironmentComponent>(s_EnvironmentEntity);
	s_HazeParams = glm::vec4(0.0f);
	s_EyeAdaptationSettings = environment ? environment->EyeAdaptation : EyeAdaptation::Settings();
	s_VolumetricLightSettings = environment ? environment->VolumetricLight : VolumetricLight::Settings();
	if (!environment)
	{
		return;
	}
	if (environment->Haze.Enabled && environment->Haze.Density > 0.0f)
	{
		const EnvironmentComponent::HazeSettings& haze = environment->Haze;
		s_HazeParams = glm::vec4(haze.Density, std::max(haze.StartDistance, 0.0f), std::max(haze.HeightFalloff, 0.0f), haze.BaseHeight);
	}
	s_EnvMapRotation = environment->Rotation;
	s_Exposure = environment->Exposure;
	s_AutoExposureEnabled = environment->AutoExposure;
	s_TonemapHuePreservation = environment->HuePreservation;
	s_ExtractSunFromEnvironment = environment->ExtractSun;
	s_EnvMapIntensity = std::max(environment->Intensity, 0.0f);
	s_EnvMapSunGlow = glm::clamp(environment->SunGlow, 0.0f, 1.0f);
	s_EnvMapSunDiscSize = glm::clamp(environment->SunDiscSize, 0.01f, 9.0f);
	s_EnvMapSunDiscBrightness = std::max(environment->SunDiscBrightness, 0.0f);
	s_Data.SceneData.SkyboxLod = environment->SkyboxLod;
}

// The scene's environment map: loaded when the environment entity names another map, or the same one with or without its
// sun (Extract Sun). Called at the start of Draw, before any command buffer of the frame is recorded.
static void UpdateEnvironmentMap()
{
	if (s_EnvMapIsStandIn)
	{
		s_EnvMapIsStandIn = false;
		const EnvironmentComponent* own = s_Scene->TryGet<EnvironmentComponent>(s_EnvironmentEntity);
		if (!own || own->FilePath.empty())
		{
			LoadEnvironmentMap(std::string(s_EnvMapFilename)); // the scene has none: the default one, in its full size
		}
	}
	if (!s_EnvMapFilename.empty() && s_EnvMapReflectionSize != GetReflectionCubeSize())
	{
		s_EnvMapFilename.clear(); // the reflections' cube in the other size (SetReducedTextures)
	}
	const EnvironmentComponent* environment = s_Scene->TryGet<EnvironmentComponent>(s_EnvironmentEntity);
	if (!environment || environment->FilePath.empty() || environment->FilePath == s_FailedEnvMapFilename)
	{
		return;
	}
	if (environment->FilePath != s_EnvMapFilename || environment->ExtractSun != s_EnvMapSunExtracted ||
		std::max(environment->Intensity, 0.0f) != s_EnvMapLoadedIntensity)
	{
		LoadEnvironmentMap(environment->FilePath);
	}
}

// The parts' transforms (the scene's) into the model's meshes, which the drawing reads. Only a transform edited since it
// was last applied is written: an imported mesh transform the Euler decomposition can't reproduce exactly (a mirrored
// part, a shear) stays as it was loaded until the part is moved.
static void ApplyPartTransforms()
{
	// (The components one after the other, as they lie in memory: no search per part; most didn't move)
	s_Scene->Each<MeshPartComponent, TransformComponent, HierarchyComponent>(
		[](EntityID, MeshPartComponent& part, const TransformComponent& transform, const HierarchyComponent& hierarchy)
	{
		if (transform.Translation == part.AppliedTransform.Translation && transform.Rotation == part.AppliedTransform.Rotation &&
			transform.Scale == part.AppliedTransform.Scale)
		{
			return;
		}
		Ref<::Model> model = SceneData::GetModel(*s_Scene, hierarchy.Parent);
		if (model && part.MeshIndex < model->GetMeshes().size())
		{
			model->GetMeshes()[part.MeshIndex]->Transform = transform.GetMatrix();
			part.AppliedTransform = transform;
		}
	});
}

// The scene's lights into s_Lights, the lights the renderer draws with this frame (shadow slots, the Lights buffer), in
// the order of the hierarchy, with the entity of each light in s_LightEntities
static void ExtractLights()
{
	SceneData::CollectFrameEntities(*s_Scene, s_FrameEntities); // (a walk through the whole scene: once a frame)
	s_LightEntities = SceneData::ReadLights(*s_Scene, s_FrameEntities, s_Lights);

	// A running game's flash lights (Lights.Flash, Shooter E8), after the scene's: they take the point lights' places the
	// scene leaves (LightsGPU::MaxPointLights in all), without shadows. Not entities: s_LightEntities ends before them
	s_FlashLightCount = s_Scene->GetEffects().Flashes.size();
	for (const FlashLight& flash : s_Scene->GetEffects().Flashes)
	{
		PointLight light;
		light.Name = "Flash";
		light.Color = flash.Color;
		light.Intensity = flash.CurrentIntensity();
		light.Position = flash.Position;
		light.Range = flash.Range;
		light.Enabled = light.Intensity > 0.0f;
		s_Lights.PointLights.push_back(light);
	}
}

// The selection as the view draws it (ViewOptions::Selection)
static bool IsInViewSelection(EntityID entity)
{
	return entity != NoEntity && Contains(s_ViewOptions.Selection, entity);
}

// The meshes of a model the overlays show as selected: { -1 } when the model itself is selected, else the mesh indices of
// its selected parts (empty: nothing of it is selected)
static std::vector<int> GetViewSelectedMeshes(EntityID model)
{
	if (s_ViewOptions.Selection.empty())
	{
		return {}; // the player's view, or nothing selected: no walk through every model's parts each frame
	}
	if (IsInViewSelection(model))
	{
		return { -1 };
	}
	std::vector<int> meshes;
	for (EntityID child : s_Scene->GetChildren(model))
	{
		const MeshPartComponent* part = s_Scene->TryGet<MeshPartComponent>(child);
		if (part && IsInViewSelection(child))
		{
			meshes.push_back((int)part->MeshIndex);
		}
	}
	return meshes;
}

// The light the Shadows Only view shows: the view's primary selected entity, when it is a light of s_Lights (its kind and
// index; None: it isn't a light)
static SceneData::LightKind GetShadowsOnlyLight(int& index)
{
	return s_LightEntities.Find(s_ViewOptions.PrimarySelection, index);
}

// The water plane (Water panel, see Water.h)
static WaterSettings s_WaterSettings; // this frame's, from the water entity (see ExtractWater)
static Water s_Water;

// Glass (see Glass): the meshes whose material is glass, drawn after the opaque meshes and the water. The
// scene pass collects them (CollectGlassDraws) and draws them sorted back to front (RecordGlass): each glass mesh
// shows what was drawn before it, so a farther one is drawn first. Static meshes only: a skinned mesh with a glass
// material is drawn with its material as opaque.
static Glass s_Glass;
// The cameras that draw into a render texture (7.5, see TextureViews): a view of their own each, drawn before
// the main view, and copied into their textures
static TextureViews s_TextureViews;
// The game UI (7.2): laid out from the scene's canvases every frame (UILayout), drawn over the viewport composite
static UIRenderer s_UI;
static bool s_PictureInWindow = false; // this frame's picture was drawn straight into the window (DrawsIntoWindow)
static UIDrawList s_UIDrawList;
// The debug overlay (7.4): its owner's choice and the running game's numbers (SetDebugOverlay), added to the UI's list
static bool s_DebugOverlayShown = false;
static bool s_DebugOverlayHasGame = false;
static DebugOverlayGame s_DebugOverlayGame;
static float s_DebugOverlayScale = 1.0f;
static std::string s_DebugOverlaySceneName;
static std::string s_DebugOverlayProjectName;
// The G-buffer (see GBuffer): normals, roughness, motion and the scene's depth, written by a prepass before the
// scene pass (Phase A of docs/rendering/SSAO_GI_RayTracing_Guide.html). The scene pass loads that depth and draws the
// opaque meshes with depth EQUAL (s_ScenePass), so their PBR shader runs once per pixel.
static GBuffer s_GBuffer;
// The scene pass (R3.3b): the main view's skybox, opaque meshes, trails, probe balls, water, glass and grid, through the RHI
static ScenePass s_ScenePass;

// Screen-space ambient occlusion (Phase F of the guide): compute passes between the G-buffer prepass and the scene pass
// fill the AO image, u_AOImage in the mesh shaders' set 0 (binding 15). Settings: the Environment panel, saved with the scene.
static SSAO s_SSAO;

// The Material Library's materials as plain values in one GPU buffer (see MaterialBuffer): u_Materials in set 0,
// for shaders that light a point without its material's descriptor set
static MaterialBuffer s_MaterialBuffer;

// The scene as rays see it (Phase G of the guide, see RayTracing): acceleration structures over the meshes
// and the set a compute shader traces rays with. On a GPU without ray tracing it does nothing. Built in the frames that
// trace rays: so far the ray-traced debug views.
static RayTracing s_RayTracing;
// Rays can be traced this frame: the GPU can, and the switch is on. What every ray-traced effect asks before it runs.
static bool IsRayTracingActive()
{
	return s_RenderSettings.RayTracing && RayTracing::IsSupported();
}

// Reflections (Phases H.3 and H.5 of the guide, see Reflections): compute passes between the G-buffer prepass and the
// scene pass fill the reflection image, u_ReflectionImage in the mesh shaders' set 0 (binding 16), by rays against the
// scene or, without ray tracing, across the last frame's picture. Settings: the Environment panel, saved with the scene.
static Reflections s_Reflections;
// The scene framebuffer still holds the last frame's lit scene, for the reflections in screen space: not after a resize,
// for a new scene, or while a debug view was drawn in its place
static bool s_HasLastSceneColor = false;
// Reflections are traced this frame (against the scene)
static bool ReflectionsTraceRays()
{
	return IsRayTracingActive() && s_RenderSettings.Reflections.Enabled;
}

// The path tracer (Phase H.4 of the guide, see PathTracer): the Debug View's Path Traced view, the scene by
// rays alone as a reference for everything above. It runs only while that view is shown.
static PathTracer s_PathTracer;
// The light grid (clustered lighting, see LightGrid): the main view's lights per cell of its frustum, built
// each frame before the scene pass
static LightGrid s_LightGrid;
// A number that changes whenever the scene does (OnUpdate: the models, their poses, the materials, the lights, the
// environment): the path tracer starts its image over then
static uint64_t s_PathTracerSceneVersion = 0;

// The probe volume on the GPU (see Probes): its atlases and ProbeVolume block are in set 0 (bindings 11 to 14),
// read by IndirectDiffuse in Include/ShadeSurface.glslh
static Probes s_Probes;
// The sun's shadow map of the whole probe volume, for the probes' capture (see RecordProbeUpdate): one orthographic map
// around the volume, drawn in the frames that update probes. The sun's cascades (s_ShadowMap) follow the camera, so they
// can't tell whether the sun reaches what a probe behind the camera sees.
static ShadowMap s_ProbeSunShadowMap;
static constexpr uint32_t ProbeSunShadowResolution = 2048;
// The sun's shadow map of the probe volume kept for some updates (RenderSettings::ShadowsInTurn): the whole scene drawn into a map of 2048 x 2048
// costs a phone more than the probe it is for. What moved since then lights the probes a moment later
struct KeptProbeSunMap
{
	uint32_t UpdatesLeft = 0; // it is good for
	glm::vec3 Sun = glm::vec3(0.0f), Center = glm::vec3(0.0f), Size = glm::vec3(0.0f);
	glm::mat4 ViewProjection = glm::mat4(1.0f);
};
static KeptProbeSunMap s_KeptProbeSunMap;
static constexpr uint32_t ProbeSunMapUpdates = 8;

// A hash over bytes, continued from hash: for the numbers that tell whether something changed (the probes' scene version).
// 8 bytes a step: each frame every mesh's matrix, every bone and every material goes through it. The shift brings a word's
// high bits down (a multiplication only moves bits up), or two changed signs in high halves would cancel each other out
static constexpr uint64_t HashStart = 14695981039346656037ull;
static uint64_t HashBytes(uint64_t hash, const void* data, size_t size)
{
	const unsigned char* bytes = static_cast<const unsigned char*>(data);
	const auto step = [&hash](uint64_t word)
	{
		hash = (hash ^ word) * 0x9E3779B97F4A7C15ull;
		hash ^= hash >> 32;
	};
	uint64_t word = 0;
	for (; size >= sizeof(word); size -= sizeof(word), bytes += sizeof(word))
	{
		std::memcpy(&word, bytes, sizeof(word));
		step(word);
	}
	if (size > 0)
	{
		word = 0;
		std::memcpy(&word, bytes, size);
		step(word);
	}
	return hash;
}
// The lights as packed for the shaders in the last frame (UpdateFrameUniforms), and whether the sun casts shadows
static uint64_t s_LightsVersion = 0;

// The per-frame set's constant buffers (set 0, Include/FrameSet.glslh), the renderer's own: written once a frame through the
// frame's command list (buffers the CPU writes: their new contents land when no frame in flight reads them any more, before
// this frame is submitted). Shadows: ShadowsUBSize bytes (WriteShadowUniforms)
struct FrameConstantBuffers
{
	RHI::BufferHandle Camera, SceneData, Lights, Shadows, ProbeVolume;
	RHI::BufferHandle ViewCamera; // the skybox's and the editor grid's Camera block (in their own set 0)
};
// The skybox's and the grid's Camera block: the view-projection and its inverse
struct ViewCameraUB
{
	glm::mat4 ViewProjection;
	glm::mat4 InverseViewProjection;
};
static FrameConstantBuffers s_FrameConstants;

static RHI::BufferHandle CreateFrameConstantBuffer(size_t size, const char* name)
{
	RHI::BufferDesc desc;
	desc.ByteSize = size;
	desc.IsConstantBuffer = true;
	desc.CpuAccess = RHI::CpuAccess::Write;
	desc.DebugName = name;
	RHI::BufferHandle buffer = RHI::GetDevice()->CreateBuffer(desc);
	// (Zero until the first frame writes it: no frame reads it yet)
	if (void* mapped = buffer ? RHI::GetDevice()->MapBuffer(buffer.Get(), RHI::CpuAccess::Write) : nullptr)
	{
		memset(mapped, 0, size);
	}
	return buffer;
}

static void CreateFrameConstantBuffers()
{
	s_FrameConstants.Camera = CreateFrameConstantBuffer(sizeof(Bindings::CameraBlock), "Frame camera");
	s_FrameConstants.SceneData = CreateFrameConstantBuffer(sizeof(SceneDataGPU), "Frame scene data");
	s_FrameConstants.Lights = CreateFrameConstantBuffer(sizeof(LightsGPU::LightsUB), "Frame lights");
	s_FrameConstants.Shadows = CreateFrameConstantBuffer(ShadowsUBSize, "Frame shadows");
	s_FrameConstants.ProbeVolume = CreateFrameConstantBuffer(sizeof(Probes::ProbeVolumeUB), "Frame probe volume");
	s_FrameConstants.ViewCamera = CreateFrameConstantBuffer(sizeof(ViewCameraUB), "Skybox and grid camera");
}

static void WriteFrameConstants(const RHI::BufferHandle& buffer, const void* data, size_t size)
{
	if (buffer)
	{
		s_FrameList->WriteBuffer(buffer.Get(), data, size);
	}
}

// The per-frame set (set 0) of what the renderer holds now: made again when any of it changed since the last frame (a
// resize, new probe atlases, a bigger material buffer, new shadow maps, another environment). Every frame, after
// everything that may replace one of its resources and before anything is recorded. Its constant buffers are the renderer's
// (s_FrameConstants: written in UpdateFrameUniforms and WriteShadowUniforms)
static void UpdateFrameSet()
{
	namespace Bind = Bindings;
	auto cube = [](const Ref<TextureCube>& map) { return map ? map->GetRHITexture() : nullptr; };

	Bind::FrameContents frame;
	frame.Set(Bind::Camera, s_FrameConstants.Camera.Get());
	frame.Set(Bind::SceneData, s_FrameConstants.SceneData.Get());
	frame.Set(Bind::Lights, s_FrameConstants.Lights.Get());
	frame.Set(Bind::Shadows, s_FrameConstants.Shadows.Get());
	frame.Set(Bind::ProbeVolume, s_FrameConstants.ProbeVolume.Get());
	if (s_Data.FrameEnvironment)
	{
		frame.Set(Bind::EnvironmentRadiance, cube(s_Data.FrameEnvironment->RadianceMap));
		frame.Set(Bind::EnvironmentIrradiance, cube(s_Data.FrameEnvironment->IrradianceMap));
	}
	frame.Set(Bind::BRDFLUT, s_Data.BRDFLut ? s_Data.BRDFLut->GetRHITexture() : nullptr);
	frame.Set(Bind::ShadowMap, s_ShadowMap.GetTexture());
	frame.Set(Bind::SpotShadowMaps, s_SpotShadowMaps.GetTexture());
	frame.Set(Bind::PointShadowMaps, s_PointShadowMaps.GetTexture());
	frame.Set(Bind::ShadowGlassDepth, s_ShadowGlass.GetNearestGlass().GetTexture());
	frame.Set(Bind::ShadowTransmittance, s_ShadowGlass.GetTexture());
	frame.Set(Bind::SpotGlassDepth, s_SpotGlass.GetNearestGlass().GetTexture());
	frame.Set(Bind::SpotTransmittance, s_SpotGlass.GetTexture());
	frame.Set(Bind::PointGlassDepth, s_PointGlass.GetNearestGlass().GetTexture());
	frame.Set(Bind::PointTransmittance, s_PointGlass.GetTexture());
	frame.Set(Bind::Caustics, s_Water.GetCausticsTexture());
	frame.Set(Bind::ProbeIrradiance, s_Probes.GetIrradianceTexture());
	frame.Set(Bind::ProbeVisibility, s_Probes.GetVisibilityTexture());
	frame.Set(Bind::ProbeData, s_Probes.GetProbeDataTexture());
	frame.Set(Bind::AmbientOcclusion, s_SSAO.GetAOTexture());
	frame.Set(Bind::Reflections, s_Reflections.GetReflectionTexture());
	frame.Set(Bind::Materials, s_MaterialBuffer.GetBuffer());
	frame.Set(Bind::LightGrid, s_LightGrid.GetBuffer());
	s_Data.FrameContents = frame;
	s_Data.FrameSet.Update(frame);
}

struct GlassDraw
{
	Ref<::Model> Model; // keeps the buffers alive until the draw is recorded
	uint32_t MeshIndex = 0;
	glm::mat4 Transform = glm::mat4(1.0f); // the mesh's, as drawn
	Ref<::Material> Material;
	float Distance = 0.0f; // from the camera to the center of the mesh's bounds
};
static std::vector<GlassDraw> s_GlassDraws;
static EntityID s_WaterEntity = NoEntity; // the scene's water (at most one), NoEntity: none

// The scene's water into s_WaterSettings (Enabled when the scene has one, see SceneData::ReadWater)
static void ExtractWater()
{
	s_WaterEntity = SceneData::ReadWater(*s_Scene, s_WaterSettings);
	// (the quality tier's)
	s_WaterSettings.Caustics = s_WaterSettings.Caustics && s_RenderSettings.WaterCaustics;
	s_WaterSettings.PlanarReflection = s_WaterSettings.PlanarReflection && s_RenderSettings.WaterReflection;
}

// The scene's probe volume into s_ProbeVolumeSettings (Exists when the scene has one, see SceneData::ReadProbeVolume)
static ProbeVolumeSettings s_ProbeVolumeSettings;
static EntityID s_ProbeVolumeEntity = NoEntity; // the scene's probe volume (at most one), NoEntity: none

static void ExtractProbeVolume()
{
	s_ProbeVolumeEntity = SceneData::ReadProbeVolume(*s_Scene, s_ProbeVolumeSettings);
	// The quality tier's share of the updates (the probes follow a change sooner or later, the same in the end)
	const float scale = s_RenderSettings.ProbeUpdateScale;
	if (scale != 1.0f)
	{
		s_ProbeVolumeSettings.ProbesPerFrame = std::max(1, (int)std::lround(s_ProbeVolumeSettings.ProbesPerFrame * scale));
		s_ProbeVolumeSettings.TracedProbesPerFrame = std::max(1, (int)std::lround(s_ProbeVolumeSettings.TracedProbesPerFrame * scale));
	}
}

// Toward the sun for the water (the light that gets into it, the caustics): pointing down while the sun is off
static glm::vec3 GetWaterSunDirection()
{
	return s_Lights.Sun.Enabled && s_Lights.Sun.Intensity > 0.0f ? s_Lights.Sun.GetDirection() : glm::vec3(0.0f, -1.0f, 0.0f);
}

// The exposure the viewport composite applies (the environment's, with its auto exposure and eye adaptation) and its hue preservation: what
// Display surfaces undo (SceneDataGPU::DisplayTone)
static float GetViewExposure()
{
	return s_Exposure * (s_AutoExposureEnabled ? s_EnvMapAutoExposure : 1.0f) * std::exp2(s_EyeAdaptation.GetStops());
}
static glm::vec4 GetDisplayTone()
{
	return glm::vec4(GetViewExposure(), s_TonemapHuePreservation, 0.0f, s_RenderSettings.SimpleLighting ? 1.0f : 0.0f);
}

// Per-frame constant buffers of the mesh shaders (set 0): written once per frame, read by every mesh (s_FrameConstants).
static AntialiasingMode GetViewAntialiasing();
static bool IsUpscaling();

static void UpdateFrameUniforms()
{
	::Camera& camera = s_Data.SceneData.SceneCamera.Camera;

	// binding 0: Camera (vertex stage), see Include/FrameCamera.glslh: the view-projection, then the previous frame's (the
	// motion vectors of the G-buffer prepass; the first frame has no motion).
	// TAA moves the picture by less than a pixel, every frame differently: both matrices as they were drawn with, so everything
	// that shares this block follows, and the motion is that of the jittered pictures: the temporal filters of the ambient
	// occlusion and the reflections find the same surface point in their history. TAA's resolve takes the jitter out again.
	static glm::mat4 s_PreviousViewProjection, s_PreviousDrawnViewProjection;
	static glm::vec2 s_PreviousJitter(0.0f);
	static uint64_t s_JitterFrame = 0;
	static bool s_HasPreviousViewProjection = false;
	const glm::mat4 viewProjection = camera.GetViewProjection();
	const glm::vec2 jitter = GetViewAntialiasing() == AntialiasingMode::TAA ?
		Antialiasing::GetJitter(s_JitterFrame++, s_RenderSize.x, s_RenderSize.y, Antialiasing::GetJitterLength((float)s_ViewportHeight / (float)s_RenderSize.y)) :
		glm::vec2(0.0f);
	glm::mat4 jitterOffset(1.0f);
	jitterOffset[3][0] = jitter.x;
	jitterOffset[3][1] = jitter.y;
	// A translation in clip space times w: after the division by w, every point on the screen moved by the same offset
	const glm::mat4 drawnViewProjection = jitterOffset * viewProjection;
	s_DrawnViewProjection = drawnViewProjection;
	glm::mat4 cameraMatrices[2] = { drawnViewProjection, s_HasPreviousViewProjection ? s_PreviousDrawnViewProjection : drawnViewProjection };
	s_TemporalFrame.CurrentToPrevious = (s_HasPreviousViewProjection ? s_PreviousViewProjection : viewProjection) * glm::inverse(viewProjection);
	s_TemporalFrame.JitterMotion = s_HasPreviousViewProjection ? (jitter - s_PreviousJitter) * 0.5f : glm::vec2(0.0f); // in UV
	s_TemporalFrame.Jitter = jitter * 0.5f * glm::vec2(s_RenderSize);
	s_PreviousViewProjection = viewProjection;
	s_PreviousDrawnViewProjection = drawnViewProjection;
	s_PreviousJitter = jitter;
	// The view models' (Shooter E2): the same view and jitter, their own field of view, the depth pressed towards the eye
	// (clip z scaled: every depth times ViewModelDepthScale, so they are in front of everything but what nearly touches the
	// near plane). A perspective camera only (the projection's w row): with an orthographic one they are drawn as it draws
	static glm::mat4 s_PreviousViewModelViewProjection(1.0f);
	glm::mat4 viewModelProjection = camera.GetProjectionMatrix();
	if (viewModelProjection[3][3] == 0.0f && viewModelProjection[1][1] != 0.0f)
	{
		const float halfAngle = glm::radians(glm::clamp(s_ViewModelFieldOfView, CameraComponent::MinFieldOfView, CameraComponent::MaxFieldOfView)) * 0.5f;
		const float scale = 1.0f / (std::abs(viewModelProjection[1][1]) * std::tan(halfAngle));
		viewModelProjection[0][0] *= scale;
		viewModelProjection[1][1] *= scale;
		for (int column = 0; column < 4; column++)
		{
			viewModelProjection[column][2] *= ViewModelDepthScale;
		}
	}
	const glm::mat4 viewModelViewProjection = jitterOffset * viewModelProjection * camera.GetViewMatrix();
	const glm::mat4 previousViewModelViewProjection = s_HasPreviousViewProjection ? s_PreviousViewModelViewProjection : viewModelViewProjection;
	s_PreviousViewModelViewProjection = viewModelViewProjection;
	s_HasPreviousViewProjection = true;
	// Then where the camera is (the foliage's impostor cards turn to it in the vertex stage: Include/MeshInstance.glslh)
	Bindings::CameraBlock cameraBlock;
	cameraBlock.ViewProjection = cameraMatrices[0];
	cameraBlock.PreviousViewProjection = cameraMatrices[1];
	cameraBlock.Position = glm::vec4(camera.GetPosition(), 1.0f);
	cameraBlock.ViewModelViewProjection = viewModelViewProjection;
	cameraBlock.PreviousViewModelViewProjection = previousViewModelViewProjection;
	WriteFrameConstants(s_FrameConstants.Camera, &cameraBlock, sizeof(cameraBlock));

	// The skybox's and the grid's Camera block (Skybox.glsl, Grid.glsl): without the jitter. Written here, not where they are
	// drawn: a command list writes no buffers inside a render pass
	const ViewCameraUB viewCamera = { viewProjection, glm::inverse(viewProjection) };
	WriteFrameConstants(s_FrameConstants.ViewCamera, &viewCamera, sizeof(viewCamera));

	// binding 1: SceneData (fragment stage), see SceneDataGPU: with the water, the light under it (the
	// water volume stays off: in the scene pass the water's full-screen pass adds it, see Water)
	SceneDataGPU ub;
	ub.CameraPosition = camera.GetPosition();
	ub.EnvMapRotation = s_EnvMapRotation;
	ub.DisplayTone = GetDisplayTone();
	// u_MapBias: the maps as detailed as at the view's size, for TAA, which averages the frames. The others show what one frame
	// has, and that much detail would shimmer: half way
	ub.DisplayTone.z = std::log2((float)s_RenderSize.y / (float)s_ViewportHeight) * (GetViewAntialiasing() == AntialiasingMode::TAA ? 1.0f : 0.5f);
	ub.HazeParams = s_HazeParams;
	FillWaterSceneData(s_WaterSettings, camera.GetPosition(), GetWaterSunDirection(), ub);
	// The light grid this frame's is built for (s_LightGrid.Record, with the same camera)
	LightGrid::GetParams(camera.GetViewMatrix(), camera.GetProjectionMatrix(), ub.LightGridView, ub.LightGridParams);

	WriteFrameConstants(s_FrameConstants.SceneData, &ub, sizeof(ub));

	// binding 13: ProbeVolume (fragment stage), see Probes
	const Probes::ProbeVolumeUB probeVolume = s_Probes.GetUniforms();
	WriteFrameConstants(s_FrameConstants.ProbeVolume, &probeVolume, sizeof(probeVolume));

	// binding 5: Lights (fragment stage), see LightsGPU
	// The shadow slots of the spot and point lights first: the packed lights carry them (the shadow passes, recorded later
	// this frame, use the same ones)
	AssignLocalShadowSlots(camera.GetPosition(), viewProjection);
	std::vector<int> pointShadowSlots, spotShadowSlots;
	GetShadowSlotsPerLight(pointShadowSlots, spotShadowSlots);
	LightsGPU::LightsUB lights;
	s_Lights.Pack(lights, pointShadowSlots, spotShadowSlots);

	WriteFrameConstants(s_FrameConstants.Lights, &lights, sizeof(lights));

	// The version the probes follow: the scene's lights only (a muzzle flash every tenth of a second would have them capture
	// again and again what is gone a moment later)
	if (s_FlashLightCount > 0)
	{
		LightEnvironment sceneLights = s_Lights;
		sceneLights.PointLights.resize(sceneLights.PointLights.size() - std::min(s_FlashLightCount, sceneLights.PointLights.size()));
		pointShadowSlots.resize(sceneLights.PointLights.size());
		sceneLights.Pack(lights, pointShadowSlots, spotShadowSlots);
	}
	const bool sunCastsShadows = s_Lights.Sun.CastShadows;
	s_LightsVersion = HashBytes(HashBytes(HashStart, &lights, sizeof(lights)), &sunCastsShadows, sizeof(sunCastsShadows));
}

// A skinned model's bone buffer (set 2, Model::GetBoneBuffer): the bone matrices of the current animation frame of a skinned model (up to 128), then
// the previous frame's for the motion vectors (previousBoneTransforms; empty: the pose didn't change). See the BoneTransforms
// block in Include/MeshVertex_Anim.glslh.
// Every skinned model has its own bone buffer (Model::GetBoneBuffer), written through the frame's command list.
static void UpdateObjectUniforms(const Ref<::Model>& model, const std::vector<glm::mat4>& previousBoneTransforms = {})
{
	static constexpr size_t MaxBones = 128;
	Ref<::Model> modelRef = model; // (its accessors aren't const)
	RHI::Buffer* bones = modelRef->IsSkinned() && modelRef->GetObjectBindingSet() ? modelRef->GetBoneBuffer() : nullptr;
	if (!bones)
	{
		return;
	}

	const std::vector<glm::mat4>& boneTransforms = modelRef->GetBoneTransforms();
	const size_t boneCount = std::min<size_t>(boneTransforms.size(), MaxBones);
	if (boneCount > 0)
	{
		const bool hasPreviousArray = bones->GetDesc().ByteSize >= 2 * MaxBones * sizeof(glm::mat4);
		s_FrameList->WriteBuffer(bones, boneTransforms.data(), boneCount * sizeof(glm::mat4));
		if (hasPreviousArray)
		{
			const std::vector<glm::mat4>& previous = previousBoneTransforms.size() == boneTransforms.size() ? previousBoneTransforms : boneTransforms;
			s_FrameList->WriteBuffer(bones, previous.data(), boneCount * sizeof(glm::mat4), MaxBones * sizeof(glm::mat4));
		}
	}
}

// The framebuffers of the editor overlays (see OverlaySettings)
static void CreateEditorOverlayResources()
{
	FramebufferSpecification framebufferSpec;
	framebufferSpec.Attachments = { ImageFormat::RGBA, ImageFormat::Depth };
	framebufferSpec.Samples = 1;
	framebufferSpec.ClearColor = { 0.0f, 0.0f, 0.0f, 0.0f };
	framebufferSpec.Width = s_ViewportWidth;
	framebufferSpec.Height = s_ViewportHeight;
	framebufferSpec.DebugName = "EditorOverlay";
	s_OverlayFramebuffer = Framebuffer::Create(framebufferSpec);
	framebufferSpec.DebugName = "SelectionMask";
	s_SelectionMaskFramebuffer = Framebuffer::Create(framebufferSpec);
	s_OverlayImagesEmpty = false;

	// (Their pipelines: s_OverlayPass, made for their formats the first time they are drawn into)
}

// Size of a loaded model as placed in the scene: the diagonal of the bounding box of all its mesh boxes (world space)
static float GetModelWorldSize(EntityID entry)
{
	glm::vec3 boundsMin(std::numeric_limits<float>::max());
	glm::vec3 boundsMax(-std::numeric_limits<float>::max());
	glm::mat4 transform = s_Scene->GetWorldTransform(entry);
	Ref<::Model> model = SceneData::GetModel(*s_Scene, entry);
	for (auto& mesh : model->GetMeshes())
	{
		glm::mat4 meshTransform = SceneData::GetMeshTransform(model, mesh, transform);
		const AABB& box = mesh->BoundingBox;
		for (int corner = 0; corner < 8; corner++)
		{
			glm::vec3 point((corner & 1) ? box.Max.x : box.Min.x, (corner & 2) ? box.Max.y : box.Min.y, (corner & 4) ? box.Max.z : box.Min.z);
			glm::vec3 placed = glm::vec3(meshTransform * glm::vec4(point, 1.0f));
			boundsMin = glm::min(boundsMin, placed);
			boundsMax = glm::max(boundsMax, placed);
		}
	}
	return boundsMin.x <= boundsMax.x ? glm::length(boundsMax - boundsMin) : 1.0f;
}

// Draws the editor overlays into s_OverlayFramebuffer and s_SelectionMaskFramebuffer. The viewport composite samples them
// every frame, so they always need valid content: with nothing to show they are cleared once and stay as they are (a game: always)
static void RecordEditorOverlayPasses(RHI::CommandList* commandList)
{
	const bool nothing = s_ViewOptions.Selection.empty() && s_ViewOptions.PrimarySelection == NoEntity && s_ViewOptions.Overlays.Wireframe == OverlayScopeOff &&
		s_ViewOptions.Overlays.BoundingBoxes == OverlayScopeOff && s_ViewOptions.Overlays.Vectors == OverlayScopeOff && !s_Probes.ShowsSpheres() &&
		!s_ViewOptions.ShowCulled && !s_ViewOptions.ShowFoliageCells && !DebugDraw::HasDrawings();
	if (nothing && s_OverlayImagesEmpty)
	{
		s_OverlayPass.ResetDrawn();
		s_DebugDrawingsDrawn = false;
		DebugDraw::Record(commandList, DebugDraw::RecordInfo());
		return;
	}
	s_OverlayImagesEmpty = nothing;
	const glm::mat4 viewProjection = s_Data.SceneData.SceneCamera.Camera.GetViewProjection();
	s_OverlayPass.ResetDrawn();
	// The models, when an overlay draws them (the player's view draws none: no walk through the scene each frame)
	const OverlaySettings& overlays = s_ViewOptions.Overlays;
	const bool drawsModels = !s_ViewOptions.Selection.empty() || overlays.Wireframe != OverlayScopeOff || overlays.BoundingBoxes != OverlayScopeOff ||
		overlays.Vectors != OverlayScopeOff;
	const std::vector<EntityID> models = drawsModels ? SceneData::GetModels(*s_Scene) : std::vector<EntityID>();
	// What of each model is selected: { -1 } the whole model, or mesh indices of its selected parts (see GetViewSelectedMeshes)
	std::map<EntityID, std::vector<int>> selectedMeshes;
	for (EntityID m : models)
	{
		std::vector<int> meshes = GetViewSelectedMeshes(m);
		if (!meshes.empty())
		{
			selectedMeshes[m] = std::move(meshes);
		}
	}
	auto getSelectedMeshes = [&selectedMeshes](EntityID model) -> const std::vector<int>& {
		static const std::vector<int> s_None;
		auto it = selectedMeshes.find(model);
		return it != selectedMeshes.end() ? it->second : s_None;
	};
	const OverlaySettings& settings = s_ViewOptions.Overlays;

	// Wide lines are limited by the GPU (at least 8 px is guaranteed: the RHI clamps them)
	s_OverlayPass.SetLineWidth(std::max(settings.LineWidth, 1.0f));
	using Kind = OverlayPass::Kind;
	auto drawModel = [](EntityID entry, int onlyMesh, Kind kind, const glm::vec4& color, const glm::mat4& viewProjection)
	{
		s_OverlayPass.DrawModel(SceneData::GetModel(*s_Scene, entry), s_Scene->GetWorldTransform(entry), onlyMesh, kind, color, viewProjection);
	};
	auto target = [](const Ref<Framebuffer>& framebuffer, RHI::Texture*& color, RHI::Texture*& depth)
	{
		Ref<Framebuffer> vulkan = framebuffer;
		color = vulkan->GetRHIColorTexture();
		depth = vulkan->GetRHIDepthTexture();
	};
	RHI::Texture* overlayColor = nullptr;
	RHI::Texture* overlayDepth = nullptr;
	target(s_OverlayFramebuffer, overlayColor, overlayDepth);
	auto inScope = [&getSelectedMeshes](int scope, EntityID model)
	{
		return scope == OverlayScopeAll || (scope == OverlayScopeSelected && !getSelectedMeshes(model).empty());
	};
	// The meshes of a model in scope to draw: "Selected" its selected meshes (-1: the whole model), "All" the whole model
	auto meshesInScope = [&getSelectedMeshes](int scope, EntityID model)
	{
		return scope == OverlayScopeSelected ? getSelectedMeshes(model) : std::vector<int>{ -1 };
	};

	// Wireframe and bounding boxes
	if (s_OverlayPass.Begin(commandList, overlayColor, overlayDepth, "Editor overlay"))
	{
		const bool showVectors = settings.Vectors != OverlayScopeOff && (settings.ShowNormals || settings.ShowTangents || settings.ShowBitangents);

		// The edges and vector lines are pulled slightly towards the camera (clip z - bias * w), so they win the depth test
		// against their own faces
		glm::mat4 depthBias(1.0f);
		depthBias[3][2] = -2.0e-5f;

		if (settings.Wireframe != OverlayScopeOff || showVectors)
		{
			// Depth of every mesh first (color alpha 0 leaves the image unchanged), so lines hidden behind a mesh are hidden
			for (EntityID entry : models)
			{
				drawModel(entry, -1, Kind::Depth, glm::vec4(0.0f), viewProjection);
			}
		}

		if (settings.Wireframe != OverlayScopeOff)
		{
			for (EntityID m : models)
			{
				if (inScope(settings.Wireframe, m))
				{
					// "Selected": the selected meshes, or the whole model when it is selected (like the selection outline)
					for (int onlyMesh : meshesInScope(settings.Wireframe, m))
					{
						drawModel(m, onlyMesh, Kind::Wireframe, settings.WireframeColor, depthBias * viewProjection);
					}
				}
			}
		}

		if (showVectors)
		{
			const bool show[3] = { settings.ShowNormals, settings.ShowTangents, settings.ShowBitangents };
			for (EntityID m : models)
			{
				if (!inScope(settings.Vectors, m))
				{
					continue;
				}
				// "Selected": the selected meshes, or the whole model when it is selected (like the wireframe)
				float length = GetModelWorldSize(m) * settings.VectorLength * 0.01f;
				for (int onlyMesh : meshesInScope(settings.Vectors, m))
				{
					for (uint32_t v = 0; v < 3; v++)
					{
						if (show[v])
						{
							s_OverlayPass.DrawVectors(SceneData::GetModel(*s_Scene, m), s_Scene->GetWorldTransform(m), onlyMesh, v, length,
								settings.VectorColorMode, depthBias * viewProjection);
						}
					}
				}
			}
		}

		if (settings.BoundingBoxes != OverlayScopeOff)
		{
			for (EntityID m : models)
			{
				if (!inScope(settings.BoundingBoxes, m))
				{
					continue;
				}
				Ref<::Model> model = SceneData::GetModel(*s_Scene, m);
				glm::mat4 transform = s_Scene->GetWorldTransform(m);
				auto& meshes = model->GetMeshes();
				const std::vector<int>& modelSelection = getSelectedMeshes(m);
				const bool wholeModelSelected = Contains(modelSelection, -1);
				for (int s = 0; s < (int)meshes.size(); s++)
				{
					// The selection (the selected meshes, or the whole model when it is selected) in its own color
					const bool selected = wholeModelSelected || Contains(modelSelection, s);
					// "Selected": the selected meshes' boxes, or all boxes of a selected model (like the wireframe)
					if (settings.BoundingBoxes == OverlayScopeSelected && !selected)
					{
						continue;
					}

					// Each mesh's box in its own space, so it turns with the model (as in SceneHazelEnvMap)
					const AABB& box = meshes[s]->BoundingBox;
					glm::mat4 mvp = viewProjection * SceneData::GetMeshTransform(model, meshes[s], transform) *
						glm::translate(glm::mat4(1.0f), box.Min) * glm::scale(glm::mat4(1.0f), box.Max - box.Min);

					glm::vec4 color = selected ? settings.SelectedBoundingBoxColor : settings.BoundingBoxColor;

					s_OverlayPass.DrawBox(mvp, color);
				}
			}
		}

		// The probe volume's box, outlined while the volume is selected (it has no surface of its own to see). The
		// overlay has its own depth, so the outline shows through the scene.
		if (s_ProbeVolumeSettings.Exists && s_ProbeVolumeEntity != NoEntity && s_ViewOptions.PrimarySelection == s_ProbeVolumeEntity)
		{
			// The pipeline's box is the unit cube from 0 to 1
			const glm::mat4 mvp = viewProjection * glm::translate(glm::mat4(1.0f), s_ProbeVolumeSettings.GetOrigin()) *
				glm::scale(glm::mat4(1.0f), s_ProbeVolumeSettings.Size);
			const glm::vec4 color(0.75f, 0.51f, 1.0f, 1.0f); // the probe volume's color in the Scene Hierarchy
			s_OverlayPass.DrawBox(mvp, color);
		}

		// The probes' moves, while their balls show their state (Show Probes, Show = State): a line from each moved
		// probe's place in the grid to where it stands now. Through the scene, as the outline above: the grid place of
		// a probe that was moved out of a wall is inside that wall.
		if (s_Probes.ShowsSpheres() && s_ProbeVolumeSettings.Show == ProbeVolumeSettings::ShowState)
		{
			for (uint32_t probe = 0; probe < s_Probes.GetProbeCount(); probe++)
			{
				glm::vec3 onGrid, position;
				bool inUse = true;
				if (!s_Probes.GetProbeMove(probe, onGrid, position, inUse))
				{
					continue;
				}
				// The pipeline's unit cube with its y and z sides folded away: what is left of its edges is the line
				// from the cube's origin along its x side
				glm::mat4 line(0.0f);
				line[0] = glm::vec4(position - onGrid, 0.0f);
				line[3] = glm::vec4(onGrid, 1.0f);
				const glm::mat4 mvp = viewProjection * line;
				const glm::vec4 color = inUse ? glm::vec4(1.0f, 0.72f, 0.1f, 1.0f) : glm::vec4(0.8f, 0.08f, 0.08f, 1.0f); // as the balls
				s_OverlayPass.DrawBox(mvp, color);
			}
		}

		// Frustum culling (Show Culled): the boxes of the meshes culled in this frame, and the frustum culled against while it
		// is frozen (the camera's own frustum is the view's edge: nothing to see)
		if (s_ViewOptions.ShowCulled && (!s_CulledBoxes.empty() || !s_HiddenBoxes.empty() || s_CullingFrozen))
		{
			const glm::vec4 culledColor(1.0f, 0.2f, 0.25f, 1.0f);
			for (const glm::mat4& box : s_CulledBoxes)
			{
				const glm::mat4 mvp = viewProjection * box;
				s_OverlayPass.DrawBox(mvp, culledColor);
			}
			const glm::vec4 hiddenColor(0.25f, 0.6f, 1.0f, 1.0f);
			for (const glm::mat4& box : s_HiddenBoxes)
			{
				s_OverlayPass.DrawBox(viewProjection * box, hiddenColor);
			}
			if (s_CullingFrozen)
			{
				// The unit cube to the clip space cube (-1..1), and back into the world through the frozen camera
				const glm::mat4 mvp = viewProjection * glm::inverse(s_CullingViewProjection) * glm::translate(glm::mat4(1.0f), glm::vec3(-1.0f)) *
					glm::scale(glm::mat4(1.0f), glm::vec3(2.0f));
				const glm::vec4 frustumColor(1.0f, 0.85f, 0.2f, 1.0f);
				s_OverlayPass.DrawBox(mvp, frustumColor);
			}
		}

		// The foliage's cells (Show Foliage Cells): green drawn by the main view, gray culled or beyond the draw distance
		if (s_ViewOptions.ShowFoliageCells && !FoliageRenderer::GetCellBoxes().empty())
		{
			const glm::vec4 drawnColor(0.3f, 0.95f, 0.4f, 1.0f), skippedColor(0.55f, 0.55f, 0.6f, 1.0f);
			for (const FoliageRenderer::CellBox& cell : FoliageRenderer::GetCellBoxes())
			{
				const glm::mat4 mvp = viewProjection * glm::translate(glm::mat4(1.0f), cell.Min) * glm::scale(glm::mat4(1.0f), cell.Max - cell.Min);
				s_OverlayPass.DrawBox(mvp, cell.Drawn ? drawnColor : skippedColor);
			}
		}
	}
	s_OverlayPass.End();

	// The debug views' drawings (the Navigation view) over it, through the RHI, hidden by the scene: they test against its
	// depth themselves
	DebugDraw::RecordInfo debugDrawInfo; // (none: lets go of what wasn't set for this frame)
	s_DebugDrawingsDrawn = DebugDraw::HasDrawings() && s_GBuffer.IsValid();
	if (s_DebugDrawingsDrawn)
	{
		debugDrawInfo.Target = overlayColor;
		debugDrawInfo.SceneDepth = s_GBuffer.GetDepthTexture();
		// (With TAA's jitter, as TAA smooths them too; upscaling, they go over its result)
		debugDrawInfo.ViewProjection = IsUpscaling() ? viewProjection : s_DrawnViewProjection;
		debugDrawInfo.Projection = s_Data.SceneData.SceneCamera.Camera.GetProjectionMatrix();
		debugDrawInfo.CameraPosition = s_Data.SceneData.SceneCamera.Camera.GetPosition();
		debugDrawInfo.FrameSlot = FrameSlot();
	}
	DebugDraw::Record(commandList, debugDrawInfo);

	// Silhouette of the selection: the selected mesh, or the whole model when no mesh is selected. Red: all of it, also
	// where something is in front of it (the outline shows where a hidden model is); green: the part that isn't hidden.
	// The composite draws the outline faintly where the border is hidden (see SelectionOutline in ViewportComposite.glsl).
	RHI::Texture* maskColor = nullptr;
	RHI::Texture* maskDepth = nullptr;
	target(s_SelectionMaskFramebuffer, maskColor, maskDepth);
	if (s_OverlayPass.Begin(commandList, maskColor, maskDepth, "Selection mask") && settings.Outline && !selectedMeshes.empty())
	{
		// The depth of what can hide the selection (color alpha 0 leaves the image unchanged): every model, without its
		// glass (it shows what is behind it), and the water's surface, flat (without its waves and swell): what is under
		// it is tinted or lost in the water's color
		for (EntityID entry : models)
		{
			const Ref<::Model> model = SceneData::GetModel(*s_Scene, entry);
			const std::vector<Ref<Material>> materials = SceneData::GetMeshMaterials(*s_Scene, entry);
			const int meshCount = (int)model->GetMeshes().size();
			bool hasGlass = false;
			for (int s = 0; s < meshCount && s < (int)materials.size(); s++)
			{
				hasGlass = hasGlass || (materials[s] && materials[s]->IsGlass() && !model->IsSkinned()); // skinned glass is drawn opaque
			}
			if (!hasGlass)
			{
				drawModel(entry, -1, Kind::Depth, glm::vec4(0.0f), viewProjection);
				continue;
			}
			for (int s = 0; s < meshCount; s++)
			{
				if (s >= (int)materials.size() || !materials[s] || !materials[s]->IsGlass())
				{
					drawModel(entry, s, Kind::Depth, glm::vec4(0.0f), viewProjection);
				}
			}
		}
		if (s_WaterSettings.Enabled)
		{
			s_OverlayPass.DrawWaterSquare(viewProjection * s_WaterSettings.GetTransform(), Kind::Depth, glm::vec4(0.0f));
		}
		// All of the selection, then (over it) its part that passes the depth test
		for (const auto& [model, meshes] : selectedMeshes)
		{
			for (int mesh : meshes)
			{
				drawModel(model, mesh, Kind::Silhouette, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f), viewProjection);
			}
		}
		for (const auto& [model, meshes] : selectedMeshes)
		{
			for (int mesh : meshes)
			{
				drawModel(model, mesh, Kind::Visible, glm::vec4(1.0f, 1.0f, 0.0f, 1.0f), viewProjection);
			}
		}
	}
	s_OverlayPass.End();
}

// The level of detail a model is drawn at this frame (see LodDistances); 0 for a model without levels
static uint32_t PickModelLod(const Ref<::Model>& model, const glm::mat4& world, const glm::vec3& viewPosition, bool hiddenInMainView)
{
	const uint32_t count = model->GetLodCount();
	if (count <= 1)
	{
		return 0;
	}
	if (s_ViewOptions.ModelLod >= 0)
	{
		return std::min((uint32_t)s_ViewOptions.ModelLod, count - 1);
	}
	const uint32_t least = hiddenInMainView ? std::min(HiddenModelLod, count - 1) : 0;
	const float scale = std::max({ glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])) });
	const float radius = std::max(model->GetLodRadius() * scale, 0.01f);
	const float distance = glm::length(viewPosition - glm::vec3(world[3])) * s_DetailZoom / (radius * s_RenderSettings.ModelLodScale); // in radii
	const uint32_t current = model->GetDrawLod();
	uint32_t lod = least;
	for (uint32_t level = 1; level < count && level < ::Model::MaxLods; level++)
	{
		if (distance >= LodDistances[level] * (level <= current ? 1.0f - LodHysteresis : 1.0f))
		{
			lod = level;
		}
	}
	return lod;
}

// The materials of a level of detail's meshes: those of level 0's meshes (baseMaterials) with the same material in the file
static std::vector<Ref<Material>> GetLodMaterials(const Ref<::Model>& model, uint32_t lod,
	const std::vector<Ref<Material>>& baseMaterials)
{
	const std::vector<Ref<MeshPart>>& baseMeshes = model->GetLodMeshes(0);
	std::vector<Ref<Material>> materials;
	for (const Ref<MeshPart>& mesh : model->GetLodMeshes(lod))
	{
		Ref<Material> material;
		for (size_t s = 0; s < baseMeshes.size() && s < baseMaterials.size() && !material; s++)
		{
			if (baseMeshes[s]->MaterialIndex == mesh->MaterialIndex)
			{
				material = baseMaterials[s];
			}
		}
		materials.push_back(material ? material : MaterialLibrary::GetDefaultMaterial());
	}
	return materials;
}

// A submitted model at a coarser level of detail than the main view's, while it lives: for a pass whose picture is coarser
// (a far shadow cascade, the minimap). No change when its level is as coarse already, or it has no levels
class CoarserLod
{
public:
	CoarserLod(const SubmittedModel& submitted, uint32_t leastLod)
		: m_Model(submitted.Model), m_Submitted(submitted), m_DrawLod(m_Model->GetDrawLod())
	{
		const uint32_t lod = s_ViewOptions.ModelLod >= 0 ? m_DrawLod : std::min(leastLod, m_Model->GetLodCount() - 1);
		if (lod > m_DrawLod)
		{
			m_Materials = GetLodMaterials(m_Model, lod, m_DrawLod > 0 ? submitted.BaseMaterials : submitted.Materials);
			m_Model->SetDrawLod(lod);
			m_Coarser = true;
		}
	}
	~CoarserLod() { m_Model->SetDrawLod(m_DrawLod); }
	CoarserLod(const CoarserLod&) = delete;
	CoarserLod& operator=(const CoarserLod&) = delete;

	const std::vector<Ref<Material>>& GetMaterials() const { return m_Coarser ? m_Materials : m_Submitted.Materials; }

private:
	Ref<::Model> m_Model;
	const SubmittedModel& m_Submitted;
	uint32_t m_DrawLod;
	bool m_Coarser = false;
	std::vector<Ref<Material>> m_Materials;
};

// The level of detail a render texture's view needs: as the main view would pick it at a distance where the model is as
// large in the main view's picture as it is in this one
static uint32_t PickTextureViewLod(const Ref<::Model>& model, const glm::mat4& world, const glm::mat4& viewProjection, float viewHeight)
{
	const uint32_t count = model->GetLodCount();
	if (count <= 1)
	{
		return 0;
	}
	const float scale = std::max({ glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])) });
	const float radius = std::max(model->GetLodRadius() * scale, 0.01f);
	// Pixels a meter covers at its depth: in this view, and in the main view at a distance of 1 m
	const glm::vec3 up(viewProjection[0][1], viewProjection[1][1], viewProjection[2][1]);
	const float depth = std::max((viewProjection * world[3]).w, 0.01f);
	const float here = glm::length(up) * 0.5f * viewHeight / depth;
	const float main = std::abs(s_Data.SceneData.SceneCamera.Camera.GetProjectionMatrix()[1][1]) * 0.5f * (float)s_ViewportHeight;
	const float distance = main / std::max(here, 0.0001f) / (radius * s_RenderSettings.ModelLodScale); // in radii
	uint32_t lod = 0;
	for (uint32_t level = 1; level < count && level < ::Model::MaxLods; level++)
	{
		lod = distance >= LodDistances[level] ? level : lod;
	}
	return lod;
}

/**** BEGIN to be removed from VulkanRenderer ****/
void Renderer::SubmitModelTemp(const Ref<::Model>& model, const glm::mat4& transform, std::vector<Ref<Material>> materials,
	const std::vector<glm::mat4>& previousMeshTransforms, bool hiddenInMainView, bool viewModel, bool castShadows)
{
	// A view model in the game's view: drawn only by the main view's passes, with its own camera. Outside the game's view it
	// is any model. Hidden, it isn't drawn at all, nor its shadow (it has none of its own: Edit shows none at the spawn)
	if (viewModel && hiddenInMainView)
	{
		return;
	}
	if (viewModel && s_ViewModelViewActive)
	{
		s_SubmittedViewModels.push_back({ model, transform, std::move(materials), (uint32_t)s_PreviousDrawTransforms.size(), false });
	}
	else
	{
		s_SubmittedModels.push_back({ model, transform, std::move(materials), (uint32_t)s_PreviousDrawTransforms.size(), hiddenInMainView });
		s_SubmittedModels.back().CastShadows = castShadows;
	}
	Ref<::Model> modelRef = model;
	const auto& meshes = modelRef->GetDrawMeshes();
	for (size_t s = 0; s < meshes.size(); s++)
	{
		s_DrawTransforms.push_back(SceneData::GetMeshTransform(modelRef, meshes[s], transform));
		s_PreviousDrawTransforms.push_back(s < previousMeshTransforms.size() ? previousMeshTransforms[s] : s_DrawTransforms.back());
	}
}
/**** END to be removed from VulkanRenderer ****/

/**** BEGIN to be removed from VulkanRenderer ****/
void Renderer::OnResize(uint32_t width, uint32_t height)
{
	// (Nothing: the old full-window composite's set went with RHI R2.3a: the window is drawn through the RHI)
	(void)width;
	(void)height;
}
/**** END to be removed from VulkanRenderer ****/

// The shadow passes' pipelines, through the RHI (made once: they don't depend on the maps). The binding layouts by register
// space: the frame and material sets where a cutout or glass material is read, the object set (the bones) for the skinned
// models, the draw constants for all
static void CreateShadowPipelines()
{
	using Vertex = ShadowPipeline::Vertex;
	RHI::BindingLayout* frame = Bindings::GetFrameLayout();
	RHI::BindingLayout* material = Bindings::GetMaterialLayout();
	RHI::BindingLayout* object = Bindings::GetObjectLayout();
	RHI::BindingLayout* draw = Bindings::GetDrawLayout();
	s_ShadowPipeline.Create("ShadowDepth", Vertex::Static, { 0 }, { draw });
	s_ShadowPipelineAnim.Create("ShadowDepth_Anim", Vertex::Skinned, { 0, 5, 6 }, { object, draw });
	s_ShadowPipelineCutout.Create("ShadowDepth_Cutout", Vertex::Static, { 0, 4 }, { frame, material, draw });
	s_ShadowPipelineAnimCutout.Create("ShadowDepth_Cutout_Anim", Vertex::Skinned, { 0, 4, 5, 6 }, { frame, material, object, draw });
	s_ShadowPipelineInstanced.Create("ShadowDepth_Instanced", Vertex::Static, { 0 }, { draw }, false, true);
	s_ShadowPipelineInstancedCutout.Create("ShadowDepth_Cutout_Instanced", Vertex::Static, { 0, 4 }, { frame, material, draw }, false, true);
	if (!RHI::IsBasicLevel())
	{
		s_GlassTransmittancePipeline.Create("ShadowTransmittance", Vertex::Static, { 0, 1, 4 }, { frame, material, draw }, true);
	}
}

static void DestroyShadowPipelines()
{
	for (ShadowPipeline* pipeline : { &s_ShadowPipeline, &s_ShadowPipelineAnim, &s_ShadowPipelineCutout, &s_ShadowPipelineAnimCutout,
		&s_ShadowPipelineInstanced, &s_ShadowPipelineInstancedCutout, &s_GlassTransmittancePipeline })
	{
		pipeline->Destroy();
	}
}

// The sun's shadow map (and with withGlass the glass maps beside every shadow map: the per-frame set takes the new maps in
// UpdateFrameSet). The old ones are freed after the frames in flight that use them.
static void CreateShadowMap(uint32_t resolution, bool withGlass)
{
	s_ShadowMap.Create(resolution, ShadowCascadeCount);
	if (withGlass)
	{
		CreateGlassShadowMaps();
	}
	Log::GetLogger()->info("Shadow map: {0} cascades of {1} x {1}", ShadowCascadeCount, resolution);
}

// The glass maps beside the shadow maps (the transmittance passes test the shadow maps' layers: made again with them). The
// probes' set is written here; set 0 takes them in UpdateFrameSet. (The Basic level has none: tinted glass casts no shadow.)
static void CreateGlassShadowMaps()
{
	if (RHI::IsBasicLevel())
	{
		if (s_ProbeSunShadowMap.IsValid())
		{
			s_Probes.SetCaptureSunShadowMap(s_ProbeSunShadowMap.GetTexture(), nullptr, nullptr);
		}
		return;
	}
	const std::pair<GlassShadowMap*, const ShadowMap*> maps[] = {
		{ &s_ShadowGlass, &s_ShadowMap }, { &s_SpotGlass, &s_SpotShadowMaps }, { &s_PointGlass, &s_PointShadowMaps }, { &s_ProbeSunGlass, &s_ProbeSunShadowMap } };
	for (const auto& [glass, casters] : maps)
	{
		if (casters->IsValid())
		{
			glass->Create(*casters, s_TintedGlassSeen);
		}
	}
	if (s_ProbeSunShadowMap.IsValid())
	{
		s_Probes.SetCaptureSunShadowMap(s_ProbeSunShadowMap.GetTexture(), s_ProbeSunGlass.GetNearestGlass().GetTexture(), s_ProbeSunGlass.GetTexture());
	}
}

// The spot lights' shadow maps the quality tier has (memory for those only)
static uint32_t GetSpotShadowLayers()
{
	return std::clamp(s_RenderSettings.ShadowedSpotLights, 1u, MaxShadowedSpotLights);
}

// The spot and point light shadow maps. Point lights need cube map arrays, which the Basic level does without: there
// them only spot lights cast shadows. Nothing in flight may still use the old maps.
static void CreateLocalShadowMaps()
{
	const uint32_t spotLights = GetSpotShadowLayers();
	s_SpotShadowMaps.Create(s_RenderSettings.LocalShadows.SpotResolution, spotLights);
	if (RHI::GetDevice()->QueryFeatureSupport(RHI::Feature::TextureCubeArray))
	{
		s_PointShadowMaps.Create(s_RenderSettings.LocalShadows.PointResolution, 6 * MaxShadowedPointLights, true);
	}
	else
	{
		s_PointShadowMaps.Destroy(); // (the Basic level)
	}
	Log::GetLogger()->info("Local light shadow maps: {0} spot lights at {1} x {1}, {2} point lights at {3} x {3} per cube face",
		spotLights, s_RenderSettings.LocalShadows.SpotResolution, s_PointShadowMaps.IsValid() ? MaxShadowedPointLights : 0,
		s_RenderSettings.LocalShadows.PointResolution);
}

Renderer::Renderer()
{
	Bindings::Declare(); // the layouts the shaders' sets 0, 1 and 2 use (see Shader::DeclareSharedSetLayout)
}

void Renderer::Init()
{
	/**** BEGIN: to be removed from VulkanRenderer ****/
	{
		RHI::CommandListParameters params;
		params.DebugName = "Frame";
		s_FrameList = RHI::GetDevice()->CreateCommandList(params);
		s_FrameList->SetEnableAutomaticBarriers(true); // the compute passes' (a dispatch's sets say what it reads and writes)
	}
	Profiler::Init();
	/**** END: to be removed from VulkanRenderer ****/

	// s_Data = VulkanRendererData{};
	auto& caps = s_Data.RenderCaps;
	const RHI::DeviceInfo& deviceInfo = RHI::GetDevice()->GetDeviceInfo();
	caps.Vendor = deviceInfo.Vendor.empty() ? "Unknown" : deviceInfo.Vendor;
	caps.Device = deviceInfo.Name;
	caps.Version = deviceInfo.Driver;

	Utils::DumpGPUInfo();

	// TODO: Create descriptor pools

	/**** BEGIN code from RenderServices::Init() ****/

	// s_Data.m_ShaderLibrary = Ref<HazelShaderLibrary>::Create();

	// s_Data.m_ShaderLibrary->Load("Resources/Shaders/Grid.glsl");
	// s_Data.m_ShaderLibrary->Load("Resources/Shaders/SceneComposite.glsl");
	// s_Data.m_ShaderLibrary->Load("Resources/Shaders/HazelSimple.glsl");
	// s_Data.m_ShaderLibrary->Load("Resources/Shaders/Outline.glsl");
	// The shaders used here (EquirectangularToCubeMap, EnvironmentMipFilter, EnvironmentIrradiance, HazelPBR_Static,
	// Skybox, Texture, SceneComposite, Grid, Outline) are already loaded by RenderServices::Init()


	// Renderer2D::Init();

	/**** END code from RenderServices::Init() ****/

	/**** BEGIN: to be removed from VulkanRenderer ****/
	{
		FramebufferSpecification framebufferSpec;
		framebufferSpec.Attachments = { ImageFormat::RGBA16F, ImageFormat::Depth }; // linear HDR: half floats are plenty
		framebufferSpec.Samples = 1;
		framebufferSpec.ClearOnLoad = false;
		framebufferSpec.ClearColor = { 0.1f, 0.5f, 0.5f, 1.0f };
		framebufferSpec.CopySource = true; // the water copies its color and depth (see GeometryPass)
		framebufferSpec.LoadDepth = true;  // the G-buffer prepass writes the depth (see s_GBuffer)
		framebufferSpec.DebugName = "Viewport";
		framebufferSpec.Width = s_RenderSize.x;
		framebufferSpec.Height = s_RenderSize.y;
		s_Framebuffer = Framebuffer::Create(framebufferSpec);
		s_Framebuffer->AddResizeCallback([](Ref<Framebuffer> framebuffer)
		{
			Log::GetLogger()->info("Viewport framebuffer resized: {0} x {1}", framebuffer->GetWidth(), framebuffer->GetHeight());
		});

		// (Its mesh pipelines, through the RHI: ScenePass; the G-buffer prepass's: GBuffer)
	}
	/**** END: to be removed from VulkanRenderer ****/


	// Offscreen composite for the Viewport panel (exposure, tonemapping, gamma), see ViewportCompositePass
	{
		FramebufferSpecification framebufferSpec;
		framebufferSpec.Attachments = { ImageFormat::RGBA, ImageFormat::Depth };
		framebufferSpec.Samples = 1;
		framebufferSpec.ClearColor = { 0.1f, 0.1f, 0.1f, 1.0f };
		framebufferSpec.DebugName = "ViewportComposite";
		framebufferSpec.CopySource = true;
		framebufferSpec.Width = s_ViewportWidth;
		framebufferSpec.Height = s_ViewportHeight;
		s_ViewportCompositeFramebuffer = Framebuffer::Create(framebufferSpec);

		CreateViewportCompositeRHI(); // (its pipelines: the first time each target is drawn into)
		CreatePresentRHI();          // its image into the window

		CreateEditorOverlayResources(); // before CreateBloomResources: the composite samples the overlay and selection mask images
		CreateBloomResources();
	}

	// The scene pass through the RHI (the skybox, the opaque meshes, the grid), into the scene framebuffer's textures; the
	// water, the glass, the trails and the probe balls are drawn in it with their own pipelines for its formats
	{
		Ref<Framebuffer> framebuffer = s_Framebuffer;
		if (!s_ScenePass.Create(framebuffer->GetRHIColorTexture()->GetDesc().Format, framebuffer->GetRHIDepthTexture()->GetDesc().Format))
		{
			Log::GetLogger()->error("The scene pass's RHI pipelines weren't all made: the view misses what they draw");
		}
	}

	// Water: drawn into the scene framebuffer after the opaque meshes (see GeometryPass)
	s_Water.Create(s_ScenePass.GetFramebufferInfo(), s_Framebuffer->GetWidth(), s_Framebuffer->GetHeight());
	s_Glass.Create(s_ScenePass.GetFramebufferInfo(), s_Framebuffer->GetWidth(), s_Framebuffer->GetHeight());
	s_GBuffer.Create(s_Framebuffer);
	s_SSAO.Create();
	s_SSAO.Resize(s_GBuffer, s_RenderSettings.AmbientOcclusion.HalfResolution);
	s_Reflections.Create();
	s_Reflections.Resize(s_GBuffer, s_RenderSettings.Reflections.HalfResolution);
	s_RayTracing.Create();
	s_RayTracing.ResizeView(s_GBuffer.GetWidth(), s_GBuffer.GetHeight());
	s_PathTracer.Create();
	s_PathTracer.Resize(s_GBuffer.GetWidth(), s_GBuffer.GetHeight()); // (the viewport composite reads it and the G-buffer: debug views)

	// The scene (Scene), the prefabs, the animation code, the RHI: checked once at startup
	Scene::SelfTest();
	if (!AssetFiles::IsPackMounted()) // it writes a prefab to a temporary file and reads it back: a pack's game reads only the pack
	{
		Prefab::SelfTest();
	}
	AnimationSelfTest::Run();
	RoomAcoustics::SelfTest();
	AssetPack::SelfTest();
	ModelCook::SelfTest();
	TextureCook::SelfTest();
	EyeAdaptation::SelfTest();
	OcclusionCulling::SelfTest();
	LongCompute::SelfTest();
	AutoRenderScale::SelfTest();
	InputTouches::SelfTest();
	InputSystem::SelfTestTouches();
	SceneUI::SelfTestTouchControls();
	RHI::SelfTestGpuChoice();
	Quality::SelfTest();
	RHI::SelfTestFeatures();
	RHI::SelfTest(); // what the passes ported so far don't use of the RHI (docs/rendering/RHI_Plan.html)

	// Create fullscreen quad
	float x = -1;
	float y = -1;
	float width = 2;
	float height = 2;

	struct QuadVertex
	{
		glm::vec3 Position;
		glm::vec2 TexCoord;
	};

	// Four times, each a quarter turn further clockwise on the screen: the first for every pass, the others for a window whose picture
	// is drawn turned (CompositePass)
	QuadVertex* data = new QuadVertex[4 * 4];

	data[0].Position = glm::vec3(x, y, 0.1f);
	data[0].TexCoord = glm::vec2(0, 0);

	data[1].Position = glm::vec3(x + width, y, 0.1f);
	data[1].TexCoord = glm::vec2(1, 0);

	data[2].Position = glm::vec3(x + width, y + height, 0.1f);
	data[2].TexCoord = glm::vec2(1, 1);

	data[3].Position = glm::vec3(x, y + height, 0.1f);
	data[3].TexCoord = glm::vec2(0, 1);

	for (int i = 4; i < 4 * 4; i++)
	{
		const QuadVertex& last = data[i - 4];
		data[i].Position = glm::vec3(last.Position.y, -last.Position.x, last.Position.z);
		data[i].TexCoord = last.TexCoord;
	}

	s_Data.QuadVertexBuffer = VertexBuffer::Create(data, 4 * 4 * sizeof(QuadVertex));
	uint32_t indices[6] = { 0, 1, 2, 2, 3, 0 };
	s_Data.QuadIndexBuffer = IndexBuffer::Create(indices, 6 * sizeof(uint32_t));
	PassHelpers::Init(s_Data.QuadVertexBuffer->GetRHIBuffer(), s_Data.QuadIndexBuffer->GetRHIBuffer(),
		s_Data.QuadIndexBuffer->GetCount()); // the passes drawn through the RHI share it
	s_Antialiasing.Create();
	s_Upscaler.Create();
	s_UI.Create();
	s_TextureViews.Create(&s_Antialiasing); // their composite draws the quad


	// s_Data.EnvironmentMap = RenderServices::CreateEnvironmentMap("Textures/HDR/pink_sunrise_4k.hdr");
	// s_Data.EnvironmentMap = RenderServices::CreateEnvironmentMap("Textures/HDR/umhlanga_sunrise_4k.hdr");
	// s_Data.EnvironmentMap = RenderServices::CreateEnvironmentMap("Textures/HDR/venice_dawn_1_4k.hdr");
	// s_EnvMapFilename = "Textures/HDR/newport_loft.hdr";
	// The scene's choice (SetEnvironmentMapFile, from EditorAppScene's user preferences); without one, an outdoor map
	// with a real sun, as the editor's default (EditorAppScene). A real sun is extracted and the sun light aligned to it at
	// startup (see Draw).
	if (s_EnvMapFilename.empty())
	{
		s_EnvMapFilename = TEXTURES_DIR "/HDR/quarry_04_puresky_2k.hdr";
	}
	s_EnvMapIsStandIn = true;
	s_Data.EnvironmentMap = RenderServices::CreateEnvironmentMap(s_EnvMapFilename);

	s_Data.BRDFLut = Texture2D::Create(ASSETS_DIR "/textures/BRDF_LUT.tga", false);

	CreateShadowPipelines();
	CreateShadowMap(s_RenderSettings.Shadows.Resolution, false); // the glass maps below, with the rest
	CreateLocalShadowMaps();
	s_ShadowMapViewer.Create();

	// What the per-frame set (set 0) holds: made in UpdateFrameSet, every frame, from what is made here. It is shared by
	// all the mesh pipelines: their set 0 has the layout Bindings declares
	{
		Ref<Shader> pbrShader = RenderServices::GetShaderLibrary()->Get("HazelPBR_Static");
		if (pbrShader->GetDeclaredLayout(Bindings::FrameSetIndex) != Bindings::GetFrameLayout())
		{
			Log::GetLogger()->error("HazelPBR_Static's set 0 isn't the declared frame set (Include/FrameSet.glslh and Bindings differ)");
		}

		// bindings 0, 1, 5, 7, 13: the frame's constant buffers; binding 28: the light grid, built from the Lights buffer
		CreateFrameConstantBuffers();
		s_LightGrid.Create(s_FrameConstants.Lights.Get());
		s_EyeAdaptation.Create();
		s_VolumetricLight.Create();
		s_OcclusionCulling.Create();

		// binding 17: the material buffer (the ray tracing set has the same buffer)
		s_MaterialBuffer.Create();
		s_RayTracing.SetMaterialBuffer(s_MaterialBuffer.GetBuffer());

		// bindings 11, 12, 14: the probe volume's atlases (binding 13, its constant buffer: s_FrameConstants)
		s_Probes.Create(s_ScenePass.GetFramebufferInfo());
		// The probes' own shadow map of the sun, in the capture's descriptor set
		s_ProbeSunShadowMap.Create(ProbeSunShadowResolution, 1);
		s_KeptProbeSunMap = KeptProbeSunMap();
		// The glass maps beside all the shadow maps (bindings 6, 8, 9 and 22 to 27 of set 0)
		CreateGlassShadowMaps();
		// binding 15: the ambient occlusion image, 16: the ray-traced reflection image (the water's reflection pass and the
		// texture views have neither: a white texel, an empty one), 10: the water's caustics map (it exists from
		// s_Water.Create on, with or without water on the scene)
	}

	RenderServices::SetSceneEnvironment(Ref<Environment>::Create(s_Data.EnvironmentMap.first, s_Data.EnvironmentMap.second), Ref<Image2D>());

	/*** BEGIN Setup the Skybox ****/
	s_Data.SkyboxCube = Ref<SkyboxCube>::Create();
	/*** END Setup the Skybox ****/

	s_Data.SceneData.SkyboxLod = 0.0f;

	OnResize(s_ViewportWidth, s_ViewportHeight); // to be removed from VulkanRenderer
}

void Renderer::SetEnvironmentMapFile(const std::string& filepath)
{
	s_EnvMapFilename = filepath;
}

void Renderer::Shutdown()
{
	DestroyShadowPipelines();
	s_ShadowGlass.Destroy();
	s_SpotGlass.Destroy();
	s_PointGlass.Destroy();
	s_ProbeSunGlass.Destroy();
	s_ShadowMap.Destroy();
	s_SpotShadowMaps.Destroy();
	s_PointShadowMaps.Destroy();
	s_ShadowMapViewer.Destroy();
	s_Water.Destroy();
	s_Glass.Destroy();
	s_TextureViews.Destroy();
	s_Antialiasing.Release(s_AntialiasingTarget);
	s_Antialiasing.Destroy();
	s_Upscaler.Destroy();
	s_UI.Destroy();
	s_UIDrawList.Clear();
	UILayout::ClearImageCache();
	UIFont::ClearCache();
	s_MaterialBuffer.Destroy();
	s_RayTracing.Destroy();
	s_Probes.Destroy();
	s_ProbeSunShadowMap.Destroy();
	s_SSAO.Destroy();
	s_Reflections.Destroy();
	s_PathTracer.Destroy();
	s_LightGrid.Destroy();
	s_EyeAdaptation.Destroy();
	s_VolumetricLight.Destroy();
	s_OcclusionCulling.Destroy();
	s_FrameConstants = FrameConstantBuffers(); // (freed after the frames in flight)
	s_GBuffer.Destroy();
	s_ScenePass.Destroy();
	Profiler::Shutdown();

	// The file's static references, released here while the device works: as statics they would be destroyed after
	// main returns, when Vulkan (its validation layer) may already be torn down
	s_Scene = nullptr;
	TerrainRenderer::Shutdown();
	FoliageRenderer::Shutdown();
	MeshInstancing::Shutdown();
	Particles::Shutdown();
	Decals::Shutdown();
	Trails::Shutdown();
	DebugDraw::Shutdown();
	MaterialLibrary::Clear();
	s_SubmittedModels.clear();
	s_GlassDraws.clear();
	::Model::ReleaseAllShared();
	// (the RHI device goes with the Vulkan context: VulkanContext's destructor)
	Upload::Shutdown();
	s_Data.FrameSet.Reset();
	s_Data.FrameContents = Bindings::FrameContents();
	s_Data.FrameEnvironment = {};
	Bindings::Shutdown();

	s_Framebuffer = {};
	s_ViewportCompositeFramebuffer = {};
	s_CompositeRHI = ViewportCompositeRHI();
	s_PresentRHI = PresentRHI();
	s_FrameList = nullptr;
	PassHelpers::Shutdown();
	s_Bloom = BloomRHI();
	s_BloomDirtTexture = {};
	s_OverlayFramebuffer = {};
	s_SelectionMaskFramebuffer = {};
	s_OverlayPass.Destroy();
	s_EnvMapCompute = ComputeResources();
	s_Data = VulkanRendererData();
}

// Instanced draws in the main view's passes, through the RHI: the foliage's copies (FoliageRenderer::CullMainView: a
// draw per mesh of a species for each run of its cells in view) and the repeated static meshes (MeshInstancing),
// the copies' transforms from the instance buffer in slot 1 (where the prepass's other draws have their previous
// transforms).
enum class InstancedPass
{
	GBuffer,     // the G-buffer prepass, drawn last there
	Scene,       // the scene pass: what is left of their depth is shaded
	SceneDepth,  // the scene pass of a frame without the prepass, first: their depth
};

static void RecordInstanced(PassHelpers::DrawState& state, const std::vector<FoliageRenderer::Draw>& draws, RHI::Buffer* instances, InstancedPass pass,
	bool fades = false)
{
	if (draws.empty() || !instances)
	{
		return;
	}
	const glm::mat4 unused(1.0f); // the vertex stage's transform: the instanced shaders read the instance's
	for (const FoliageRenderer::Draw& draw : draws)
	{
		RHI::BindingSet* materialSet = draw.Material->GetBindingSet();
		::Model* model = const_cast<::Model*>(draw.Model);
		RHI::GraphicsPipeline* pipeline = pass == InstancedPass::GBuffer ? s_GBuffer.GetInstancedPipeline(draw.Material->IsCutout()) :
			pass == InstancedPass::SceneDepth ? s_ScenePass.GetInstancedDepthPipeline(fades || draw.Material->IsCutout()) : s_ScenePass.GetInstancedPipeline();
		if (!materialSet || !state.Set(pipeline, { s_Data.FrameSet.Get(), materialSet }, model->GetVertexBuffer()->GetRHIBuffer(),
			model->GetIndexBuffer()->GetRHIBuffer(), instances))
		{
			continue;
		}
		const ByteBuffer values = draw.Material->GetUniformStorageBuffer();
		PassHelpers::SetMeshDrawConstants(state.CommandList, unused, values.Data, values.Size);
		const Ref<MeshPart>& mesh = draw.Model->GetDrawMeshes()[draw.Mesh];
		PassHelpers::DrawMesh(state.CommandList, mesh->IndexCount, mesh->BaseIndex, mesh->BaseVertex, draw.InstanceCount, draw.FirstInstance);
	}
}

static bool IsMeshOutsideFrustum(const glm::vec4 planes[6], const glm::mat4& transform, const AABB& box); // (below)

// What a mesh pass draws of a model (CollectModelDraws), the pass's recorder (RecordModel) binds and draws through the RHI
struct ModelMeshDraw
{
	const MeshPart* Mesh = nullptr;
	RHI::BindingSet* MaterialSet = nullptr;  // the material's maps (a terrain's layers)
	bool Cutout = false;                     // drawn with the pass's cutout pipeline
	glm::mat4 Transform = glm::mat4(1.0f);   // the vertex stage's (a view model's marked)
	std::array<uint8_t, 64> Values = {};     // the fragment stage's (from byte 64 of the draw constants): the material's, a terrain's
	uint32_t ValuesSize = 0;
	bool Lod = false;                        // a terrain's chunk at its level of detail (Chunk)
	TerrainRenderer::ChunkDraw Chunk;
	uint32_t FirstInstance = 0;              // the prepass: the draw's previous transform
};

struct ModelDraws
{
	bool Skinned = false;
	bool Terrain = false;
	RHI::BindingSet* Bones = nullptr;
	RHI::Buffer* Vertices = nullptr;
	RHI::Buffer* Indices = nullptr;
	std::vector<ModelMeshDraw> Meshes;
};

// The meshes of a model a mesh pass draws, as RecordModel's parameters say. False: none (all culled, no bones)
static bool CollectModelDraws(Ref<::Model> model, const glm::mat4& transform, const std::vector<Ref<Material>>& materials,
	Renderer::MeshPass pass, uint32_t firstDraw, bool viewModel, const glm::vec4* cullPlanes, ModelDraws& out)
{
	using MeshPass = Renderer::MeshPass;
	out.Meshes.clear();
	// A model whose meshes are all outside the camera's frustum, or drawn instanced, draws nothing (see CullMainView): in the
	// main view's passes
	const bool mainView = pass == MeshPass::Scene || pass == MeshPass::GBuffer;
	auto drawnHere = [&](size_t draw) { return draw >= s_MeshInView.size() || (s_MeshInView[draw] && !(draw < s_MeshInstanced.size() && s_MeshInstanced[draw])); };
	if (mainView && firstDraw < s_MeshInView.size())
	{
		const size_t end = std::min(s_MeshInView.size(), (size_t)firstDraw + model->GetDrawMeshes().size());
		bool any = false;
		for (size_t draw = firstDraw; draw < end && !any; draw++)
		{
			any = drawnHere(draw);
		}
		if (!any)
		{
			return false;
		}
	}

	// Skinned models have a different vertex layout (bone IDs and weights) and shaders; their bones are the object set
	out.Skinned = model->IsSkinned();
	out.Bones = out.Skinned ? model->GetObjectBindingSet() : nullptr;
	if (out.Skinned && !out.Bones)
	{
		return false; // no bone buffer: the skinned vertices can't be placed
	}
	out.Vertices = model->GetVertexBuffer()->GetRHIBuffer();
	out.Indices = model->GetIndexBuffer()->GetRHIBuffer();

	// A terrain's chunks: the terrain pipelines, its layers' set and values in place of the material's (TerrainRenderer)
	RHI::BindingSet* terrainSet = nullptr;
	TerrainRenderer::Uniforms terrainUniforms;
	out.Terrain = !out.Skinned && TerrainRenderer::Find(model.Raw(), terrainSet, terrainUniforms);

	auto& meshes = model->GetDrawMeshes();
	for (size_t s = 0; s < meshes.size() && s < materials.size(); s++)
	{
		Ref<MeshPart> mesh = meshes[s];
		Ref<Material> material = materials[s];
		if (material->IsGlass() && !out.Skinned && !out.Terrain)
		{
			continue; // drawn after the opaque meshes and the water (see RecordGlass)
		}
		if (mainView && !drawnHere(firstDraw + s))
		{
			continue; // outside the camera's frustum (see CullMainView), or drawn instanced (RecordInstanced)
		}
		ModelMeshDraw draw;
		draw.Mesh = mesh.Raw();
		draw.Transform = mainView && firstDraw + s < s_DrawTransforms.size() ? s_DrawTransforms[firstDraw + s] : SceneData::GetMeshTransform(model, mesh, transform);
		if (cullPlanes && !out.Skinned && s_ViewOptions.FrustumCulling && IsMeshOutsideFrustum(cullPlanes, draw.Transform, mesh->BoundingBox))
		{
			continue; // outside the render texture camera's frustum (the minimap's 44 m sees few of a building's meshes)
		}
		// Set 1 (per material): the texture maps of the mesh's library material
		draw.MaterialSet = out.Terrain ? terrainSet : material->GetBindingSet();
		if (!draw.MaterialSet)
		{
			continue; // (a draw without its set is undefined behavior in Vulkan)
		}
		draw.Cutout = material->IsCutout();
		// A terrain's chunk: its level of detail for its distance from the camera (see TerrainRenderer::ChooseChunk)
		draw.Lod = out.Terrain && s_ViewOptions.TerrainLod && TerrainRenderer::ChooseChunk(model.Raw(), s, draw.Transform, draw.Chunk);
		if (viewModel)
		{
			draw.Transform[0][3] = 1.0f; // the view models' camera (the mark in Include/FrameCamera.glslh: 0 in every affine transform)
		}
		const ByteBuffer values = material->GetUniformStorageBuffer();
		if (out.Terrain)
		{
			terrainUniforms.LodTint = draw.Lod && s_ViewOptions.ShowTerrainLod ? (float)draw.Chunk.Level : -1.0f;
			draw.ValuesSize = (uint32_t)sizeof(terrainUniforms);
			std::memcpy(draw.Values.data(), &terrainUniforms, sizeof(terrainUniforms));
		}
		else
		{
			draw.ValuesSize = std::min((uint32_t)values.Size, (uint32_t)draw.Values.size());
			std::memcpy(draw.Values.data(), values.Data, draw.ValuesSize);
			if (pass == MeshPass::Scene && s_ViewOptions.ShowModelLod && model->GetDrawLod() > 0 && draw.ValuesSize >= 28)
			{
				// Show Model LOD: the material's values with a plain albedo (Include/MeshMaterial.glslh: AlbedoColor first, at the
				// block's offset 64, AlbedoTexToggle 24 bytes after it): yellow, orange, red by level
				static const glm::vec3 lodColors[::Model::MaxLods] = { glm::vec3(1.0f), glm::vec3(1.0f, 0.85f, 0.0f), glm::vec3(1.0f, 0.4f, 0.0f), glm::vec3(0.9f, 0.0f, 0.0f) };
				const float noTexture = 0.0f;
				std::memcpy(draw.Values.data(), &lodColors[std::min(model->GetDrawLod(), ::Model::MaxLods - 1)], sizeof(glm::vec3));
				std::memcpy(draw.Values.data() + 24, &noTexture, sizeof(float));
			}
		}
		// The prepass reads the mesh's previous transform per instance: the instance index picks it (see GBuffer)
		draw.FirstInstance = pass == MeshPass::GBuffer ? firstDraw + (uint32_t)s : 0;
		out.Meshes.push_back(draw);
	}
	return !out.Meshes.empty();
}

// How a mesh pass draws: its set 0 (the main view's, the water reflection's, a render texture view's), whether the model is
// a view model, the frustum planes of a render texture's view (its meshes outside them left out), the terrain whole (a
// view's CutTerrain off)
struct MeshPassDraw
{
	Renderer::MeshPass Pass = Renderer::MeshPass::Scene;
	RHI::BindingSet* FrameSet = nullptr;
	bool ViewModel = false;
	const glm::vec4* CullPlanes = nullptr;
	bool WholeTerrain = false;
	// The main view's scene pass in a frame without the prepass (SkipsPrepass), first: the depth alone; a terrain: tested, written and
	// shaded at once, its nearest chunks first
	bool Depth = false;
};

// A model into a mesh pass, through the RHI (the frame set, the material's, the bones; the prepass's previous transforms in
// slot 1). The main view's scene pass draws a cutout mesh with its usual pipeline (depth EQUAL draws only what the prepass
// kept); the passes without a prepass with their cutout pipelines, which discard the pixels the material cuts away
static void RecordModel(PassHelpers::DrawState& state, const Ref<::Model>& model, const glm::mat4& transform,
	const std::vector<Ref<Material>>& materials, uint32_t firstDraw, const MeshPassDraw& pass)
{
	using MeshPass = Renderer::MeshPass;
	static ModelDraws draws; // (its vector reused)
	if (!CollectModelDraws(model, transform, materials, pass.Pass, firstDraw, pass.ViewModel, pass.CullPlanes, draws))
	{
		return;
	}
	if (pass.Depth && draws.Terrain)
	{
		const glm::vec3 camera = s_Data.SceneData.SceneCamera.Camera.GetPosition();
		const auto distance = [&](const ModelMeshDraw& draw)
		{
			return glm::length(glm::vec3(draw.Transform * glm::vec4((draw.Mesh->BoundingBox.Min + draw.Mesh->BoundingBox.Max) * 0.5f, 1.0f)) - camera);
		};
		std::sort(draws.Meshes.begin(), draws.Meshes.end(), [&](const ModelMeshDraw& a, const ModelMeshDraw& b) { return distance(a) < distance(b); });
	}
	RHI::Buffer* previousTransforms = pass.Pass == MeshPass::GBuffer ? s_GBuffer.GetPreviousTransformBuffer() : nullptr;
	for (const ModelMeshDraw& draw : draws.Meshes)
	{
		RHI::GraphicsPipeline* pipeline = nullptr;
		switch (pass.Pass)
		{
		case MeshPass::GBuffer:
			pipeline = draws.Terrain ? s_GBuffer.GetTerrainPipeline() : s_GBuffer.GetPipeline(draws.Skinned, draw.Cutout);
			break;
		case MeshPass::Scene:
			if (pass.Depth)
			{
				pipeline = draws.Terrain ? s_ScenePass.GetDepthTestedTerrainPipeline(false) : s_ScenePass.GetDepthPipeline(draws.Skinned, draw.Cutout);
				break;
			}
			pipeline = draws.Terrain ? s_ScenePass.GetTerrainPipeline() : s_ScenePass.GetMeshPipeline(draws.Skinned);
			break;
		default:
			pipeline = draws.Terrain ? s_ScenePass.GetDepthTestedTerrainPipeline(pass.WholeTerrain) : s_ScenePass.GetDepthTestedPipeline(draws.Skinned, draw.Cutout);
			break;
		}
		const bool set = draws.Skinned ? state.Set(pipeline, { pass.FrameSet, draw.MaterialSet, draws.Bones }, draws.Vertices, draws.Indices, previousTransforms) :
			state.Set(pipeline, { pass.FrameSet, draw.MaterialSet }, draws.Vertices, draws.Indices, previousTransforms);
		if (!set)
		{
			continue;
		}
		PassHelpers::SetMeshDrawConstants(state.CommandList, draw.Transform, draw.Values.data(), draw.ValuesSize);
		if (draw.Lod)
		{
			PassHelpers::DrawMesh(state.CommandList, draw.Chunk.Surface.IndexCount, draw.Chunk.Surface.BaseIndex, draw.Mesh->BaseVertex, 1, draw.FirstInstance);
			if (draw.Chunk.Skirt.IndexCount > 0)
			{
				PassHelpers::DrawMesh(state.CommandList, draw.Chunk.Skirt.IndexCount, draw.Chunk.Skirt.BaseIndex, draw.Mesh->BaseVertex, 1, draw.FirstInstance);
			}
			continue;
		}
		PassHelpers::DrawMesh(state.CommandList, draw.Mesh->IndexCount, draw.Mesh->BaseIndex, draw.Mesh->BaseVertex, 1, draw.FirstInstance);
	}
}

// A submitted model into one of the main view's passes
static void RecordModel(PassHelpers::DrawState& state, const SubmittedModel& submitted, Renderer::MeshPass pass, bool viewModel = false, bool depth = false)
{
	MeshPassDraw draw;
	draw.Pass = pass;
	draw.FrameSet = s_Data.FrameSet.Get();
	draw.ViewModel = viewModel;
	draw.Depth = depth;
	RecordModel(state, submitted.Model, submitted.Transform, submitted.Materials, submitted.FirstDraw, draw);
}

static constexpr float GlassShadowFrostSpread = 3.0f; // fully frosted glass: the filter of a tinted shadow's edge is this much wider, plus 1

// The Shadows block of the mesh shaders (set 0, binding 7, std140: s_FrameConstants.Shadows). Written right after the cascades are computed
// (see RecordShadowPasses), still before the frame is submitted, so the shaders use this frame's cascades.
static void WriteShadowUniforms()
{
	struct ShadowsUB
	{
		glm::mat4 CascadeViewProjection[ShadowCascadeCount];
		glm::vec4 CascadeSplits;
		glm::vec4 CascadeTexelSizes;
		glm::vec3 CameraForward;
		float ShadowsEnabled;
		float NormalBias;
		float Softness;
		float ShowCascades;
		float ShadowMapTexelSize;
		glm::mat4 SpotShadowViewProjection[MaxShadowedSpotLights];
		glm::vec4 PointShadowDepthParams[MaxShadowedPointLights]; // xy used
		glm::vec4 SpotShadowTanHalfFov[MaxShadowedSpotLights / 4]; // four slots each
		glm::vec4 LocalShadowParams; // normal bias, softness, 1 / spot resolution, 1 / point resolution
		glm::vec4 ShadowDebug;       // Shadows Only: x = 1 sun, 2 point, 3 spot, 4 light off (0: normal view); y = index in the packed lights;
		                             // z = debug view: 1 the direct light only, 2 the indirect light only, 3 diffuse surface shading
		glm::vec4 GlassShadowParams; // x = 1: tinted glass is drawn this frame; y = how far frost spreads a shadow's edge
	};
	static_assert(sizeof(ShadowsUB) == ShadowsUBSize, "std140 layout mismatch with the Shadows block of the PBR shaders");
	static_assert(MaxShadowedSpotLights == 8 && MaxShadowedPointLights == 4, "the Shadows block of the PBR shaders has 8 and 4 slots");

	ShadowsUB ub = {};
	glm::mat4 cameraTransform = glm::inverse(s_Data.SceneData.SceneCamera.Camera.GetViewMatrix());
	for (uint32_t i = 0; i < ShadowCascadeCount; i++)
	{
		ub.CascadeViewProjection[i] = s_ShadowCascades[i].ViewProjection;
		ub.CascadeSplits[i] = s_ShadowCascades[i].SplitDistance;
		ub.CascadeTexelSizes[i] = s_ShadowCascades[i].TexelWorldSize;
	}
	ub.CameraForward = -glm::normalize(glm::vec3(cameraTransform[2]));
	ub.ShadowsEnabled = s_ShadowsRendered ? 1.0f : 0.0f;
	ub.NormalBias = s_RenderSettings.Shadows.NormalBias;
	ub.Softness = s_RenderSettings.Shadows.Softness;
	ub.ShowCascades = s_ViewOptions.ShowCascades ? 1.0f : 0.0f;
	ub.ShadowMapTexelSize = s_ShadowMap.IsValid() ? 1.0f / (float)s_ShadowMap.GetResolution() : 0.0f;

	for (uint32_t slot = 0; slot < s_LocalShadowSlots.SpotCount; slot++)
	{
		const SpotLight& light = s_Lights.SpotLights[s_LocalShadowSlots.SpotLight[slot]];
		ub.SpotShadowViewProjection[slot] = s_LocalShadowSlots.SpotViewProjection[slot];
		ub.SpotShadowTanHalfFov[slot / 4][slot % 4] = std::tan(glm::radians(GetSpotShadowFieldOfView(light.OuterAngle) * 0.5f));
	}
	for (uint32_t slot = 0; slot < s_LocalShadowSlots.PointCount; slot++)
	{
		const PointLight& light = s_Lights.PointLights[s_LocalShadowSlots.PointLight[slot]];
		ub.PointShadowDepthParams[slot] = glm::vec4(GetPointShadowDepthParams(light.Range), 0.0f, 0.0f);
	}
	// Shadows Only: the selected light, by its index among the packed lights (Pack leaves out the lights that are off)
	int shadowsOnlyIndex = 0;
	const SceneData::LightKind shadowsOnlyKind = GetShadowsOnlyLight(shadowsOnlyIndex);
	if (s_ViewOptions.ShadowsOnly && shadowsOnlyKind != SceneData::LightKind::None)
	{
		if (shadowsOnlyKind == SceneData::LightKind::Sun)
		{
			ub.ShadowDebug = glm::vec4(s_Lights.Sun.Enabled ? 1.0f : 4.0f, 0.0f, 0.0f, 0.0f);
		}
		else
		{
			const bool point = shadowsOnlyKind == SceneData::LightKind::Point;
			int packedIndex = 0;
			bool enabled = false;
			for (int i = 0; i <= shadowsOnlyIndex; i++)
			{
				bool on = point ? s_Lights.PointLights[i].Enabled : s_Lights.SpotLights[i].Enabled;
				if (i == shadowsOnlyIndex)
				{
					enabled = on;
				}
				else if (on)
				{
					packedIndex++;
				}
			}
			ub.ShadowDebug = glm::vec4(enabled ? (point ? 2.0f : 3.0f) : 4.0f, (float)packedIndex, 0.0f, 0.0f);
		}
	}
	ub.ShadowDebug.z = s_ViewOptions.DebugView >= DebugViewDirectLight && s_ViewOptions.DebugView <= DebugViewReflectionOcclusion ? (float)(s_ViewOptions.DebugView - DebugViewDirectLight + 1) : 0.0f;
	if (s_ViewOptions.DebugView >= DebugViewAO && s_ViewOptions.DebugView <= DebugViewAORaw)
	{
		ub.ShadowDebug.z = 6.0f; // the AO image: which of its steps it holds is the ambient occlusion's matter (see its Record)
	}
	if (s_ViewOptions.DebugView == DebugViewShadowTransmittance)
	{
		ub.ShadowDebug.z = 8.0f;
	}
	if (s_ViewOptions.DebugView == DebugViewHaze)
	{
		ub.ShadowDebug.z = 9.0f; // the distance haze's amount (Include/Haze.glslh)
	}
	if (s_ViewOptions.DebugView == DebugViewLightGrid)
	{
		ub.ShadowDebug.z = 10.0f; // the lights per light grid cell (LightGridDebugColor in Include/PBRCommon.glslh)
	}
	// Tinted glass: its maps are drawn this frame (they are full size from the frame after it was first seen)
	ub.GlassShadowParams = glm::vec4(s_FrameHasTintedGlass && s_ShadowGlass.IsFullSize() ? 1.0f : 0.0f, GlassShadowFrostSpread, 0.0f, 0.0f);
	ub.LocalShadowParams = glm::vec4(s_RenderSettings.LocalShadows.NormalBias, s_RenderSettings.LocalShadows.Softness,
		s_SpotShadowMaps.IsValid() ? 1.0f / (float)s_SpotShadowMaps.GetResolution() : 0.0f,
		s_PointShadowMaps.IsValid() ? 1.0f / (float)s_PointShadowMaps.GetResolution() : 0.0f);

	WriteFrameConstants(s_FrameConstants.Shadows, &ub, sizeof(ub));
}

// The six planes of a view-projection's clip volume (Gribb and Hartmann: from the rows of the matrix), as (normal,
// distance) with the normals inwards: a point p is inside where dot(normal, p) + distance >= 0 for all six. The near plane
// is the one of a -1..1 depth range (the camera's projection); for a 0..1 one (the shadow maps') it lies a little further
// back, which only keeps a few more boxes.
static void GetFrustumPlanes(const glm::mat4& viewProjection, glm::vec4 planes[6])
{
	const glm::mat4 rows = glm::transpose(viewProjection);
	planes[0] = rows[3] + rows[0];
	planes[1] = rows[3] - rows[0];
	planes[2] = rows[3] + rows[1];
	planes[3] = rows[3] - rows[1];
	planes[4] = rows[3] + rows[2];
	planes[5] = rows[3] - rows[2];
}

// A box in the world (center, half size along the world's axes) is entirely behind one of the planes: nothing of it can
// be seen. A box outside the frustum but across its corner passes (it is behind no single plane).
static bool IsBoxOutsideFrustum(const glm::vec4 planes[6], const glm::vec3& center, const glm::vec3& half)
{
	for (int p = 0; p < 6; p++)
	{
		const glm::vec3 normal(planes[p]);
		if (glm::dot(normal, center) + planes[p].w + glm::dot(glm::abs(normal), half) < 0.0f)
		{
			return true;
		}
	}
	return false;
}

static bool s_TintedGlassWanted = false; // seen this frame: the maps grow before the next frame is recorded

// The boxes of the submitted models in the world. A skinned model's bones move its vertices out of its meshes' boxes (the
// bind pose): its box is the one around its vertices as they are drawn now (Model::GetPosedBounds).
static void ComputeShadowCasterBounds(glm::vec3& totalMin, glm::vec3& totalMax)
{
	totalMin = glm::vec3(std::numeric_limits<float>::max());
	totalMax = glm::vec3(-std::numeric_limits<float>::max());
	s_ShadowCasterBounds.clear();
	s_FrameHasTintedGlass = false;
	for (const SubmittedModel& submitted : s_SubmittedModels)
	{
		if (!submitted.Model->IsSkinned()) // on a skinned model glass is drawn as opaque
		{
			for (const Ref<Material>& material : submitted.Materials)
			{
				s_FrameHasTintedGlass = s_FrameHasTintedGlass || (material->IsGlass() && material->GetGlassShadowMode() == Material::GlassShadowMode::Tinted);
			}
		}
		glm::vec3 modelMin(std::numeric_limits<float>::max());
		glm::vec3 modelMax(-std::numeric_limits<float>::max());
		AABB posedBox;
		const bool posed = submitted.Model->IsSkinned() && submitted.Model->GetPosedBounds(posedBox);
		const auto& meshes = submitted.Model->GetDrawMeshes();
		for (size_t s = 0; s < meshes.size(); s++)
		{
			// The box around the turned box: its half size is each axis' share of the mesh's (the same as from its 8 corners)
			const glm::mat4& transform = s_DrawTransforms[submitted.FirstDraw + s];
			const AABB& box = posed && meshes[s]->IsRigged ? posedBox : meshes[s]->BoundingBox;
			const glm::vec3 half = glm::abs(box.Max - box.Min) * 0.5f;
			const glm::vec3 center = glm::vec3(transform * glm::vec4((box.Min + box.Max) * 0.5f, 1.0f));
			const glm::vec3 worldHalf = glm::abs(glm::vec3(transform[0])) * half.x + glm::abs(glm::vec3(transform[1])) * half.y + glm::abs(glm::vec3(transform[2])) * half.z;
			modelMin = glm::min(modelMin, center - worldHalf);
			modelMax = glm::max(modelMax, center + worldHalf);
		}
		s_ShadowCasterBounds.push_back({ modelMin, modelMax });
		totalMin = glm::min(totalMin, modelMin);
		totalMax = glm::max(totalMax, modelMax);
	}
	s_ShadowCasterBoundsMin = totalMin;
	s_ShadowCasterBoundsMax = totalMax;
	s_TintedGlassWanted = s_TintedGlassWanted || s_FrameHasTintedGlass;
}

// A shadow pass's draws, through the RHI (docs/rendering/RHI_Plan.html, R3.2): the depth bias of the pass's pipelines,
// and the draws' state (PassHelpers::DrawState)
struct ShadowPass : PassHelpers::DrawState
{
	float DepthBias = 0.0f;
	float SlopeBias = 0.0f;

	// The viewport over a map's layer of this resolution
	void Reset(uint32_t resolution, float depthBias, float slopeBias)
	{
		DrawState::Reset(resolution, resolution);
		DepthBias = depthBias;
		SlopeBias = slopeBias;
	}

	bool Set(ShadowPipeline& pipeline, std::initializer_list<RHI::BindingSet*> sets, RHI::Buffer* vertices, RHI::Buffer* indices,
		RHI::Buffer* instances = nullptr)
	{
		return DrawState::Set(pipeline.Get(DepthBias, SlopeBias), sets, vertices, indices, instances);
	}
};

// Starts a depth-only pass into one layer of a shadow map (cleared to the far plane), its draws with this depth bias
static void BeginShadowPass(ShadowPass& pass, const ShadowMap& shadowMap, uint32_t layer, float depthBias, float slopeBias)
{
	shadowMap.BeginPass(pass.CommandList, layer);
	pass.Reset(shadowMap.GetResolution(), depthBias, slopeBias);
}

// Whether a mesh's box, turned with the mesh into the world, is outside a frustum: the box's center moved with the mesh,
// its half size along each world axis
static bool IsMeshOutsideFrustum(const glm::vec4 planes[6], const glm::mat4& transform, const AABB& box)
{
	const glm::vec3 center = glm::vec3(transform * glm::vec4((box.Min + box.Max) * 0.5f, 1.0f));
	const glm::vec3 localHalf = (box.Max - box.Min) * 0.5f;
	const glm::vec3 half = glm::abs(glm::vec3(transform[0])) * localHalf.x + glm::abs(glm::vec3(transform[1])) * localHalf.y +
		glm::abs(glm::vec3(transform[2])) * localHalf.z;
	return IsBoxOutsideFrustum(planes, center, half);
}

// Half the diagonal of a mesh's box, in the world
static float GetMeshRadius(const glm::mat4& transform, const AABB& box)
{
	const glm::vec3 half = (box.Max - box.Min) * 0.5f;
	return glm::length(glm::vec3(glm::length(glm::vec3(transform[0])) * half.x, glm::length(glm::vec3(transform[1])) * half.y,
		glm::length(glm::vec3(transform[2])) * half.z));
}

// Draws the submitted models into the current shadow pass: the models whose bounds are in the pass's view, and of those
// the meshes whose boxes are (as for the main view, see CullMainView: a terrain is one model of many chunks, and a
// cascade sees few of them; the sun's cascades reach back behind every caster, so a caster outside the camera's view
// still casts into it). With a light sphere (center, radius), only the models whose bounds reach into it: a spot or point
// light can't shadow anything beyond its range. Returns the number of models drawn.
// The foliage's copies into a shadow map (FoliageRenderer::CollectShadowDraws: the cells in its view, within the
// foliage's shadow distance of the camera), instanced as in the main view: the leaves' holes let the light through
static void DrawFoliageShadowCasters(ShadowPass& pass, const glm::mat4& viewProjection, const glm::vec4 planes[6], const glm::vec3* lightCenter,
	float lightRadius, float smallest)
{
	RHI::Buffer* instances = FoliageRenderer::GetInstanceBuffer();
	if (!s_ViewOptions.Foliage || !FoliageRenderer::HasCopies() || !instances || !s_ShadowPipelineInstanced.IsValid())
	{
		return;
	}
	static std::vector<FoliageRenderer::Draw> draws;
	FoliageRenderer::CollectShadowDraws(planes, s_Data.SceneData.SceneCamera.Camera.GetPosition(), draws, lightCenter, lightRadius, smallest);
	for (const FoliageRenderer::Draw& draw : draws)
	{
		RHI::BindingSet* materialSet = draw.Material->IsCutout() ? draw.Material->GetBindingSet() : nullptr;
		const bool cutout = materialSet && s_ShadowPipelineInstancedCutout.IsValid();
		::Model* model = const_cast<::Model*>(draw.Model);
		RHI::Buffer* vertices = model->GetVertexBuffer()->GetRHIBuffer();
		RHI::Buffer* indices = model->GetIndexBuffer()->GetRHIBuffer();
		const bool set = cutout ? pass.Set(s_ShadowPipelineInstancedCutout, { s_Data.FrameSet.Get(), materialSet }, vertices, indices, instances) :
			pass.Set(s_ShadowPipelineInstanced, {}, vertices, indices, instances);
		if (!set)
		{
			continue;
		}
		if (cutout)
		{
			const ByteBuffer values = draw.Material->GetUniformStorageBuffer();
			PassHelpers::SetMeshDrawConstants(pass.CommandList, viewProjection, values.Data, values.Size);
		}
		else
		{
			const glm::mat4 identity(1.0f);
			PassHelpers::SetMeshDrawConstants(pass.CommandList, viewProjection, &identity, sizeof(identity));
		}
		const Ref<MeshPart>& mesh = draw.Model->GetDrawMeshes()[draw.Mesh];
		PassHelpers::DrawMesh(pass.CommandList, mesh->IndexCount, mesh->BaseIndex, mesh->BaseVertex, draw.InstanceCount, draw.FirstInstance);
	}
}

// leastLod: the models at this level of detail at least; smallest: the meshes whose box's half diagonal is under it (meters)
// left out, and the skinned models whose box's is
static uint32_t DrawShadowCasters(ShadowPass& pass, const glm::mat4& viewProjection, const glm::vec3* lightCenter = nullptr, float lightRadius = 0.0f,
	uint32_t leastLod = 0, float smallest = 0.0f)
{
	glm::vec4 planes[6];
	GetFrustumPlanes(viewProjection, planes);
	uint32_t drawn = 0;
	for (size_t m = 0; m < s_SubmittedModels.size(); m++)
	{
		if (!s_SubmittedModels[m].CastShadows)
		{
			continue;
		}
		if (lightCenter)
		{
			// Distance from the light to the nearest point of the model's bounds
			const glm::vec3 nearest = glm::clamp(*lightCenter, s_ShadowCasterBounds[m].first, s_ShadowCasterBounds[m].second);
			if (glm::length(nearest - *lightCenter) > lightRadius)
			{
				continue;
			}
		}

		Ref<::Model> model = s_SubmittedModels[m].Model;
		const bool skinned = model->IsSkinned();
		// The model's box (a skinned model's looser: ComputeShadowCasterBounds); then each mesh's, not a skinned model's
		if (s_ViewOptions.FrustumCulling)
		{
			const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
			if (IsBoxOutsideFrustum(planes, (boundsMin + boundsMax) * 0.5f, (boundsMax - boundsMin) * 0.5f) ||
				(skinned && glm::length(boundsMax - boundsMin) * 0.5f < smallest))
			{
				continue;
			}
		}
		ShadowPipeline& opaquePipeline = skinned ? s_ShadowPipelineAnim : s_ShadowPipeline;
		ShadowPipeline& cutoutPipeline = skinned ? s_ShadowPipelineAnimCutout : s_ShadowPipelineCutout;
		RHI::BindingSet* bones = skinned ? model->GetObjectBindingSet() : nullptr;
		if (skinned && !bones)
		{
			continue; // no bone buffer: the skinned vertices can't be placed
		}
		RHI::Buffer* vertices = model->GetVertexBuffer()->GetRHIBuffer();
		RHI::Buffer* indices = model->GetIndexBuffer()->GetRHIBuffer();

		const CoarserLod coarser(s_SubmittedModels[m], leastLod);
		const auto& meshes = model->GetDrawMeshes();
		const auto& materials = coarser.GetMaterials();
		for (size_t s = 0; s < meshes.size(); s++)
		{
			const Ref<MeshPart>& mesh = meshes[s];
			// Glass lets the light through (tinted glass has passes of its own: RecordGlassShadowLayer), unless its material
			// says it casts a full shadow (as an opaque mesh would)
			if (!skinned && s < materials.size() && materials[s]->IsGlass() && materials[s]->GetGlassShadowMode() != Material::GlassShadowMode::Full)
			{
				continue;
			}
			const glm::mat4 meshTransform = SceneData::GetMeshTransform(model, mesh, s_SubmittedModels[m].Transform);
			if (!skinned && s_ViewOptions.FrustumCulling && (IsMeshOutsideFrustum(planes, meshTransform, mesh->BoundingBox) ||
				(smallest > 0.0f && GetMeshRadius(meshTransform, mesh->BoundingBox) < smallest)))
			{
				continue;
			}
			// A cutout material: its holes let the light through. Its pipeline has the frame set (the material entries,
			// the samplers), the material's maps and values as in the scene pass, and the bones as set 2
			Ref<Material> material = s < materials.size() ? materials[s] : Ref<Material>();
			RHI::BindingSet* materialSet = material && material->IsCutout() ? material->GetBindingSet() : nullptr;
			const bool cutout = materialSet && cutoutPipeline.IsValid();
			bool set = false;
			if (cutout)
			{
				set = skinned ? pass.Set(cutoutPipeline, { s_Data.FrameSet.Get(), materialSet, bones }, vertices, indices) :
					pass.Set(cutoutPipeline, { s_Data.FrameSet.Get(), materialSet }, vertices, indices);
			}
			else
			{
				set = skinned ? pass.Set(opaquePipeline, { bones }, vertices, indices) : pass.Set(opaquePipeline, {}, vertices, indices);
			}
			if (!set)
			{
				continue;
			}
			if (cutout)
			{
				const ByteBuffer values = material->GetUniformStorageBuffer();
				PassHelpers::SetMeshDrawConstants(pass.CommandList, viewProjection * meshTransform, values.Data, values.Size);
			}
			else
			{
				PassHelpers::SetMeshDrawConstants(pass.CommandList, viewProjection, &meshTransform, sizeof(meshTransform));
			}
			// A terrain's chunk: the level the camera's view has, so the shadows fall on the ground that is drawn
			TerrainRenderer::ChunkDraw chunk;
			if (!skinned && s_ViewOptions.TerrainLod && TerrainRenderer::ChooseChunk(model.Raw(), s, meshTransform, chunk))
			{
				PassHelpers::DrawMesh(pass.CommandList, chunk.Surface.IndexCount, chunk.Surface.BaseIndex, mesh->BaseVertex);
				if (chunk.Skirt.IndexCount > 0)
				{
					PassHelpers::DrawMesh(pass.CommandList, chunk.Skirt.IndexCount, chunk.Skirt.BaseIndex, mesh->BaseVertex);
				}
				continue;
			}
			PassHelpers::DrawMesh(pass.CommandList, mesh->IndexCount, mesh->BaseIndex, mesh->BaseVertex);
		}
		drawn++;
	}
	DrawFoliageShadowCasters(pass, viewProjection, planes, lightCenter, lightRadius, smallest);
	return drawn;
}

// Draws the tinted glass into the current pass of a glass map: its nearest depth, or its transmittance (light: towards the
// light, w = 0, or its position, w = 1). Culled as DrawShadowCasters does.
static void DrawTintedGlass(ShadowPass& pass, const glm::mat4& viewProjection, const glm::vec4& light, bool transmittance,
	const glm::vec3* lightCenter, float lightRadius)
{
	glm::vec4 planes[6];
	GetFrustumPlanes(viewProjection, planes);
	ShadowPipeline& pipeline = transmittance ? s_GlassTransmittancePipeline : s_ShadowPipeline;
	for (size_t m = 0; m < s_SubmittedModels.size(); m++)
	{
		Ref<::Model> model = s_SubmittedModels[m].Model;
		if (model->IsSkinned() || !s_SubmittedModels[m].CastShadows)
		{
			continue; // (a skinned model's glass is drawn as opaque)
		}
		const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
		if (lightCenter && glm::length(glm::clamp(*lightCenter, boundsMin, boundsMax) - *lightCenter) > lightRadius)
		{
			continue;
		}
		if (s_ViewOptions.FrustumCulling && IsBoxOutsideFrustum(planes, (boundsMin + boundsMax) * 0.5f, (boundsMax - boundsMin) * 0.5f))
		{
			continue;
		}
		const auto& meshes = model->GetDrawMeshes();
		const auto& materials = s_SubmittedModels[m].Materials;
		for (size_t s = 0; s < meshes.size() && s < materials.size(); s++)
		{
			Ref<Material> material = materials[s];
			if (!material->IsGlass() || material->GetGlassShadowMode() != Material::GlassShadowMode::Tinted)
			{
				continue;
			}
			RHI::BindingSet* materialSet = transmittance ? material->GetBindingSet() : nullptr;
			if (transmittance && !materialSet)
			{
				continue;
			}
			RHI::Buffer* vertices = model->GetVertexBuffer()->GetRHIBuffer();
			RHI::Buffer* indices = model->GetIndexBuffer()->GetRHIBuffer();
			const bool set = transmittance ? pass.Set(pipeline, { s_Data.FrameSet.Get(), materialSet }, vertices, indices) :
				pass.Set(pipeline, {}, vertices, indices);
			if (!set)
			{
				continue;
			}
			const Ref<MeshPart>& mesh = meshes[s];
			const glm::mat4 meshTransform = SceneData::GetMeshTransform(model, mesh, s_SubmittedModels[m].Transform);
			if (transmittance)
			{
				struct GlassConstants
				{
					glm::vec4 Light;
					float MaterialIndex;
					float AlbedoMap;
				} glass = { glm::inverse(meshTransform) * light, material->Get<float>("u_MaterialUniforms.MaterialIndex"), material->Get<float>("u_MaterialUniforms.AlbedoTexToggle") };
				PassHelpers::SetMeshDrawConstants(pass.CommandList, viewProjection * meshTransform, &glass, sizeof(glass));
			}
			else
			{
				PassHelpers::SetMeshDrawConstants(pass.CommandList, viewProjection, &meshTransform, sizeof(meshTransform));
			}
			PassHelpers::DrawMesh(pass.CommandList, mesh->IndexCount, mesh->BaseIndex, mesh->BaseVertex);
		}
	}
}

// One layer of a glass map, after the layer of the shadow map beside it (casters): two render passes, only in a frame with
// tinted glass
static void RecordGlassShadowLayer(ShadowPass& pass, const GlassShadowMap& map, const ShadowMap& casters, uint32_t layer,
	const glm::mat4& viewProjection, const glm::vec4& light, float depthBias, float slopeBias, const glm::vec3* lightCenter = nullptr, float lightRadius = 0.0f)
{
	if (!s_FrameHasTintedGlass || !map.IsFullSize() || !s_GlassTransmittancePipeline.IsValid())
	{
		return;
	}
	// The nearest glass, with the same bias as the casters: a pane doesn't tint itself
	BeginShadowPass(pass, map.GetNearestGlass(), layer, depthBias, slopeBias);
	DrawTintedGlass(pass, viewProjection, light, false, lightCenter, lightRadius);
	map.GetNearestGlass().EndPass(pass.CommandList, layer);

	// The transmittance, tested against the casters' depth (no bias: it isn't written)
	map.BeginTransmittancePass(pass.CommandList, casters, layer);
	pass.Reset(map.GetResolution(), 0.0f, 0.0f);
	DrawTintedGlass(pass, viewProjection, light, true, lightCenter, lightRadius);
	map.EndTransmittancePass(pass.CommandList, casters, layer);
}

// The shadow map cascades of the sun (see Shadows.h), recorded at the start of the frame, before the geometry
// pass that samples them. Every submitted model casts; the grid and the skybox don't.
// Some cascades are kept for a frame or two: their layers and their matrices stay as they were drawn.
// The farthest cascade is drawn every other frame (the speed PR, 2026-12-07: in the shooter's base it had most of the sun's
// shadow draws, 900 of 1200, and half its time). On a phone's quality levels (RenderSettings::ShadowsInTurn) the nearest one is
// drawn every frame and the three others in turn: the second and the third every third frame, the farthest every sixth. Most of
// their cost is vertices, which a phone's GPU has less speed for. Not kept when the sun or the shadow settings changed, or when the cascade moved more
// than an eighth of its width (the camera turned fast or jumped), or when something moves fast where it is used (a racing car:
// its shadow would lie behind it and jump, two frames long and then right again).
struct KeptCascade
{
	ShadowCascade Cascade; // as last drawn
	uint32_t Age = 0;      // frames since then, this one included; 0: nothing to keep
};
static std::array<KeptCascade, ShadowCascadeCount> s_KeptCascades;
static glm::vec3 s_KeptCascadesSun = glm::vec3(0.0f); // what they were drawn with
static ShadowSettings s_KeptCascadesSettings;
static uint32_t s_KeptCascadesResolution = 0;
static constexpr float KeptCascadeDrift = 0.25f; // of the map's clip space (-1 to 1): an eighth of its width

static constexpr float FastCasterStep = 0.1f; // meters in one frame, and at least FastCasterTexels: a guard who walks is slower
static constexpr float FastCasterTexels = 2.0f;

// The casters that move fast in this frame, as they are seen from the camera: their boxes, and how far in front of it
struct FastCaster
{
	glm::vec3 Center, HalfSize;
	float Step; // in this frame
	float Depth;
};
static std::vector<FastCaster> s_FastCasters;

static void FindFastCasters(const glm::vec3& cameraPosition, const glm::vec3& cameraForward)
{
	s_FastCasters.clear();
	for (size_t m = 0; m < s_SubmittedModels.size(); m++)
	{
		const size_t draw = s_SubmittedModels[m].FirstDraw;
		if (!s_SubmittedModels[m].CastShadows || draw >= s_DrawTransforms.size() || draw >= s_PreviousDrawTransforms.size())
		{
			continue;
		}
		const glm::vec3 step = glm::vec3(s_DrawTransforms[draw][3] - s_PreviousDrawTransforms[draw][3]);
		if (glm::dot(step, step) > FastCasterStep * FastCasterStep)
		{
			const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
			const glm::vec3 center = (boundsMin + boundsMax) * 0.5f;
			s_FastCasters.push_back({ center, (boundsMax - boundsMin) * 0.5f, glm::length(step), glm::dot(center - cameraPosition, cameraForward) });
		}
	}
}

// A fast caster's shadow falls where the cascade is used: in the cascade's view, and its depth (the shadow up to the box's
// size beside it) among those the cascade is for
static bool HasFastCaster(uint32_t cascade, const ShadowCascade& fresh)
{
	glm::vec4 planes[6];
	GetFrustumPlanes(fresh.ViewProjection, planes);
	const float nearest = cascade == 0 ? 0.0f : s_ShadowCascades[cascade - 1].SplitDistance;
	return std::any_of(s_FastCasters.begin(), s_FastCasters.end(), [&](const FastCaster& caster)
	{
		const float reach = 2.0f * glm::length(caster.HalfSize);
		return caster.Step > fresh.TexelWorldSize * FastCasterTexels && caster.Depth + reach > nearest && caster.Depth - reach < fresh.SplitDistance &&
			!IsBoxOutsideFrustum(planes, caster.Center, caster.HalfSize);
	});
}

static void ForgetKeptCascades()
{
	s_KeptCascades.fill(KeptCascade());
}

static bool KeepsCascade(uint32_t cascade, const ShadowCascade& fresh)
{
	const KeptCascade& kept = s_KeptCascades[cascade];
	// How long a cascade is good for: until its next turn
	static constexpr uint32_t turns[ShadowCascadeCount] = { 1, 3, 3, 6 };
	const bool farthest = cascade == ShadowCascadeCount - 1;
	const uint32_t frames = s_RenderSettings.ShadowsInTurn ? turns[cascade] : (farthest ? 2 : 1);
	if (kept.Age == 0 || kept.Age >= frames)
	{
		return false;
	}
	if (HasFastCaster(cascade, fresh))
	{
		return false;
	}
	// The fresh cascade's middle, seen through the kept one
	const glm::vec4 middle = glm::inverse(fresh.ViewProjection) * glm::vec4(0.0f, 0.0f, 0.5f, 1.0f);
	const glm::vec4 inKept = kept.Cascade.ViewProjection * (middle / middle.w);
	return std::abs(inKept.x) < KeptCascadeDrift && std::abs(inKept.y) < KeptCascadeDrift;
}

// Forgets all of them when they were drawn with another sun or other settings
static void CheckKeptCascades(const glm::vec3& sun)
{
	const ShadowSettings& settings = s_RenderSettings.Shadows;
	const ShadowSettings& kept = s_KeptCascadesSettings;
	if (sun != s_KeptCascadesSun || s_ShadowMap.GetResolution() != s_KeptCascadesResolution || settings.Distance != kept.Distance ||
		settings.Resolution != kept.Resolution || settings.SplitLambda != kept.SplitLambda || settings.DepthBias != kept.DepthBias ||
		settings.SlopeBias != kept.SlopeBias)
	{
		ForgetKeptCascades();
		s_KeptCascadesSun = sun;
		s_KeptCascadesSettings = settings;
		s_KeptCascadesResolution = s_ShadowMap.GetResolution();
	}
}

static void RecordShadowPasses(RHI::CommandList* commandList, const glm::vec3& boundsMin, const glm::vec3& boundsMax)
{
	s_ShadowsRendered = false;
	if (!s_ShadowMap.IsValid() || !s_Lights.Sun.Enabled || !s_Lights.Sun.CastShadows || s_Lights.Sun.Intensity <= 0.0f ||
		!s_ShadowPipeline.IsValid() || !s_ShadowPipelineAnim.IsValid())
	{
		ForgetKeptCascades();
		WriteShadowUniforms(); // shadows off
		return;
	}

	// The camera's view: position, direction and the rays through the 4 corners of the viewport
	::Camera& camera = s_Data.SceneData.SceneCamera.Camera;
	glm::mat4 view = camera.GetViewMatrix();
	glm::mat4 cameraTransform = glm::inverse(view);
	glm::mat4 inverseViewProjection = glm::inverse(camera.GetProjectionMatrix() * view);
	glm::vec3 cameraPosition = glm::vec3(cameraTransform[3]);
	glm::vec3 cameraForward = -glm::normalize(glm::vec3(cameraTransform[2]));
	std::array<glm::vec3, 4> cornerRays;
	for (int c = 0; c < 4; c++)
	{
		glm::vec4 p = inverseViewProjection * glm::vec4((c & 1) ? 1.0f : -1.0f, (c & 2) ? 1.0f : -1.0f, 0.5f, 1.0f);
		cornerRays[c] = glm::normalize(glm::vec3(p) / p.w - cameraPosition);
	}
	if (glm::any(glm::isnan(cameraPosition)) || glm::any(glm::isnan(cornerRays[0])))
	{
		ForgetKeptCascades();
		WriteShadowUniforms(); // the camera has no valid matrices yet (first frame): no shadows
		return;
	}

	ComputeShadowCascades(cameraPosition, cameraForward, cornerRays, camera.GetPerspectiveNearClip(), s_RenderSettings.Shadows, s_Lights.Sun.GetDirection(),
		boundsMin, boundsMax, s_ShadowCascades);
	CheckKeptCascades(s_Lights.Sun.GetDirection());
	FindFastCasters(cameraPosition, cameraForward);
	std::array<bool, ShadowCascadeCount> keeps = {};
	// In turn: the one kept longest is next, and the others stay (in the first frames, and after a jump, more are drawn)
	for (uint32_t cascade = 0; cascade < ShadowCascadeCount; cascade++)
	{
		KeptCascade& kept = s_KeptCascades[cascade];
		keeps[cascade] = KeepsCascade(cascade, s_ShadowCascades[cascade]);
		if (keeps[cascade])
		{
			s_ShadowCascades[cascade] = kept.Cascade; // its layer as it was drawn (the shaders read this matrix)
			kept.Age++;
			continue;
		}
		// (drawn below. Before its turn, the first time or after a jump, the three are drawn in one frame and would stay in
		// step: each is given its own place in the turn)
		const bool early = s_RenderSettings.ShadowsInTurn && cascade > 0 && kept.Age < ShadowCascadeCount - 1;
		kept.Cascade = s_ShadowCascades[cascade];
		kept.Age = early ? cascade : 1;
	}

	Profiler::Scope sunScope(commandList, "Sun Shadows", "The sun's shadow map: the scene's depth seen from the sun, one cascade "
		"at a time (each covers a farther part of the view, at a lower density). Depth only, no color: the meshes' "
		"fragment shaders do almost nothing, so the cost is mostly vertices.");
	ShadowPass pass;
	pass.CommandList = commandList;
	const float depthBias = s_RenderSettings.Shadows.DepthBias, slopeBias = s_RenderSettings.Shadows.SlopeBias;
	for (uint32_t cascade = 0; cascade < ShadowCascadeCount; cascade++)
	{
		if (keeps[cascade])
		{
			continue;
		}
		Profiler::Scope cascadeScope(commandList, "Cascade " + std::to_string(cascade), "One layer of the sun's shadow map: every "
			"shadow caster in the cascade's view drawn from the sun into it, with the cascade's light view and projection.");
		BeginShadowPass(pass, s_ShadowMap, cascade, depthBias, slopeBias);
		DrawShadowCasters(pass, s_ShadowCascades[cascade].ViewProjection, nullptr, 0.0f, CascadeModelLods[cascade] + s_RenderSettings.ShadowModelLod,
			s_ShadowCascades[cascade].TexelWorldSize * (cascade >= ShadowCascadeCount / 2 ? std::max(s_RenderSettings.LeastFarCaster, LeastCasterTexels) : LeastCasterTexels));
		s_ShadowMap.EndPass(commandList, cascade);
		RecordGlassShadowLayer(pass, s_ShadowGlass, s_ShadowMap, cascade, s_ShadowCascades[cascade].ViewProjection, glm::vec4(s_Lights.Sun.GetDirection(), 0.0f),
			depthBias, slopeBias);
	}
	s_ShadowsRendered = true;
	WriteShadowUniforms();
}

// The shadow maps of the spot lights (one pass each) and point lights (6 passes each, one per cube face), after the sun's
static void RecordLocalShadowPasses(RHI::CommandList* commandList)
{
	// The slots were assigned when the Lights buffer was packed (UpdateFrameUniforms)
	LocalShadowSlots& slots = s_LocalShadowSlots;
	slots.ModelsDrawn = 0;
	if (!s_ShadowPipeline.IsValid() || !s_ShadowPipelineAnim.IsValid())
	{
		return;
	}
	const LocalShadowSettings& settings = s_RenderSettings.LocalShadows;
	ShadowPass pass;
	pass.CommandList = commandList;

	if (slots.SpotCount > 0)
	{
		Profiler::Scope spotScope(commandList, "Spot Light Shadows", "A shadow map per shadow-casting spot light: depth seen "
			"from the light through its cone (one perspective view). Only the models within the light's range are drawn.");
		for (uint32_t slot = 0; slot < slots.SpotCount; slot++)
		{
			const SpotLight& light = s_Lights.SpotLights[slots.SpotLight[slot]];
			Profiler::Scope lightScope(commandList, light.Name.empty() ? "Spot Light " + std::to_string(slot) : light.Name,
				"One spot light's shadow map (one render pass).");
			BeginShadowPass(pass, s_SpotShadowMaps, slot, settings.DepthBias, settings.SlopeBias);
			slots.ModelsDrawn += DrawShadowCasters(pass, slots.SpotViewProjection[slot], &light.Position, light.Range);
			s_SpotShadowMaps.EndPass(commandList, slot);
			RecordGlassShadowLayer(pass, s_SpotGlass, s_SpotShadowMaps, slot, slots.SpotViewProjection[slot], glm::vec4(light.Position, 1.0f), settings.DepthBias,
				settings.SlopeBias, &light.Position, light.Range);
		}
	}

	if (slots.PointCount > 0)
	{
		Profiler::Scope pointScope(commandList, "Point Light Shadows", "A cube shadow map per shadow-casting point light: it "
			"shines in every direction, so the scene is drawn 6 times, once per cube face (90 degree views). The most "
			"expensive light to shadow.");
		for (uint32_t slot = 0; slot < slots.PointCount; slot++)
		{
			const PointLight& light = s_Lights.PointLights[slots.PointLight[slot]];
			Profiler::Scope lightScope(commandList, light.Name.empty() ? "Point Light " + std::to_string(slot) : light.Name,
				"One point light's cube shadow map: 6 render passes, one per face.");
			for (uint32_t face = 0; face < 6; face++)
			{
				const uint32_t layer = slot * 6 + face;
				BeginShadowPass(pass, s_PointShadowMaps, layer, settings.DepthBias, settings.SlopeBias);
				slots.ModelsDrawn += DrawShadowCasters(pass, slots.PointFaceViewProjection[slot][face], &light.Position, light.Range);
				s_PointShadowMaps.EndPass(commandList, layer);
				RecordGlassShadowLayer(pass, s_PointGlass, s_PointShadowMaps, layer, slots.PointFaceViewProjection[slot][face], glm::vec4(light.Position, 1.0f),
					settings.DepthBias, settings.SlopeBias, &light.Position, light.Range);
			}
		}
	}
}

// Whether a box can be seen through a face of a cube map drawn around apex (face 0 to 5: +X, -X, +Y, -Y, +Z, -Z). A face
// sees the pyramid of directions whose largest coordinate is along its axis; the box is tested against the pyramid's four
// sides, so some boxes near its edges pass without being seen.
static bool BoxTouchesCubeFace(const glm::vec3& boxMin, const glm::vec3& boxMax, const glm::vec3& apex, uint32_t face)
{
	const int axis = (int)face / 2;
	const glm::vec3 low = boxMin - apex, high = boxMax - apex;
	// The farthest the box reaches along the face's direction
	const float along = face % 2 == 0 ? high[axis] : -low[axis];
	if (along <= 0.0f)
	{
		return false;
	}
	for (int other = 0; other < 3; other++)
	{
		// The sides: along >= p[other] and along >= -p[other]
		if (other != axis && (along < low[other] || along < -high[other]))
		{
			return false;
		}
	}
	return true;
}

// The main view's repeated static meshes in view, instanced (MeshInstancing): the copies that didn't move since
// the last frame (their previous transform is their transform: the instanced prepass gives them no motion of their own) and
// whose transform is affine (the instanced shaders read its bottom row as the copy's fade and tint). s_MeshInstanced marks them.
static void InstanceStaticMeshes()
{
	s_MeshInstanced.assign(s_MeshInView.size(), 0);
	if (!s_ViewOptions.MeshInstancing)
	{
		MeshInstancing::Clear();
		return;
	}
	s_InstancingCopies.clear();
	for (const SubmittedModel& submitted : s_SubmittedModels)
	{
		const ::Model* model = submitted.Model.Raw();
		RHI::BindingSet* terrainSet = nullptr;
		TerrainRenderer::Uniforms terrainUniforms;
		if (submitted.HiddenInMainView || submitted.Model->IsSkinned() || TerrainRenderer::Find(model, terrainSet, terrainUniforms))
		{
			continue;
		}
		const auto& meshes = submitted.Model->GetDrawMeshes();
		const void* geometry = const_cast<::Model*>(model)->GetVertexBuffer().Raw(); // the file's, shared by its entities' models
		for (uint32_t s = 0; s < (uint32_t)meshes.size() && s < (uint32_t)submitted.Materials.size(); s++)
		{
			const uint32_t draw = submitted.FirstDraw + s;
			Material* material = const_cast<Material*>(submitted.Materials[s].Raw());
			if (draw >= s_MeshInView.size() || !s_MeshInView[draw] || !material || material->IsGlass() || !material->GetBindingSet())
			{
				continue;
			}
			const glm::mat4& transform = s_DrawTransforms[draw];
			if (transform != s_PreviousDrawTransforms[draw] || transform[0][3] != 0.0f || transform[1][3] != 0.0f || transform[2][3] != 0.0f || transform[3][3] != 1.0f)
			{
				continue; // moving (drawn alone, with its motion), or not affine
			}
			s_InstancingCopies.push_back({ geometry, model, s, material, draw, transform, model->GetDrawLod() });
		}
	}
	s_InstancedDraws.clear();
	MeshInstancing::Build(s_InstancingCopies, s_ViewOptions.ShowInstanced, s_InstancedDraws);
	for (uint32_t draw : s_InstancedDraws)
	{
		s_MeshInstanced[draw] = 1;
	}
}

// The submitted models by the distance from the camera to their boxes (the order of the G-buffer prepass), the terrains
// last: the camera is in their boxes, and what stands on them hides much of them
static std::vector<std::pair<float, uint32_t>> s_NearestFirst;

static bool IsTerrain(const SubmittedModel& submitted)
{
	RHI::BindingSet* terrainSet = nullptr;
	TerrainRenderer::Uniforms terrainUniforms;
	return !submitted.Model->IsSkinned() && TerrainRenderer::Find(submitted.Model.Raw(), terrainSet, terrainUniforms);
}

static void SortNearestFirst(const glm::vec3& cameraPosition)
{
	s_NearestFirst.clear();
	for (uint32_t m = 0; m < (uint32_t)s_SubmittedModels.size(); m++)
	{
		float distance = 0.0f;
		if (m < s_ShadowCasterBounds.size())
		{
			const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
			distance = glm::length(glm::clamp(cameraPosition, boundsMin, boundsMax) - cameraPosition);
		}
		if (IsTerrain(s_SubmittedModels[m]))
		{
			distance = std::numeric_limits<float>::max();
		}
		s_NearestFirst.push_back({ distance, m });
	}
	std::stable_sort(s_NearestFirst.begin(), s_NearestFirst.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
}

// The view this frame is drawn with, as the occlusion culling needs it
static OcclusionCulling::View GetOcclusionView()
{
	const ::Camera& camera = s_Data.SceneData.SceneCamera.Camera;
	OcclusionCulling::View view;
	view.ViewProjection = s_DrawnViewProjection;
	view.Projection = camera.GetProjectionMatrix();
	view.Position = camera.GetPosition();
	view.Seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	return view;
}

static bool HidesMeshes()
{
	return s_ViewOptions.OcclusionCulling && s_ViewOptions.FrustumCulling && !Application::Get()->GetCommandLine().NoOcclusionCulling;
}

// Occlusion culling of the main view: of the meshes in the camera's frustum, the ones hidden behind others (OcclusionCulling)
// are taken out of s_MeshInView too. Frozen (FreezeCulling): the same ones stay hidden, whatever the camera sees now.
static void CullHiddenMeshes(bool frozen)
{
	if (!HidesMeshes())
	{
		s_OcclusionCulling.Reset();
		return;
	}
	if (!frozen)
	{
		s_OcclusionCulling.BeginFrame(FrameSlot());
		for (size_t m = 0; m < s_SubmittedModels.size() && m < s_ShadowCasterBounds.size(); m++)
		{
			const SubmittedModel& submitted = s_SubmittedModels[m];
			if (submitted.HiddenInMainView)
			{
				continue; // (it hides nothing in this view)
			}
			const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
			s_OcclusionCulling.AddModel(submitted.Model.Raw(), boundsMin, boundsMax);
			if (submitted.Model->IsSkinned())
			{
				s_OcclusionCulling.AddSkinned(boundsMin, boundsMax);
				continue;
			}
			// Its meshes that moved (nearly none: the meshes themselves are looked at only then)
			const size_t end = m + 1 < s_SubmittedModels.size() ? s_SubmittedModels[m + 1].FirstDraw : s_DrawTransforms.size();
			const size_t count = std::min(end - submitted.FirstDraw, submitted.Materials.size());
			if (std::memcmp(&s_PreviousDrawTransforms[submitted.FirstDraw], &s_DrawTransforms[submitted.FirstDraw], count * sizeof(glm::mat4)) == 0)
			{
				continue;
			}
			const auto& meshes = submitted.Model->GetDrawMeshes();
			for (size_t s = 0; s < meshes.size(); s++)
			{
				const glm::mat4& previous = s_PreviousDrawTransforms[submitted.FirstDraw + s];
				if (previous != s_DrawTransforms[submitted.FirstDraw + s])
				{
					s_OcclusionCulling.AddMoved(previous, meshes[s]->BoundingBox);
				}
			}
		}
		s_OcclusionCulling.Prepare(GetOcclusionView());
	}
	if (!s_OcclusionCulling.IsKnown())
	{
		return;
	}
	const auto addBox = [](const glm::mat4& transform, const glm::vec3& boxMin, const glm::vec3& boxMax)
	{
		if (s_ViewOptions.ShowCulled)
		{
			s_HiddenBoxes.push_back(transform * glm::translate(glm::mat4(1.0f), boxMin) * glm::scale(glm::mat4(1.0f), boxMax - boxMin));
		}
	};
	for (size_t m = 0; m < s_SubmittedModels.size(); m++)
	{
		const SubmittedModel& submitted = s_SubmittedModels[m];
		const auto& meshes = submitted.Model->GetDrawMeshes();
		const size_t end = std::min((size_t)submitted.FirstDraw + meshes.size(), s_MeshInView.size());
		const uint32_t inView = (uint32_t)std::count(s_MeshInView.begin() + submitted.FirstDraw, s_MeshInView.begin() + end, (uint8_t)1);
		if (inView == 0)
		{
			continue;
		}
		// The box around the whole model hidden, so are its meshes (a skinned model's only by it, as in the frustum culling)
		const bool skinned = submitted.Model->IsSkinned();
		if ((skinned || inView > 1) && m < s_ShadowCasterBounds.size())
		{
			const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
			if (s_OcclusionCulling.IsHidden(glm::mat4(1.0f), AABB(boundsMin, boundsMax)))
			{
				std::fill(s_MeshInView.begin() + submitted.FirstDraw, s_MeshInView.begin() + end, (uint8_t)0);
				s_CullingStats.Hidden += inView;
				addBox(glm::mat4(1.0f), boundsMin, boundsMax);
				continue;
			}
		}
		if (skinned)
		{
			continue;
		}
		for (size_t draw = submitted.FirstDraw; draw < end; draw++)
		{
			const AABB& box = meshes[draw - submitted.FirstDraw]->BoundingBox;
			if (s_MeshInView[draw] && s_OcclusionCulling.IsHidden(s_DrawTransforms[draw], box))
			{
				s_MeshInView[draw] = 0;
				s_CullingStats.Hidden++;
				addBox(s_DrawTransforms[draw], box.Min, box.Max);
			}
		}
	}
}

// Frustum culling of the main view: which meshes of the submitted models the G-buffer prepass, the scene pass and the
// glass draw (s_MeshInView). Each mesh's box, turned with the mesh into the world, against the camera's frustum. Done
// after the water reflection (its mirrored camera sees other meshes); the shadow maps cull against their own views.
static void CullMainView()
{
	const glm::mat4 cameraViewProjection = s_Data.SceneData.SceneCamera.Camera.GetViewProjection();
	const bool staysFrozen = s_ViewOptions.FreezeCulling && s_CullingFrozen;
	if (!staysFrozen)
	{
		s_CullingViewProjection = cameraViewProjection;
	}
	s_CullingFrozen = s_ViewOptions.FreezeCulling;
	glm::vec4 planes[6];
	GetFrustumPlanes(s_CullingViewProjection, planes);

	// A mesh this far away, in its own half diagonals, is smaller than the quality level's LeastMeshPixels
	const ::Camera& camera = s_Data.SceneData.SceneCamera.Camera;
	const float leastPixels = s_RenderSettings.LeastMeshPixels;
	const float smallFrom = leastPixels > 0.0f ? std::abs(camera.GetProjectionMatrix()[1][1]) * 0.5f * (float)s_RenderSize.y / leastPixels : 0.0f;
	const auto isTooSmall = [&](const glm::mat4& transform, const AABB& box)
	{
		return smallFrom > 0.0f && glm::length(glm::vec3(transform * glm::vec4((box.Min + box.Max) * 0.5f, 1.0f)) - camera.GetPosition()) >
			GetMeshRadius(transform, box) * (smallFrom + 1.0f);
	};

	s_MeshInView.assign(s_PreviousDrawTransforms.size(), 1);
	s_CulledBoxes.clear();
	s_HiddenBoxes.clear();
	s_CullingStats = {};
	for (size_t m = 0; m < s_SubmittedModels.size(); m++)
	{
		const SubmittedModel& submitted = s_SubmittedModels[m];
		const auto& meshes = submitted.Model->GetDrawMeshes();
		const bool skinned = submitted.Model->IsSkinned();
		// The box around the whole model (ComputeShadowCasterBounds): outside, so are its meshes. A skinned model: all its
		// meshes in or out by it (a looser one)
		bool modelOutside = false;
		if (s_ViewOptions.FrustumCulling && m < s_ShadowCasterBounds.size())
		{
			const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
			modelOutside = IsBoxOutsideFrustum(planes, (boundsMin + boundsMax) * 0.5f, (boundsMax - boundsMin) * 0.5f);
		}
		for (uint32_t s = 0; s < (uint32_t)meshes.size(); s++)
		{
			s_CullingStats.Meshes++;
			if (submitted.HiddenInMainView)
			{
				// Not in the camera's view at all (the shadows, reflections and render textures don't read s_MeshInView)
				if (submitted.FirstDraw + s < s_MeshInView.size())
				{
					s_MeshInView[submitted.FirstDraw + s] = 0;
				}
				continue;
			}
			if (skinned)
			{
				s_CullingStats.Skinned++;
				if (modelOutside && submitted.FirstDraw + s < s_MeshInView.size())
				{
					s_MeshInView[submitted.FirstDraw + s] = 0;
					s_CullingStats.Culled++;
				}
				continue;
			}
			if (!s_ViewOptions.FrustumCulling)
			{
				continue;
			}
			const AABB& box = meshes[s]->BoundingBox;
			const glm::mat4& transform = s_DrawTransforms[submitted.FirstDraw + s];
			if ((modelOutside || IsMeshOutsideFrustum(planes, transform, box) || isTooSmall(transform, box)) && submitted.FirstDraw + s < s_MeshInView.size())
			{
				s_MeshInView[submitted.FirstDraw + s] = 0;
				s_CullingStats.Culled++;
				if (s_ViewOptions.ShowCulled)
				{
					s_CulledBoxes.push_back(transform * glm::translate(glm::mat4(1.0f), box.Min) * glm::scale(glm::mat4(1.0f), box.Max - box.Min));
				}
			}
		}
	}
	CullHiddenMeshes(staysFrozen);
	InstanceStaticMeshes();

	// The foliage's cells, against the same frustum (frozen with it), within its draw distance of the camera
	FoliageRenderer::CullMainView(planes, s_Data.SceneData.SceneCamera.Camera.GetPosition(), s_ViewOptions.FrustumCulling,
		(FoliageRenderer::LodMode)s_ViewOptions.FoliageLod, s_ViewOptions.ShowImpostors, s_DetailZoom);
}

const Renderer::CullingStats& Renderer::GetCullingStats()
{
	return s_CullingStats;
}

const Renderer::LodStats& Renderer::GetLodStats()
{
	return s_LodStats;
}

// The probe volume's update of this frame (see Probes): the probes of the batch capture the scene around
// them, then compute passes blend what they saw into the atlases. Recorded after the lights' shadow maps and the caustics
// (the captured surfaces are lit through them) and before everything that is lit by the probes.
// A terrain in a probe's capture: the error its chunks may have, times the terrain's own LOD tolerance (TerrainRenderer::
// ChooseChunk). A cube face is 32 x 32 pixels: a meter at 100 m is far below one of them
static constexpr float ProbeCaptureTerrainTolerance = 8.0f;

// The quality level's wish for no prepass (RenderSettings::SkipPrepass): without ambient occlusion and screen-space reflections nobody needs its
// normals, and the scene pass can draw the depth first itself. Whether this frame can: nothing in it needs the
// G-buffer or the depth before the scene pass. The decals find their normals from the depth then (Decals.glsl), and the occlusion
// culling looks at the scene pass's depth
static bool SkipsPrepass()
{
	return s_RenderSettings.SkipPrepass && !s_RenderSettings.AmbientOcclusion.Enabled && s_ViewOptions.DebugView == 0 && GetViewAntialiasing() != AntialiasingMode::TAA &&
		!(s_RenderSettings.Reflections.Enabled && (s_RenderSettings.Reflections.ScreenSpace || ReflectionsTraceRays()));
}

static void RecordProbeUpdate(RHI::CommandList* commandList)
{
	if (!s_Probes.HasCapture())
	{
		return;
	}
	Profiler::Scope updateScope(commandList, "Probe Update", "The probe volume's global illumination: this frame's probes "
		"look at the scene around them and take the light they see into their stored light. Only while something changed "
		"(or during a bake): when the probes are up to date this pass is gone.");

	// With ray tracing: no shadow map, no cube maps, no draw calls. Each probe's rays are traced against the scene's
	// acceleration structures (built earlier this frame), batch after batch.
	if (s_Probes.TracesRays())
	{
		Profiler::Scope traceScope(commandList, "Probe Trace", "Compute passes, per batch of up to 32 probes: every probe's "
			"rays are traced against the scene (ray queries) and bring back the light of what they hit, with shadow rays "
			"to the lights; then the rays are mixed into the probe's stored light and into how far it sees. No draw calls: "
			"the cost is rays, so many more probes fit into a frame than with cube maps.");
		const bool sunShadows = s_Lights.Sun.Enabled && s_Lights.Sun.CastShadows && s_Lights.Sun.Intensity > 0.0f;
		s_Probes.RecordTraced(s_FrameList.Get(), s_Data.FrameSet.Get(), s_RayTracing.GetSets(), sunShadows);
		return;
	}

	// The sun's shadow map of the whole volume: an orthographic view from the sun, as wide as a sphere around the volume
	// (so its size doesn't depend on the sun's direction) and deep enough for every shadow caster of the scene
	const bool sunShadows = s_ProbeSunShadowMap.IsValid() && s_Lights.Sun.Enabled && s_Lights.Sun.CastShadows && s_Lights.Sun.Intensity > 0.0f &&
		s_ShadowPipeline.IsValid() && s_ShadowPipelineAnim.IsValid() && !s_SubmittedModels.empty();
	glm::mat4 sunViewProjection(1.0f);
	float sunTexelWorldSize = 0.0f;
	bool keepsSunMap = false;
	if (sunShadows)
	{
		const glm::vec3 towardsSun = s_Lights.Sun.GetDirection();
		const glm::vec3 center = s_ProbeVolumeSettings.Center;
		const float radius = 0.5f * glm::length(s_ProbeVolumeSettings.Size) * 1.25f;
		// How far the casters and the sphere reach towards the sun and away from it, from the center
		float towards = radius, away = -radius;
		for (int c = 0; c < 8; c++)
		{
			const glm::vec3 corner((c & 1) ? s_ShadowCasterBoundsMax.x : s_ShadowCasterBoundsMin.x, (c & 2) ? s_ShadowCasterBoundsMax.y : s_ShadowCasterBoundsMin.y,
				(c & 4) ? s_ShadowCasterBoundsMax.z : s_ShadowCasterBoundsMin.z);
			const float distance = glm::dot(corner - center, towardsSun);
			towards = std::max(towards, distance);
			away = std::min(away, distance);
		}
		const float eyeDistance = towards + 1.0f;
		const glm::vec3 up = std::abs(towardsSun.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
		const glm::mat4 view = glm::lookAt(center + towardsSun * eyeDistance, center, up);
		sunViewProjection = glm::orthoRH_ZO(-radius, radius, -radius, radius, 0.0f, eyeDistance - away + 1.0f) * view;
		sunTexelWorldSize = 2.0f * radius / (float)ProbeSunShadowResolution;
		KeptProbeSunMap& kept = s_KeptProbeSunMap;
		keepsSunMap = s_RenderSettings.ShadowsInTurn && kept.UpdatesLeft > 0 && kept.Sun == towardsSun && kept.Center == center && kept.Size == s_ProbeVolumeSettings.Size;
		if (keepsSunMap)
		{
			kept.UpdatesLeft--;
			sunViewProjection = kept.ViewProjection;
		}
		else
		{
			kept = { ProbeSunMapUpdates - 1, towardsSun, center, s_ProbeVolumeSettings.Size, sunViewProjection };
		}
	}
	else
	{
		s_KeptProbeSunMap.UpdatesLeft = 0;
	}
	if (sunShadows && !keepsSunMap)
	{
		const glm::vec3 towardsSun = s_Lights.Sun.GetDirection();
		Profiler::Scope sunScope(commandList, "Probe Sun Shadow", "The sun's shadow map of the whole probe volume: every shadow "
			"caster drawn once from the sun. The scene's own cascades only cover what the camera sees, and a probe also sees "
			"what is behind the camera.");
		ShadowPass pass;
		pass.CommandList = s_FrameList.Get();
		BeginShadowPass(pass, s_ProbeSunShadowMap, 0, s_RenderSettings.Shadows.DepthBias, s_RenderSettings.Shadows.SlopeBias);
		DrawShadowCasters(pass, sunViewProjection);
		s_ProbeSunShadowMap.EndPass(pass.CommandList, 0);
		RecordGlassShadowLayer(pass, s_ProbeSunGlass, s_ProbeSunShadowMap, 0, sunViewProjection, glm::vec4(towardsSun, 0.0f), s_RenderSettings.Shadows.DepthBias,
			s_RenderSettings.Shadows.SlopeBias);
	}
	s_Probes.SetCaptureSun(s_FrameList.Get(), sunViewProjection, sunShadows, sunTexelWorldSize, ProbeSunShadowResolution, s_RenderSettings.Shadows.NormalBias);

	// The meshes the probes see: the opaque ones (glass lets the light through; on a skinned mesh it is drawn as opaque, as
	// in the scene pass). The water's surface is left out.
	struct CaptureDraw
	{
		SubmittedModel* Submitted = nullptr;
		uint32_t MeshIndex = 0;
		glm::vec4 TransformRows[3];
		glm::mat4 Transform = glm::mat4(1.0f); // the mesh's, in the world (a terrain chunk's level is chosen from its box)
		bool Terrain = false;
		float MaterialIndex = 0.0f;
		bool Cull = false; // by its bounds (not a skinned mesh: its bones move it out of them)
		glm::vec3 BoundsMin = glm::vec3(0.0f), BoundsMax = glm::vec3(0.0f); // in the world
	};
	std::vector<CaptureDraw> draws;
	for (SubmittedModel& submitted : s_SubmittedModels)
	{
		const bool skinned = submitted.Model->IsSkinned();
		if (skinned && !submitted.Model->GetObjectBindingSet())
		{
			continue; // no bone buffer: the skinned vertices can't be placed
		}
		if (skinned && s_Probes.IsRelocating())
		{
			continue; // the probes are placed by what stands still: a probe isn't moved out of a model that walks on
		}
		const auto& meshes = submitted.Model->GetDrawMeshes();
		for (uint32_t s = 0; s < (uint32_t)meshes.size() && s < (uint32_t)submitted.Materials.size(); s++)
		{
			if (submitted.Materials[s]->IsGlass() && !skinned)
			{
				continue;
			}
			const glm::mat4& transform = s_DrawTransforms[submitted.FirstDraw + s];
			const glm::mat4 rows = glm::transpose(transform);
			CaptureDraw draw;
			draw.Submitted = &submitted;
			draw.MeshIndex = s;
			draw.TransformRows[0] = rows[0];
			draw.TransformRows[1] = rows[1];
			draw.TransformRows[2] = rows[2];
			draw.Transform = transform;
			draw.Terrain = !skinned; // whether it is one: ChooseChunk knows
			draw.MaterialIndex = submitted.Materials[s]->Get<float>("u_MaterialUniforms.MaterialIndex");
			draw.Cull = !skinned;
			draw.BoundsMin = glm::vec3(std::numeric_limits<float>::max());
			draw.BoundsMax = glm::vec3(-std::numeric_limits<float>::max());
			for (int c = 0; c < 8; c++)
			{
				const glm::vec3 corner((c & 1) ? meshes[s]->BoundingBox.Max.x : meshes[s]->BoundingBox.Min.x, (c & 2) ? meshes[s]->BoundingBox.Max.y : meshes[s]->BoundingBox.Min.y,
					(c & 4) ? meshes[s]->BoundingBox.Max.z : meshes[s]->BoundingBox.Min.z);
				const glm::vec3 world = glm::vec3(transform * glm::vec4(corner, 1.0f));
				draw.BoundsMin = glm::min(draw.BoundsMin, world);
				draw.BoundsMax = glm::max(draw.BoundsMax, world);
			}
			draws.push_back(draw);
		}
	}

	{
		Profiler::Scope captureScope(commandList, "Probe Capture", "What each probe of this frame's batch sees: the meshes drawn "
			"into a small cube map around it (6 render passes of 32 x 32 pixels per probe), lit as matte surfaces by the "
			"lights and by the probes' own stored light. The cost is mostly draw calls: every mesh a face can see, per face.");
		RHI::BindingSet* captureSet = s_Probes.GetCaptureSet();
		PassHelpers::DrawState state;
		state.CommandList = s_FrameList.Get();
		for (uint32_t slot = 0; slot < s_Probes.GetCaptureCount() && captureSet; slot++)
		{
			if (!s_Probes.IsCaptureSlotUsed(slot))
			{
				continue; // its probe is switched off
			}
			const glm::vec3 probePosition = s_Probes.GetCaptureProbePosition(slot);
			for (uint32_t face = 0; face < 6; face++)
			{
				Probes::CapturePush push;
				push.FaceViewProjection = s_Probes.BeginCaptureFace(state, slot, face);
				for (const CaptureDraw& draw : draws)
				{
					if (draw.Cull && !BoxTouchesCubeFace(draw.BoundsMin, draw.BoundsMax, probePosition, face))
					{
						continue;
					}
					::Model* model = draw.Submitted->Model.Raw();
					const bool skinned = model->IsSkinned();
					RHI::Buffer* vertices = model->GetVertexBuffer()->GetRHIBuffer();
					RHI::Buffer* indices = model->GetIndexBuffer()->GetRHIBuffer();
					// Sets 0 the per-frame set, 1 the capture's; 2 the bones of a skinned model
					const bool set = skinned ? state.Set(s_Probes.GetCapturePipeline(true), { s_Data.FrameSet.Get(), captureSet, model->GetObjectBindingSet() }, vertices, indices) :
						state.Set(s_Probes.GetCapturePipeline(false), { s_Data.FrameSet.Get(), captureSet }, vertices, indices);
					if (!set)
					{
						continue;
					}
					push.TransformRows[0] = draw.TransformRows[0];
					push.TransformRows[1] = draw.TransformRows[1];
					push.TransformRows[2] = draw.TransformRows[2];
					push.ProbePositionMaterial = glm::vec4(probePosition, draw.MaterialIndex);
					state.CommandList->SetDrawConstants(&push, sizeof(push));

					const Ref<MeshPart>& mesh = model->GetDrawMeshes()[draw.MeshIndex];
					// A terrain's chunk: its level for its distance from the probe, with a larger error allowed (a cube
					// face of 32 x 32 pixels): a far hill is a few triangles. Its triangles and the skirt that hides the
					// gaps to its neighbors' levels
					TerrainRenderer::ChunkDraw chunk;
					if (draw.Terrain && s_ViewOptions.TerrainLod &&
						TerrainRenderer::ChooseChunk(model, draw.MeshIndex, draw.Transform, chunk, &probePosition, ProbeCaptureTerrainTolerance))
					{
						PassHelpers::DrawMesh(state.CommandList, chunk.Surface.IndexCount, chunk.Surface.BaseIndex, mesh->BaseVertex);
						if (chunk.Skirt.IndexCount > 0)
						{
							PassHelpers::DrawMesh(state.CommandList, chunk.Skirt.IndexCount, chunk.Skirt.BaseIndex, mesh->BaseVertex);
						}
					}
					else
					{
						PassHelpers::DrawMesh(state.CommandList, mesh->IndexCount, mesh->BaseIndex, mesh->BaseVertex);
					}
				}
				s_Probes.EndCaptureFace(state.CommandList);
			}
		}
	}

	Profiler::Scope blendScope(commandList, "Probe Blend", "Compute passes: each probe's cube map is read in the directions of "
		"its rays, and the rays are mixed into the probe's stored light and into how far it sees (keeping part of the old "
		"values, so the light stays calm). No draw calls.");
	s_Probes.RecordBlend(s_FrameList.Get());
}

// The main view's skybox, in the scene pass: its camera (s_FrameConstants.ViewCamera), and the unfiltered environment map
// (sharp at Skybox LOD 0, blurred at higher LODs: sampled from its mip chain; the prefiltered map, envFiltered, is for the
// PBR reflections and always slightly blurred)
void Renderer::RenderSkybox(PassHelpers::DrawState& state)
{
	Ref<TextureCube> envUnfilteredCubemap = s_Data.envUnfiltered;
	Ref<VertexBuffer> vertices = s_Data.SkyboxCube->m_VertexBuffer;
	Ref<IndexBuffer> indices = s_Data.SkyboxCube->m_IndexBuffer;
	if (!envUnfilteredCubemap || !vertices || !indices)
	{
		return;
	}
	RHI::Texture* cube = envUnfilteredCubemap->GetRHITexture();
	if (!s_Data.SkyboxSet || s_Data.SkyboxSetCube != cube)
	{
		s_Data.SkyboxSet = s_ScenePass.CreateSkyboxSet(s_FrameConstants.ViewCamera.Get(), cube);
		s_Data.SkyboxSetCube = cube;
	}
	s_ScenePass.DrawSkybox(state, s_Data.SkyboxSet.Get(), vertices->GetRHIBuffer(), indices->GetRHIBuffer(), s_Data.SkyboxCube->m_IndexCount,
		GetSkyboxConstants());
}

// A render texture view's skybox, with its own set (its camera)
static void RecordViewSkybox(PassHelpers::DrawState& state, RHI::BindingSet* set)
{
	Ref<VertexBuffer> vertices = s_Data.SkyboxCube->m_VertexBuffer;
	Ref<IndexBuffer> indices = s_Data.SkyboxCube->m_IndexBuffer;
	s_ScenePass.DrawSkybox(state, set, vertices->GetRHIBuffer(), indices->GetRHIBuffer(), s_Data.SkyboxCube->m_IndexCount, GetSkyboxConstants());
}

// Skybox.glsl's draw constants: the level of detail, the environment's rotation and the extracted sun's disc
static ScenePass::SkyboxConstants GetSkyboxConstants()
{
	ScenePass::SkyboxConstants constants;
	constants.TextureLod = s_Data.SceneData.SkyboxLod;
	constants.Rotation = s_EnvMapRotation;
	if (s_ExtractedSun.Found && s_EnvMapSunExtracted && s_EnvMapSunGlow < 1.0f)
	{
		const glm::vec3 color = s_ExtractedSun.Color;
		const float luminance = std::max(0.2126f * color.r + 0.7152f * color.g + 0.0722f * color.b, 1e-4f);
		constants.SunGlow = s_EnvMapSunGlow;
		constants.SunDiscRadius = glm::radians(s_EnvMapSunDiscSize);
		constants.SunDirection = glm::vec4(glm::normalize(s_ExtractedSun.Direction), 0.0f);
		constants.SunDisc = glm::vec4(color * (s_ExtractedSun.DimmedTo * s_EnvMapSunDiscBrightness * s_EnvMapLoadedIntensity / luminance), 0.0f);
	}
	return constants;
}

// (RendererAPI's frame and render passes: the renderer records its frame itself, GeometryPass and CompositePass)
void Renderer::BeginFrame()
{
}

void Renderer::EndFrame()
{
}

void Renderer::BeginRenderPass(const Ref<RenderPass>& renderPass)
{
	(void)renderPass;
}

void Renderer::EndRenderPass()
{
}

void Renderer::SetSceneEnvironment(Ref<Environment> environment, Ref<Image2D> shadow)
{
	// Its cube maps in the per-frame set (bindings 2 and 3), from the next UpdateFrameSet on
	s_Data.FrameEnvironment = environment;
}

// The glass meshes of the submitted models seen from cameraPosition, sorted back to front into draws (s_GlassDraws: the
// main view's). modelCullPlanes: a texture view's frustum, which culls by model (nullptr: the main view's culling, by mesh)
static void CollectGlassDraws(const glm::vec3& cameraPosition, const glm::vec4* modelCullPlanes, std::vector<GlassDraw>& draws)
{
	draws.clear();
	for (size_t m = 0; m < s_SubmittedModels.size(); m++)
	{
		const SubmittedModel& submitted = s_SubmittedModels[m];
		if (submitted.Model->IsSkinned())
		{
			continue; // drawn as opaque (see CollectModelDraws)
		}
		if (modelCullPlanes && m < s_ShadowCasterBounds.size())
		{
			const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
			if (IsBoxOutsideFrustum(modelCullPlanes, (boundsMin + boundsMax) * 0.5f, (boundsMax - boundsMin) * 0.5f))
			{
				continue;
			}
		}
		const auto& meshes = submitted.Model->GetDrawMeshes();
		for (uint32_t s = 0; s < (uint32_t)meshes.size() && s < (uint32_t)submitted.Materials.size(); s++)
		{
			if (!submitted.Materials[s]->IsGlass() ||
				(!modelCullPlanes && submitted.FirstDraw + s < s_MeshInView.size() && !s_MeshInView[submitted.FirstDraw + s]))
			{
				continue;
			}
			GlassDraw draw;
			draw.Model = submitted.Model;
			draw.MeshIndex = s;
			draw.Transform = s_DrawTransforms[submitted.FirstDraw + s];
			draw.Material = submitted.Materials[s];
			const glm::vec3 center = glm::vec3(draw.Transform * glm::vec4((meshes[s]->BoundingBox.Min + meshes[s]->BoundingBox.Max) * 0.5f, 1.0f));
			draw.Distance = glm::length(center - cameraPosition);
			draws.push_back(draw);
		}
	}
	std::sort(draws.begin(), draws.end(), [](const GlassDraw& a, const GlassDraw& b) { return a.Distance > b.Distance; });
}

// A glass mesh's draw constants (Glass_Static.glsl's GlassMaterial), from its material
static GlassPushConstants GetGlassValues(Material& material, uint32_t copyLevels)
{
	GlassPushConstants values;
	values.TintColor = material.Get<glm::vec3>("u_MaterialUniforms.AlbedoColor");
	values.IOR = material.GetGlassValue(Material::GlassIOR);
	values.Roughness = material.Get<float>("u_MaterialUniforms.Roughness");
	values.Thickness = material.GetGlassValue(Material::GlassThickness);
	values.AlbedoTexToggle = material.Get<float>("u_MaterialUniforms.AlbedoTexToggle");
	values.NormalTexToggle = material.Get<float>("u_MaterialUniforms.NormalTexToggle");
	values.RoughnessTexToggle = material.Get<float>("u_MaterialUniforms.RoughnessTexToggle");
	values.TilingFactor = material.Get<float>("u_MaterialUniforms.TilingFactor");
	values.EmissiveTexToggle = material.Get<float>("u_MaterialUniforms.EmissiveTexToggle");
	values.EmissiveIntensity = material.Get<float>("u_MaterialUniforms.EmissiveIntensity");
	values.MetalRoughPacked = material.Get<float>("u_MaterialUniforms.MetalRoughPacked");
	values.SceneCopyLevels = (float)copyLevels;
	values.Solid = material.GetGlassValue(Material::GlassSolid);
	return values;
}

static constexpr const char* GlassCopyScopeText = "The render pass ends and the scene so far (the water too) is copied for the glass to look "
	"through, then shrunk step by step into smaller copies (a mip chain): rough glass reads a smaller, blurrier one. Blits, no "
	"draw calls.";
static constexpr const char* GlassScopeText = "The glass meshes, farthest first: each reads the scene copy where its refraction bends "
	"the view, tints it, blurs it by its roughness, and adds the environment's reflection and the lights' highlights (more at "
	"grazing angles). Glass behind glass isn't in the copy, so it isn't seen through.";

// The glass meshes (draws), in a scene pass after the water: the pass pauses, the scene is copied (Glass::
// CopyScene), and it continues for the glass and what comes after it. The main view's (s_Glass, its set 0) or a render
// texture view's (its own glass copy and set 0)
static void RecordGlass(PassHelpers::DrawState& state, Glass& glass, RHI::BindingSet* frameSet, std::vector<GlassDraw>& draws)
{
	s_ScenePass.Pause(state);
	{
		Profiler::Scope copyScope(state.CommandList, "Glass Copy", GlassCopyScopeText);
		glass.CopyScene(state.CommandList, s_ScenePass.GetColor(), s_ScenePass.GetDepth());
	}
	s_ScenePass.Continue(state);

	Profiler::Scope glassScope(state.CommandList, "Glass", GlassScopeText);
	RHI::BindingSet* copySet = glass.GetSceneCopySet();
	for (GlassDraw& draw : draws)
	{
		RHI::BindingSet* materialSet = draw.Material->GetBindingSet();
		if (!materialSet || !copySet || !state.Set(glass.GetPipeline(), { frameSet, materialSet, copySet },
			draw.Model->GetVertexBuffer()->GetRHIBuffer(), draw.Model->GetIndexBuffer()->GetRHIBuffer()))
		{
			continue;
		}
		const GlassPushConstants values = GetGlassValues(*draw.Material, glass.GetCopyLevels());
		PassHelpers::SetMeshDrawConstants(state.CommandList, draw.Transform, &values, sizeof(values));
		const Ref<MeshPart>& mesh = draw.Model->GetDrawMeshes()[draw.MeshIndex];
		PassHelpers::DrawMesh(state.CommandList, mesh->IndexCount, mesh->BaseIndex, mesh->BaseVertex);
	}
	draws.clear();
}

// The scene pass draws the lit scene this frame, not a debug view in its place (u_ShadowDebug.z in the PBR shaders, Shadows Only)
static bool IsSceneColorLit()
{
	const int view = s_ViewOptions.DebugView;
	return !s_ViewOptions.ShadowsOnly && !(view >= DebugViewDirectLight && view <= DebugViewAORaw) && view != DebugViewShadowTransmittance &&
		view != DebugViewHaze && view != DebugViewLightGrid && view != DebugViewVolumetricLight;
}

void Renderer::GeometryPass()
{
	// RenderServices::Submit([=]() {});
	{
		// The frame's command list (opened at the start of Draw, executed at the end of CompositePass)
		RHI::CommandList* drawList = s_FrameList.Get();
		// Where the recording's time goes (inside "3D passes recorded": the Stats panel, --frame-stats)
		CpuStats::Timer passes("3D passes recorded");
		Profiler::BeginFrame(drawList);
		passes.Next("GPU timers read");

		// The light grid: which point and spot lights reach each cell of the camera's frustum, for the scene pass's pixels. Before
		// the shadow maps: a compute pass between them and the scene would hold up the scene's vertices (ConvertState in VulkanCommandList.cpp)
		{
			Profiler::Scope gridScope(drawList, "Light Grid", "Clustered lighting: the camera's frustum in "
				"24 x 14 x 32 cells, each listing the point and spot lights that reach into it (a compute pass, a thread per cell "
				"against every light). A pixel then lights itself with its cell's lights only.");
			::Camera& gridCamera = s_Data.SceneData.SceneCamera.Camera;
			s_LightGrid.Record(s_FrameList.Get(), gridCamera.GetViewMatrix(), gridCamera.GetProjectionMatrix());
		}

		// The shadow maps (the sun's, then the spot and point lights'): the geometry pass below samples them
		glm::vec3 casterBoundsMin, casterBoundsMax;
		ComputeShadowCasterBounds(casterBoundsMin, casterBoundsMax);
		RecordShadowPasses(s_FrameList.Get(), casterBoundsMin, casterBoundsMax);
		RecordLocalShadowPasses(s_FrameList.Get());
		passes.Next("Shadow maps");
		if (s_ShadowMapViewerRequest.Active)
		{
			const ShadowMap& map = s_ShadowMapViewerRequest.Cube ? s_PointShadowMaps : s_SpotShadowMaps;
			Profiler::Scope viewerScope(drawList, "Shadow Map Viewer", "The Lights panel's preview of a spot or point "
				"light's shadow map, turned into a visible image (only while the preview is shown).");
			s_ShadowMapViewer.Record(s_FrameList.Get(), map, s_ShadowMapViewerRequest.Cube, s_ShadowMapViewerRequest.BaseLayer,
				s_ShadowMapViewerRequest.Near, s_ShadowMapViewerRequest.Far);
			s_ShadowMapViewerRequest.Active = false; // requested again by the panel while it shows the viewer
		}

		// The scene for the rays, in the frames that trace any (the probes' update, a ray-traced debug view): the
		// acceleration structures follow the meshes as they are drawn this frame. Then the debug view, when one is shown.
		const bool probesTraceRays = s_Probes.HasCapture() && s_Probes.TracesRays();
		const bool occlusionTracesRays = s_RenderSettings.AmbientOcclusion.Enabled && s_RenderSettings.AmbientOcclusion.RayTraced;
		if (IsRayTracingActive() && (probesTraceRays || occlusionTracesRays || ReflectionsTraceRays() || IsRayTracedDebugView(s_ViewOptions.DebugView) ||
			s_ViewOptions.DebugView == DebugViewPathTraced))
		{
			{
				Profiler::Scope sceneScope(drawList, "Ray Tracing Scene", "The scene as rays see it: the skinned models' "
					"vertices moved by their bones (a compute pass) and their acceleration structures refitted, then the top-level "
					"structure built from every mesh's transform. Static meshes' structures are built once, when a model is loaded.");
				s_RayTracing.BeginFrame();
				std::vector<glm::mat4> meshTransforms;
				for (const SubmittedModel& submitted : s_SubmittedModels)
				{
					const auto first = s_DrawTransforms.begin() + submitted.FirstDraw;
					meshTransforms.assign(first, first + submitted.Model->GetDrawMeshes().size());
					s_RayTracing.Submit(submitted.Model, meshTransforms, submitted.Materials, submitted.HiddenInMainView, submitted.CastShadows); // at the level it is drawn at
				}
				s_RayTracing.Record(s_FrameList.Get());
			}
		}
		if (IsRayTracingActive() && IsRayTracedDebugView(s_ViewOptions.DebugView))
		{
			Profiler::Scope viewScope(drawList, "Ray Traced View", "The ray-traced debug view: a compute pass traces one "
				"ray per pixel from the camera (a ray query) and writes what it hit as a color.");
			const RayTracing::View view = s_ViewOptions.DebugView == DebugViewRayTracedAlbedo ? RayTracing::View::Albedo :
				(s_ViewOptions.DebugView == DebugViewRayTracedInstances ? RayTracing::View::Instances : RayTracing::View::Normals);
			s_RayTracing.RecordView(s_FrameList.Get(), view, s_Data.SceneData.SceneCamera.Camera.GetViewProjection());
		}
		if (IsRayTracingActive() && s_ViewOptions.DebugView == DebugViewPathTraced)
		{
			Profiler::Scope pathScope(drawList, "Path Tracer", "The Path Traced debug view: a compute pass follows a few "
				"random light paths per pixel through all their bounces (rays against the scene, a shadow ray per light at every "
				"hit) and adds them to the average of the paths so far. Nothing once the image has its Max Samples.");
			::Camera& pathCamera = s_Data.SceneData.SceneCamera.Camera;
			const bool sunShadows = s_Lights.Sun.Enabled && s_Lights.Sun.CastShadows && s_Lights.Sun.Intensity > 0.0f;
			s_PathTracer.Record(s_FrameList.Get(), s_ViewOptions.PathTracer, pathCamera.GetViewProjection(), pathCamera.GetProjectionMatrix(),
				s_PathTracerSceneVersion, s_Data.SceneData.SkyboxLod, s_Data.FrameSet.Get(), s_RayTracing.GetSets(), sunShadows);
		}

		passes.Next("Ray tracing scene, debug views");

		// The water's caustics: the meshes under the water (in the reflection and the scene pass) are lit through them
		if (s_WaterSettings.Enabled)
		{
			Profiler::Scope causticsScope(drawList, "Water Caustics", "The light pattern the water's waves focus onto "
				"what's under it: a grid of rays from the sun bent by the surface, added up into a texture the mesh shaders sample.");
			s_Water.RecordCaustics(s_FrameList.Get());
		}

		// The probe volume: this frame's batch of probes captures the scene and is blended into the atlases
		RecordProbeUpdate(drawList);

		// The water's planar reflection: the meshes seen by the camera mirrored in the water plane, into the water's
		// reflection image (with the usual pipelines; its own per-frame set holds the mirrored camera)
		if (s_WaterSettings.Enabled && s_Water.IsReflectionActive())
		{
			Profiler::BeginScope(drawList, "Water Reflection", "The scene mirrored in the water plane, drawn into its "
				"own image with the usual mesh pipelines (a second camera below the water). Costs about as much as the scene's "
				"meshes again, at the reflection image's size.");
			// Its own scene pass: cleared to transparent (where nothing is drawn, the sky, the water uses the environment map)
			PassHelpers::DrawState reflection;
			reflection.CommandList = s_FrameList.Get();
			ScenePass::Target target;
			target.Color = s_Water.GetReflectionColor();
			target.Depth = s_Water.GetReflectionDepth();
			target.ClearColor = RHI::Color(0.0f, 0.0f, 0.0f, 0.0f);
			target.Name = "Water reflection";
			s_ScenePass.Begin(reflection, target);
			MeshPassDraw draw;
			draw.Pass = MeshPass::WaterReflection;
			draw.FrameSet = s_Water.GetReflectionFrameSet();
			for (const SubmittedModel& submitted : s_SubmittedModels)
			{
				RecordModel(reflection, submitted.Model, submitted.Transform, submitted.Materials, 0, draw);
			}
			s_ScenePass.End(reflection); // leaves the image sampled, for the water
			Profiler::EndScope(drawList);
		}

		// The cameras that draw into render textures, before the main view: what shows their textures in it shows this
		// frame's pictures (a texture view sees the other render textures as of the previous frame)
		if (s_TextureViews.GetViewCount() > 0)
		{
			Profiler::Scope texturesScope(drawList, "Render Textures", "The cameras that draw into a render texture (a "
				"monitor, a mirror): each one's view of the scene at the texture's size, with the usual mesh pipelines and its own "
				"depth test (no prepass, ambient occlusion, ray-traced reflections, bloom or water), the skybox, the glass (a copy "
				"of the view for it), then tonemapped (Color textures) and copied into the texture with its smaller mip levels. "
				"Cameras with Draw Every above 1 skip frames.");
			s_TextureViews.Record(s_FrameList.Get(), [](RHI::CommandList* commandList, const TextureViews::ViewDraw& view)
			{
				// Its own scene pass: cleared to black (the skybox covers what no mesh does)
				PassHelpers::DrawState state;
				state.CommandList = commandList;
				ScenePass::Target target;
				target.Color = view.Color;
				target.Depth = view.Depth;
				target.Name = "Texture view";
				s_ScenePass.Begin(state, target);

				// The meshes first (the skybox is drawn only where they left the depth cleared), culled by model against the
				// view's frustum (a skinned model by its looser box, ComputeShadowCasterBounds), then by mesh (CollectModelDraws)
				glm::vec4 planes[6];
				GetFrustumPlanes(view.ViewProjection, planes);
				MeshPassDraw draw;
				draw.Pass = MeshPass::TextureView;
				draw.FrameSet = view.FrameSet;
				draw.CullPlanes = planes;
				draw.WholeTerrain = !view.CutTerrain;
				const float viewHeight = view.Color ? (float)view.Color->GetDesc().Height : 1.0f;
				for (size_t m = 0; m < s_SubmittedModels.size(); m++)
				{
					const SubmittedModel& submitted = s_SubmittedModels[m];
					if (m < s_ShadowCasterBounds.size())
					{
						const auto& [boundsMin, boundsMax] = s_ShadowCasterBounds[m];
						if (IsBoxOutsideFrustum(planes, (boundsMin + boundsMax) * 0.5f, (boundsMax - boundsMin) * 0.5f))
						{
							continue;
						}
					}
					const CoarserLod coarser(submitted, PickTextureViewLod(submitted.Model, submitted.Transform, view.ViewProjection, viewHeight));
					RecordModel(state, submitted.Model, submitted.Transform, coarser.GetMaterials(), 0, draw);
				}
				RecordViewSkybox(state, view.SkyboxSet);

				// The glass, as in the main view: it looks into a copy of the view drawn so far
				static std::vector<GlassDraw> s_ViewGlassDraws;
				CollectGlassDraws(view.Position, planes, s_ViewGlassDraws);
				if (!s_ViewGlassDraws.empty() && view.Glass)
				{
					RecordGlass(state, *view.Glass, view.FrameSet, s_ViewGlassDraws);
				}
				s_ViewGlassDraws.clear(); // no models kept alive past the frame (a static outlives the device)
				s_ScenePass.End(state);
			});
		}

		passes.Next("Probes, water reflection, render textures");

		// The G-buffer prepass: the opaque meshes' normals, roughness, motion and depth, before the scene pass
		CullMainView();
		const bool skipsPrepass = SkipsPrepass();
		if (!skipsPrepass)
		{
			Profiler::Scope prepassScope(drawList, "G-Buffer Prepass", "The surface data of every pixel (normal, "
				"roughness, motion, depth) for the effects that need it before or after the lighting, such as ambient occlusion: "
				"the opaque meshes drawn once more, with a cheap shader that only reads their normal and roughness maps.");
			s_GBuffer.SetPreviousTransforms(s_PreviousDrawTransforms);
			// Through the RHI (R3.3a): its own render pass, the frame set bound with each mesh's sets
			PassHelpers::DrawState prepass;
			prepass.CommandList = s_FrameList.Get();
			s_GBuffer.BeginPass(prepass.CommandList);
			prepass.Reset(s_GBuffer.GetWidth(), s_GBuffer.GetHeight());
			Profiler::CountRenderPass(s_GBuffer.GetWidth(), s_GBuffer.GetHeight());
			// The nearest first, the view models before all: what is behind them fails the depth test and isn't shaded
			for (const SubmittedModel& submitted : s_SubmittedViewModels)
			{
				RecordModel(prepass, submitted, MeshPass::GBuffer, true);
			}
			SortNearestFirst(s_Data.SceneData.SceneCamera.Camera.GetPosition());
			for (const auto& [distance, index] : s_NearestFirst)
			{
				RecordModel(prepass, s_SubmittedModels[index], MeshPass::GBuffer);
			}
			// Last: they bind their instance buffers where the previous transforms were
			RecordInstanced(prepass, MeshInstancing::GetDraws(), MeshInstancing::GetInstanceBuffer(), InstancedPass::GBuffer);
			if (s_ViewOptions.Foliage)
			{
				RecordInstanced(prepass, FoliageRenderer::GetMainViewDraws(), FoliageRenderer::GetMainViewInstanceBuffer(), InstancedPass::GBuffer);
			}
			s_GBuffer.EndPass(prepass.CommandList);
		}
		// After the prepass, or without one after the scene pass (below): from the depth of the opaque meshes
		// (frozen: what is hidden stays what it was)
		auto recordOcclusionCulling = [&]()
		{
			if (!HidesMeshes() || s_CullingFrozen || s_CullingStats.Meshes - s_CullingStats.Culled < OcclusionCulling::LeastMeshes)
			{
				return;
			}
			Profiler::Scope occlusionDepthScope(drawList, "Occlusion Culling", "What hides what: a compute pass finds the farthest "
				"depth in each block of 16 x 16 pixels, and the edges past which a moving camera sees. The CPU reads them a frame or "
				"two later and doesn't draw the meshes hidden behind them.");
			s_OcclusionCulling.Record(s_FrameList.Get(), s_GBuffer.GetDepthTexture(), GetOcclusionView(), FrameSlot());
		};
		if (!skipsPrepass)
		{
			recordOcclusionCulling();
		}

		passes.Next("Culling, G-buffer prepass");

		// The ambient occlusion, from the G-buffer just drawn, for the scene pass's mesh shaders
		{
			Profiler::Scope occlusionScope(drawList, "Ambient Occlusion", "How much of the light from all around reaches "
				"each pixel's surface past the geometry close to it: compute passes at half the viewport's size (linear depth, the "
				"occlusion, a blur that keeps edges, the average over the frames), then one at full size. The occlusion itself: "
				"with ray tracing a few short rays per pixel against the scene, otherwise from the G-buffer's depth (GTAO).");
			::Camera& occlusionCamera = s_Data.SceneData.SceneCamera.Camera;
			const SSAO::Stage stage = s_ViewOptions.DebugView == DebugViewAORaw ? SSAO::Stage::Raw :
				(s_ViewOptions.DebugView == DebugViewAODenoised ? SSAO::Stage::Denoised : SSAO::Stage::Final);
			// Traced when rays can be traced this frame (the scene for them was built above)
			s_SSAO.Record(s_FrameList.Get(), s_RenderSettings.AmbientOcclusion, s_GBuffer, occlusionCamera.GetViewMatrix(), occlusionCamera.GetProjectionMatrix(), stage,
				IsRayTracingActive() ? s_RayTracing.GetSets() : nullptr);
		}

		// The reflections, from the G-buffer too, for the scene pass's mesh shaders: traced against the scene, or without ray
		// tracing across the last frame's picture (the scene's color is still that: the scene pass clears it below). With the
		// setting off the reflection image is empty: the environment's reflection.
		{
			std::optional<Profiler::Scope> reflectionScope;
			if (ReflectionsTraceRays())
			{
				reflectionScope.emplace(drawList, "Reflections", "Ray-traced reflections: a ray per pixel (at half the viewport's size, "
					"or at its full size) leaves the surface as a reflection does and brings back the light of what it hits, lit "
					"with shadow rays and the probes; then the average over the frames, and a pass to the viewport's size that "
					"blurs by the surface's roughness. Surfaces above the max roughness get no ray.");
			}
			else if (s_HasLastSceneColor && s_RenderSettings.Reflections.Enabled && s_RenderSettings.Reflections.ScreenSpace)
			{
				reflectionScope.emplace(drawList, "Reflections", "Screen-space reflections (no ray tracing): a ray per pixel (at half "
					"the viewport's size, or at its full size) is followed through the depth buffer until it is behind what is drawn "
					"there; its color comes from the last frame's picture. Then the average over the frames, and a pass to the "
					"viewport's size that blurs by the surface's roughness.");
			}
			::Camera& reflectionCamera = s_Data.SceneData.SceneCamera.Camera;
			const bool sunShadows = s_Lights.Sun.Enabled && s_Lights.Sun.CastShadows && s_Lights.Sun.Intensity > 0.0f;
			Reflections::ScreenSpaceInputs screenSpace;
			if (s_HasLastSceneColor)
			{
				screenSpace.LastFrame = s_Framebuffer->GetRHIColorTexture();
				// (as the scene pass left it: ScenePass::End)
				s_FrameList->BeginTrackingTextureState(screenSpace.LastFrame, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
			}
			screenSpace.View = reflectionCamera.GetViewMatrix();
			screenSpace.Projection = s_DrawnViewProjection * glm::inverse(reflectionCamera.GetViewMatrix());
			s_Reflections.Record(s_FrameList.Get(), s_RenderSettings.Reflections, s_GBuffer, reflectionCamera.GetViewProjection(), reflectionCamera.GetProjectionMatrix(),
				reflectionCamera.GetPosition(), s_ViewOptions.DebugView == DebugViewReflectionsRaw ? Reflections::Stage::Raw : Reflections::Stage::Final,
				s_Data.FrameSet.Get(), ReflectionsTraceRays() ? s_RayTracing.GetSets() : nullptr, sunShadows, screenSpace);
		}

		passes.Next("Ambient occlusion, reflections");

		Ref<Framebuffer> framebuffer = s_Framebuffer;
		uint32_t width = framebuffer->GetWidth();
		uint32_t height = framebuffer->GetHeight();
		RHI::Texture* sceneColor = framebuffer->GetRHIColorTexture();
		RHI::Texture* sceneDepth = framebuffer->GetRHIDepthTexture();
		RHI::BindingSet* frameSet = s_Data.FrameSet.Get(); // set 0 (per frame: camera, scene data, environment maps), for all its draws

		Profiler::BeginScope(drawList, "Scene", "The main view, in HDR (16-bit float color): the skybox, the meshes "
			"with full PBR lighting (image-based light, the sun, point and spot lights, shadows), then the water and the grid.");
		// Through the RHI (R3.3b): the scene framebuffer's color cleared, the prepass's depth kept
		PassHelpers::DrawState scene;
		scene.CommandList = s_FrameList.Get();
		ScenePass::Target sceneTarget;
		sceneTarget.Color = sceneColor;
		sceneTarget.Depth = sceneDepth;
		sceneTarget.ClearColor = RHI::Color(0.1f, 0.1f, 0.1f, 1.0f); // (the skybox covers what no mesh does)
		sceneTarget.KeepDepth = !skipsPrepass;                       // the prepass's
		Decals::Prepare(s_ScenePass.GetFramebufferInfo()); // (before the first bullet hole or skid mark: not while the player waits)
		Trails::Prepare(s_ScenePass.GetFramebufferInfo());
		s_ScenePass.Begin(scene, sceneTarget);

		if (skipsPrepass)
		{
			// The depth first, in this same pass: a phone's GPU keeps it in its tile memory, where the prepass writes its images out to
			// the memory and reads them back. Nearest first, the view models before all, as there
			Profiler::Scope depthScope(drawList, "Depth First", "The depth of every mesh in the camera's view, without colors: "
				"each pixel is then shaded once; and the terrains, shaded. For phones, in place of the G-buffer prepass.");
			for (const SubmittedModel& submitted : s_SubmittedViewModels)
			{
				RecordModel(scene, submitted, MeshPass::Scene, true, true);
			}
			SortNearestFirst(s_Data.SceneData.SceneCamera.Camera.GetPosition());
			for (const auto& [distance, index] : s_NearestFirst)
			{
				if (!IsTerrain(s_SubmittedModels[index]))
				{
					RecordModel(scene, s_SubmittedModels[index], MeshPass::Scene, false, true);
				}
			}
			RecordInstanced(scene, MeshInstancing::GetDraws(), MeshInstancing::GetInstanceBuffer(), InstancedPass::SceneDepth);
			if (s_ViewOptions.Foliage)
			{
				RecordInstanced(scene, FoliageRenderer::GetMainViewDraws(), FoliageRenderer::GetMainViewInstanceBuffer(), InstancedPass::SceneDepth, true);
			}
			// A terrain whole, behind them: it has most of a scene's triangles, and hides little of itself (Outpost's: 136 000 of 227 000)
			for (const SubmittedModel& submitted : s_SubmittedModels)
			{
				if (IsTerrain(submitted))
				{
					RecordModel(scene, submitted, MeshPass::Scene, false, true);
				}
			}
		}
		{
			Profiler::Scope skyboxScope(drawList, "Skybox", "The environment map on a cube around the camera: the "
				"background wherever no mesh is drawn (only those pixels are shaded: the prepass's depth hides the rest).");
			Renderer::RenderSkybox(scene);
		}

		{
			Profiler::Scope meshesScope(drawList, "Opaque Meshes", "Every mesh in the camera's view (the others are "
				"culled by their boxes), one draw call per mesh, with its material: the PBR fragment shader runs once for each covered "
				"pixel (the depth test keeps only the surface the G-buffer prepass found in front). Usually the biggest part of the frame.");
			for (const SubmittedModel& submitted : s_SubmittedModels)
			{
				if (!skipsPrepass || !IsTerrain(submitted))
				{
					RecordModel(scene, submitted, MeshPass::Scene);
				}
			}
			RecordInstanced(scene, MeshInstancing::GetDraws(), MeshInstancing::GetInstanceBuffer(), InstancedPass::Scene);
			if (s_ViewOptions.Foliage)
			{
				RecordInstanced(scene, FoliageRenderer::GetMainViewDraws(), FoliageRenderer::GetMainViewInstanceBuffer(), InstancedPass::Scene);
			}
			// The view models last (Shooter E2): their own camera, in front of everything
			for (const SubmittedModel& submitted : s_SubmittedViewModels)
			{
				RecordModel(scene, submitted, MeshPass::Scene, true);
			}
		}
		// The trails' marks on the opaque surfaces (the water and the glass, next, see them)
		if (Trails::HasPoints())
		{
			Profiler::Scope trailsScope(drawList, "Trails", "The trails' marks (skid marks): one draw per trail, two "
				"triangles per piece of ribbon, made from its points in the vertex shader. Multiplied over the opaque meshes: the mark "
				"darkens the lit road under it. Tested against the depth, not written.");
			Trails::Record(scene, s_ScenePass.GetFramebufferInfo(), frameSet, FrameSlot());
		}
		// The decals on the opaque surfaces, before the water and the glass too: paint behind a window or under the water is
		// seen through them. They sample the depth, so the pass pauses for theirs
		auto makeDepthReadable = [&]()
		{
			s_FrameList->SetTextureState(sceneDepth, RHI::AllSubresources, RHI::ResourceStates::DepthRead | RHI::ResourceStates::ShaderResource);
			s_FrameList->CommitBarriers();
		};
		if (Decals::HasDecals())
		{
			const ::Camera& sceneCamera = s_Data.SceneData.SceneCamera.Camera;
			s_ScenePass.Pause(scene);
			makeDepthReadable();
			Decals::Record(s_FrameList.Get(), frameSet, sceneColor, s_GBuffer, sceneCamera.GetProjectionMatrix() * sceneCamera.GetViewMatrix(),
				FrameSlot(), !skipsPrepass);
			s_ScenePass.Continue(scene);
		}
		if (s_Probes.ShowsSpheres())
		{
			Profiler::Scope probesScope(drawList, "Probe Balls", "The probe volume's probes shown as balls (Show Probes): "
				"one camera-facing square per probe, cut to a ball and lit by its probe in the fragment shader.");
			s_Probes.RecordSpheres(scene, frameSet, s_Data.SceneData.SceneCamera.Camera.GetViewMatrix());
		}
		CollectGlassDraws(s_Data.SceneData.SceneCamera.Camera.GetPosition(), nullptr, s_GlassDraws);

		s_SubmittedModels.clear();
		s_SubmittedViewModels.clear();
		s_PreviousDrawTransforms.clear();
		s_DrawTransforms.clear();

		// The water: it looks into the opaque scene drawn so far. The pass pauses, its color and depth are copied for the
		// water to read, and it continues (what it holds kept) for the water and the rest.
		if (s_WaterSettings.Enabled)
		{
			s_ScenePass.Pause(scene);
			{
				Profiler::Scope copyScope(drawList, "Scene Copy", "The render pass ends and the scene's color and depth are "
					"copied, so the water can read what's behind and under it (a shader can't read the image it is drawing into). "
					"A plain memory copy: no draw calls.");
				s_Water.CopyScene(scene.CommandList, sceneColor, sceneDepth);
			}
			s_ScenePass.Continue(scene);

			Profiler::BeginScope(drawList, "Water Volume", "Underwater fog and the water seen from the side: a full-screen "
				"triangle that rewrites every pixel from the scene copy, darkening what's under the water by its depth.");
			s_Water.RecordVolume(scene, frameSet); // underwater fog, the water seen from the side
			Profiler::EndScope(drawList);
			// The water's wireframe: its own toggle (Water panel), or the editor's (Environment panel, Wireframe: All, or
			// Selected while the water is selected), with the editor's line width (as wide as the GPU draws lines)
			WaterSettings waterDrawSettings = s_WaterSettings;
			waterDrawSettings.Wireframe = s_WaterSettings.Wireframe || s_ViewOptions.Overlays.Wireframe == OverlayScopeAll ||
				(s_ViewOptions.Overlays.Wireframe == OverlayScopeSelected && s_WaterEntity != NoEntity && s_ViewOptions.PrimarySelection == s_WaterEntity);
			Profiler::Scope surfaceScope(drawList, "Water Surface", "The water's mesh, moved by the swell: refraction from "
				"the scene copy, the planar reflection, foam and the sun's highlight, mixed by the Fresnel factor. Transparent "
				"without blending: it computes what's behind it.");
			s_Water.Record(scene, frameSet, waterDrawSettings, s_ViewOptions.Overlays.LineWidth);
		}

		// Glass: it looks into everything drawn so far, the water too
		if (!s_GlassDraws.empty())
		{
			RecordGlass(scene, s_Glass, frameSet, s_GlassDraws);
		}

		passes.Next("Scene pass, water, glass");

		// Transparent, so after the opaque meshes and the water
		if (s_ViewOptions.Grid)
		{
			Profiler::Scope gridScope(drawList, "Grid", "The editor's ground grid: one quad, blended over the scene "
				"without writing depth.");
			RenderGrid(scene);
		}

		s_ScenePass.End(scene);
		Profiler::EndScope(drawList); // Scene

		// The light in the air, over the opaque meshes, the water and the glass; the particles then lie over it
		if (VolumetricLight::IsActive(s_VolumetricLightSettings, s_RenderSettings.VolumetricLightSteps))
		{
			const bool lightOnly = s_ViewOptions.DebugView == DebugViewVolumetricLight;
			if (IsSceneColorLit() || lightOnly)
			{
				Profiler::Scope volumetricScope(drawList, "Volumetric Light", "The lamps' and the sun's beams in the air: per pixel of half the "
					"viewport's size a ray to the surface, in steps, each lit by the sun and by its light grid cell's lights through their "
					"shadow maps (a compute pass); two passes that blur the noise away; then a full-screen quad adds it to the scene.");
				const ::Camera& airCamera = s_Data.SceneData.SceneCamera.Camera;
				s_VolumetricLight.Record(s_FrameList.Get(), s_VolumetricLightSettings, s_RenderSettings.VolumetricLightSteps, frameSet, sceneColor,
					s_GBuffer, airCamera.GetViewMatrix(), airCamera.GetProjectionMatrix(), lightOnly);
			}
		}
		else
		{
			s_VolumetricLight.Release();
		}

		// Read from here on: the particles test against it read-only and sample it, the viewport composite samples it (the
		// Linear Depth debug view), the debug drawings test against it in their shader
		makeDepthReadable();
		s_HasLastSceneColor = IsSceneColorLit(); // (for the next frame's reflections)
		if (skipsPrepass)
		{
			recordOcclusionCulling();
		}

		// The particles, over everything drawn so far (the water and the glass too)
		if (Particles::HasEmitters())
		{
			Particles::Record(s_FrameList.Get(), frameSet, sceneColor, s_GBuffer,
				s_Data.SceneData.SceneCamera.Camera.GetViewMatrix(), s_Data.SceneData.SceneCamera.Camera.GetProjectionMatrix(), FrameSlot());
		}

		if (s_EyeAdaptationSettings.Enabled && IsSceneColorLit())
		{
			Profiler::Scope eyeScope(drawList, "Eye Adaptation", "How bright the picture is: one pixel in 16 counted by its "
				"brightness. The CPU reads it a few frames later and moves the exposure slowly toward what the view needs.");
			s_EyeAdaptation.Record(s_FrameList.Get(), sceneColor, FrameSlot());
		}

		if (s_RenderSettings.Bloom.Enabled || !s_BloomChainRendered)
		{
			Profiler::Scope bloomScope(drawList, "Bloom", "The glow around bright light: the brightest parts of the "
				"scene are blurred by shrinking them step by step to small images and growing them back (a mip chain), one "
				"full-screen quad per step.");
			RecordBloomPasses();
		}
		{
			Profiler::Scope overlayScope(drawList, "Editor Overlay", "Editor drawings that aren't part of the scene: "
				"wireframes, normals, bounding boxes, and the selection's silhouette (a mask the composite turns into the outline).");
			RecordEditorOverlayPasses(s_FrameList.Get());
		}
		passes.Next("Particles, bloom, editor drawings");
		{
			Profiler::Scope compositeScope(drawList, "Viewport Composite", "The HDR scene becomes the image you see: "
				"bloom and lens dirt added, exposure, tonemapping to the screen's range, the overlay and the selection outline on top.");
			ViewportCompositePass(drawList);
		}
		passes.Next("Viewport composite, the game's UI");
	}
}

// Editor grid on the ground plane (y = 0), 32 x 32 units, like RenderHazelGrid in SceneHazelEnvMap: in the scene pass
void Renderer::RenderGrid(PassHelpers::DrawState& state)
{
	// The quad spans -1..1 in XY at z = 0.1: lay it on the ground plane (rotated into XZ, lifted back to y = 0) and scale it to 32 x 32
	glm::mat4 transform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.1f, 0.0f)) *
		glm::scale(glm::mat4(1.0f), glm::vec3(16.0f, 1.0f, 16.0f)) *
		glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
	s_ScenePass.DrawGrid(state, s_FrameConstants.ViewCamera.Get(), transform, s_ViewOptions.GridScale, s_ViewOptions.GridSize);
}

static uint32_t BloomLevelSize(uint32_t viewportSize, uint32_t level)
{
	return std::max<uint32_t>(viewportSize >> (level + (s_Bloom.Small ? 2 : 1)), 1);
}

static void CreateBloomTextures()
{
	s_Bloom.Small = s_RenderSettings.SmallBloom;
	for (uint32_t i = 0; i < s_MaxBloomLevels; i++)
	{
		s_Bloom.Down[i] = nullptr; // (freed after the frames that use them)
		if (i < s_MaxBloomLevels - 1)
		{
			s_Bloom.Up[i] = nullptr;
		}
	}
	for (uint32_t i = 0; i < s_Bloom.GetLevelCount(); i++)
	{
		RHI::TextureDesc desc;
		desc.Width = BloomLevelSize(s_ViewportWidth, i);
		desc.Height = BloomLevelSize(s_ViewportHeight, i);
		desc.Format = RHI::Format::RGBA16_FLOAT;
		desc.IsRenderTarget = true;
		// Between its passes, read by the next pass and the composite
		desc.InitialState = RHI::ResourceStates::ShaderResource;
		desc.KeepInitialState = true;
		desc.DebugName = "BloomDown" + std::to_string(i);
		s_Bloom.Down[i] = RHI::GetDevice()->CreateTexture(desc);
		if (i < s_Bloom.GetLevelCount() - 1)
		{
			desc.DebugName = "BloomUp" + std::to_string(i);
			s_Bloom.Up[i] = RHI::GetDevice()->CreateTexture(desc);
		}
	}
	s_Bloom.Sets.clear();
	s_BloomChainRendered = false; // new images: no content until the chain is rendered
}

static void CreateBloomResources()
{
	CreateBloomTextures();

	// Its textures (binding 0, and 1 the upsample's smaller level), its sampler, the draw constants
	RHI::BindingLayoutDesc layoutDesc;
	layoutDesc.Visibility = RHI::ShaderType::Fragment;
	layoutDesc.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 1),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, 32) };
	PassHelpers::AddSamplers(layoutDesc, { PassHelpers::SharedSampler::LinearClamp });
	s_Bloom.Pass.Create("BloomPass", { layoutDesc }, PassHelpers::QuadRenderState());

	try
	{
		s_BloomDirtTexture = Texture2D::Create(TEXTURES_DIR "/dirt.png", true);
	}
	catch (...)
	{
		Log::GetLogger()->warn("Lens dirt texture 'Textures/dirt.png' could not be loaded.");
	}
	if (!s_BloomDirtTexture)
	{
		s_BloomDirtTexture = RenderServices::GetWhiteTexture();
	}
}

// Called after the viewport framebuffers were resized: new textures (the old ones are freed after the frames that use them)
static void ResizeBloomResources()
{
	CreateBloomTextures();
}

// Which textures every bloom pass reads, in the order RecordBloomPasses draws them
static void CreateBloomBindingSets(RHI::Texture* scene)
{
	s_Bloom.Sets.clear();
	auto addPass = [&](RHI::Texture* texture, RHI::Texture* bloomTexture)
	{
		RHI::BindingSetDesc desc;
		desc.Bindings = { RHI::BindingSetItem::Texture(0, texture), RHI::BindingSetItem::Texture(1, bloomTexture),
			RHI::BindingSetItem::DrawConstants(0, 32) };
		PassHelpers::AddSamplers(desc, { PassHelpers::SharedSampler::LinearClamp });
		s_Bloom.Sets.push_back(s_Bloom.Pass.CreateBindingSet(desc));
	};
	addPass(scene, scene); // prefilter: scene -> down 0 (binding 1 only read by the upsample passes, but every binding needs a texture)
	const int levels = (int)s_Bloom.GetLevelCount();
	for (int i = 1; i < levels; i++)
	{
		addPass(s_Bloom.Down[i - 1].Get(), s_Bloom.Down[i - 1].Get()); // down i-1 -> down i
	}
	for (int i = levels - 2; i >= 0; i--)
	{
		// up i = down i + (the smallest level, or up i+1) upsampled
		addPass(s_Bloom.Down[i].Get(), i == levels - 2 ? s_Bloom.Down[i + 1].Get() : s_Bloom.Up[i + 1].Get());
	}
	s_Bloom.SetsScene = scene;
}

// Prefilter, downsample and upsample passes (BloomPass.glsl), each a fullscreen quad drawn into one level of the chain,
// recorded on the frame's command list. Each level is back in ShaderResource after its pass, for the next pass to sample
static void RecordBloomPasses()
{
	if (!s_RenderSettings.Bloom.Enabled && s_BloomChainRendered)
	{
		return; // the composite multiplies the (old) bloom by 0
	}
	RHI::CommandList* commandList = s_FrameList.Get();
	RHI::Texture* scene = s_Framebuffer->GetRHIColorTexture();
	RHI::GraphicsPipeline* pipeline = scene ? s_Bloom.Pass.GetPipeline(RHI::Format::RGBA16_FLOAT) : nullptr;
	if (!pipeline)
	{
		return; // (logged where it failed)
	}
	if (s_Bloom.Sets.empty() || s_Bloom.SetsScene != scene)
	{
		CreateBloomBindingSets(scene);
	}
	// As the scene's Vulkan render passes leave it (R3 moves them into the RHI)
	commandList->BeginTrackingTextureState(scene, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);

	struct BloomUniforms
	{
		glm::vec4 Params;
		float UpsampleScale;
		float Exposure;
		int Mode;
		float Padding;
	} uniforms;
	static_assert(sizeof(BloomUniforms) == 32, "layout mismatch with the Uniforms block of BloomPass.glsl");
	float knee = std::max(s_RenderSettings.Bloom.Knee, 1.0e-4f);
	float threshold = s_RenderSettings.Bloom.Threshold;
	uniforms.Params = { threshold, threshold - knee, knee * 2.0f, 0.25f / knee };
	uniforms.UpsampleScale = s_RenderSettings.Bloom.UpsampleScale;
	uniforms.Exposure = GetViewExposure();
	uniforms.Padding = 0.0f;
	enum { ModePrefilter = 0, ModeDownsample = 1, ModeUpsample = 2 };

	uint32_t pass = 0;
	auto drawPass = [&](RHI::Texture* target, int mode)
	{
		RHI::BindingSet* set = s_Bloom.Sets[pass++].Get();
		const uint32_t width = target->GetDesc().Width;
		const uint32_t height = target->GetDesc().Height;
		commandList->SetResourceStatesForBindingSet(set);
		PassHelpers::BeginRenderPass(commandList, target, RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 1.0f), nullptr, "Bloom");
		Profiler::CountRenderPass(width, height);
		uniforms.Mode = mode;
		PassHelpers::DrawQuad(commandList, pipeline, { set }, width, height, &uniforms, sizeof(uniforms));
		Profiler::CountDraw(s_Data.QuadIndexBuffer->GetCount() / 3);
		commandList->EndRenderPass();
		commandList->SetTextureState(target, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	};
	drawPass(s_Bloom.Down[0].Get(), ModePrefilter);
	const int levels = (int)s_Bloom.GetLevelCount();
	for (int i = 1; i < levels; i++)
	{
		drawPass(s_Bloom.Down[i].Get(), ModeDownsample);
	}
	for (int i = levels - 2; i >= 0; i--)
	{
		drawPass(s_Bloom.Up[i].Get(), ModeUpsample);
	}
	commandList->CommitBarriers();

	s_BloomChainRendered = true;
}

// Draws s_Framebuffer (linear HDR) into s_ViewportCompositeFramebuffer with exposure, ACES tonemapping and gamma
// (Resources/Shaders/SceneComposite.glsl). The Viewport panel shows the result.
// The debug overlay's frame numbers: the profiler's last finished frame and this frame's culling
int Renderer::GetDisplayRefreshRate()
{
	return Application::Get()->GetWindow()->GetDisplayMode().RefreshRate; // (a variable refresh monitor, G-Sync or FreeSync: its highest)
}

// The window's present mode as the debug overlay says it: with VSync the frame rate stops at the display's refresh rate
// (shown with it: FPS at that number means VSync holds the game back)
static std::string DescribeVSync(const RHI::Swapchain* swapchain, int refreshRate)
{
	const std::string hz = refreshRate > 0 ? ", " + std::to_string(refreshRate) + " Hz" : std::string();
	if (!swapchain)
	{
		return "?" + hz;
	}
	switch (swapchain->GetPresentMode())
	{
		case RHI::PresentMode::VSync:        return (swapchain->GetDesc().VSyncEnabled ? "on" : "on (no other mode)") + hz;
		case RHI::PresentMode::VSyncRelaxed: return "on (relaxed)" + hz;
		case RHI::PresentMode::Mailbox:      return "off (mailbox)" + hz;
		case RHI::PresentMode::Immediate:    return "off (immediate, may tear)" + hz;
		default:                             return "?" + hz;
	}
}

// What the passes whose names start with one of prefixes cost inside the viewport composite's scope (the texture cameras' passes
// of the same names are inside their own scopes)
static double GetCompositePassesMs(const Profiler::FrameResults& results, std::initializer_list<const char*> prefixes)
{
	double ms = 0.0;
	int compositeDepth = -1;
	for (const Profiler::ScopeResult& scope : results.Scopes)
	{
		if (compositeDepth < 0)
		{
			compositeDepth = scope.Name == "Viewport Composite" ? (int)scope.Depth : -1;
		}
		else if ((int)scope.Depth <= compositeDepth)
		{
			break;
		}
		else if (std::any_of(prefixes.begin(), prefixes.end(), [&](const char* prefix) { return scope.Name.rfind(prefix, 0) == 0; }))
		{
			ms += scope.SmoothedGpuMs;
		}
	}
	return ms;
}

// The main view's antialiasing in words, with what its passes cost
static std::string DescribeAntialiasing(const Profiler::FrameResults& results)
{
	const AntialiasingMode mode = GetViewAntialiasing();
	if (mode == AntialiasingMode::Off || !results.Valid)
	{
		return GetAntialiasingModeName(mode);
	}
	const double ms = GetCompositePassesMs(results, { "FXAA", "SMAA ", "TAA " });
	// Its share of the whole frame: the time the FPS row shows
	const double frameMs = Profiler::GetSmoothedCpuFrameMs();
	char text[64];
	snprintf(text, sizeof(text), "%s, %.2f ms  %.1f %%", GetAntialiasingModeName(mode), ms, frameMs > 0.0 ? 100.0 * ms / frameMs : 0.0);
	return text;
}

static bool IsRenderScaleAutomatic();

// The render scale in words: "100 %", "75 %, 1920 x 1080 scaled up by TAA" ("auto 75 %": lowered for the GPU's speed), with the Upscaler's cost when it does it
static std::string DescribeRenderScale(const Profiler::FrameResults& results)
{
	char text[96];
	const bool lowered = IsRenderScaleAutomatic() && s_RenderSettings.RenderScale < Quality::Apply(s_QualityTier, RenderSettings()).RenderScale;
	int length = snprintf(text, sizeof(text), "%s%.0f %%", lowered ? "auto " : "", s_RenderSettings.RenderScale * 100.0f);
	if (s_RenderSize != glm::uvec2(s_ViewportWidth, s_ViewportHeight))
	{
		length += snprintf(text + length, sizeof(text) - length, ", %u x %u scaled up", s_RenderSize.x, s_RenderSize.y);
		if (GetViewAntialiasing() == AntialiasingMode::TAA)
		{
			snprintf(text + length, sizeof(text) - length, " by TAA");
		}
		else if (IsUpscaling() && results.Valid)
		{
			snprintf(text + length, sizeof(text) - length, ", %.2f ms", GetCompositePassesMs(results, { "Upscale" }));
		}
	}
	return text;
}

static DebugOverlayFrame GatherDebugOverlayFrame()
{
	DebugOverlayFrame frame;
	Window* window = Application::Get()->GetWindow();
	{
		const RHI::DeviceInfo& device = RHI::GetDevice()->GetDeviceInfo();
		frame.API = device.APIName;
		frame.RunsOn = device.GraphicsAPI == RHI::GraphicsAPI::WEBGPU ? device.NativeAPI : "";
		frame.Device = device.Name;
		frame.Driver = device.Vendor.empty() ? device.Driver : device.Vendor + " " + device.Driver;
	}
	frame.VSync = DescribeVSync(RHI::GetDevice()->GetSwapchain(), Renderer::GetDisplayRefreshRate());
	frame.FramesInFlight = RHI::GetDevice()->GetFramesInFlight();
	// Without a game (the editor in Edit) the player's setting isn't in force: High draws the scene as it was made
	frame.Quality = std::string(GetQualityTierName(s_QualityTier)) + (s_DebugOverlayHasGame ? "" : " (the scene as made)");
	{
		const int limit = FrameLimiter::GetActiveLimit();
		const std::string reason = FrameLimiter::GetActiveReason();
		frame.FrameRateLimit = (limit > 0 ? std::to_string(limit) : std::string("off")) + (reason.empty() ? "" : " (" + reason + ")");
	}
	if (const Particles::Stats& particles = Particles::GetStats(); particles.Emitters > 0)
	{
		frame.Particles = "about " + std::to_string(particles.Alive) + " alive, " + std::to_string(particles.Emitters) +
			(particles.Emitters == 1 ? " emitter" : " emitters") + " (" + std::to_string(particles.Emitting) + " emitting)";
	}
	if (const Decals::Stats& decals = Decals::GetStats(); decals.Placed + decals.Spawned > 0)
	{
		frame.Decals = std::to_string(decals.Drawn) + " drawn (" + std::to_string(decals.Placed) + " placed, " + std::to_string(decals.Spawned) + " spawned)";
	}
	if (const FoliageRenderer::Stats& foliage = FoliageRenderer::GetStats(); foliage.Copies > 0)
	{
		// (a scope's zoom keeps far copies as models: E10)
		frame.Foliage = std::to_string(foliage.CopiesDrawn) + " as models, " + std::to_string(foliage.ImpostorsDrawn) + " as impostors (" +
			std::to_string(foliage.Fading) + " fading)";
	}
	if (const Trails::Stats& trails = Trails::GetStats(); trails.Trails > 0)
	{
		frame.Trails = std::to_string(trails.Points) + " points, " + std::to_string(trails.Trails) + (trails.Trails == 1 ? " trail" : " trails") +
			" (" + std::to_string(trails.Emitting) + " emitting)";
	}
	{
		// The lights (s_Lights: the scene's, then this frame's flashes among the point lights)
		DebugOverlayFrame::Lights& l = frame.LightCounts;
		l.Valid = true;
		l.Sun = s_LightEntities.Sun != NoEntity;
		l.SunOn = l.Sun && s_Lights.Sun.Enabled;
		l.SunIntensity = s_Lights.Sun.Intensity;
		l.SunShadows = l.SunOn && s_Lights.Sun.CastShadows;
		const size_t scenePoints = s_Lights.PointLights.size() - std::min(s_FlashLightCount, s_Lights.PointLights.size());
		for (size_t i = 0; i < s_Lights.PointLights.size(); i++)
		{
			const PointLight& light = s_Lights.PointLights[i];
			if (i >= scenePoints)
			{
				l.Flashes += light.Enabled ? 1 : 0;
				continue;
			}
			l.Point++;
			l.PointOn += light.Enabled ? 1 : 0;
			l.PointShadowed += light.Enabled && light.CastShadows ? 1 : 0;
		}
		for (const SpotLight& light : s_Lights.SpotLights)
		{
			l.Spot++;
			l.SpotOn += light.Enabled ? 1 : 0;
			l.SpotShadowed += light.Enabled && light.CastShadows ? 1 : 0;
		}
		l.MaxPoint = LightsGPU::MaxPointLights;
		l.MaxSpot = LightsGPU::MaxSpotLights;
		l.PointShadowsSeen = s_LocalShadowSlots.PointsSeen;
		l.SpotShadowsSeen = s_LocalShadowSlots.SpotsSeen;
		l.PointShadowsDrawn = s_LocalShadowSlots.PointCount;
		l.SpotShadowsDrawn = s_LocalShadowSlots.SpotCount;
	}
	const Profiler::FrameResults& results = Profiler::GetResults();
	frame.Fps = Profiler::GetFps();
	frame.CpuMs = Profiler::GetSmoothedCpuFrameMs();
	frame.Antialiasing = DescribeAntialiasing(results);
	frame.RenderScale = DescribeRenderScale(results);
	frame.Level = RHI::IsBasicLevel() ? RHI::GetBasicReason() == "--basic" ? "Basic (--basic)" : RHI::GetBasicReason() == RHI::BasicForPhone ? "Basic (a phone)" : "Basic (the GPU has no more)" : "";
	frame.SwitchedOff = RHI::DescribeSwitchedOff();
	frame.GpuHealth = RHI::DescribeGpuHealth();
	{
		const std::string slowedBy = RHI::GetGpuHealth().SlowedBy;
		frame.GpuIsSlowed = !slowedBy.empty() && slowedBy != "its power limit"; // (usual for a card with much to do)
	}
	frame.GpuValid = results.Valid;
	frame.GpuMs = results.SmoothedGpuMs;
	frame.History = Profiler::GetCpuHistory().data();
	frame.HistorySize = Profiler::HistorySize;
	frame.HistoryOffset = Profiler::GetHistoryOffset();
	frame.Draws = results.Draws;
	frame.Triangles = results.Triangles;
	frame.Meshes = s_CullingStats.Meshes;
	frame.Culled = s_CullingStats.Culled;
	frame.Hidden = s_CullingStats.Hidden;
	for (const Profiler::ScopeResult& scope : results.Scopes)
	{
		if (scope.Depth == 0)
		{
			frame.Passes.push_back({ scope.Name, scope.SmoothedGpuMs });
		}
	}
	// The CPU's stages, each main loop stage followed by its own
	const std::vector<CpuStats::Stage>& cpuStages = CpuStats::GetStages();
	for (const CpuStats::Stage& top : cpuStages)
	{
		if (!top.Parent.empty())
		{
			continue;
		}
		frame.CpuStages.push_back({ top.Name, top.SmoothedMs, false });
		for (const CpuStats::Stage& stage : cpuStages)
		{
			if (stage.Parent == top.Name)
			{
				frame.CpuStages.push_back({ stage.Name, stage.SmoothedMs, true });
			}
		}
	}

	// The cameras' shares (7.5): each render texture camera's scope (inside Render Textures), averaged over every frame
	// (0 in the frames it doesn't draw: the profiler averages a scope only over the frames that have it), and the main
	// camera's: the rest of the frame
	static std::unordered_map<EntityID, double> s_CameraGpuMs;
	std::unordered_map<EntityID, double> cameraGpuMs;
	double textureCamerasMs = 0.0;
	for (EntityID camera : s_TextureViews.GetCameras())
	{
		const std::string label = TextureViews::GetCameraLabel(camera);
		double ms = 0.0;
		for (const Profiler::ScopeResult& scope : results.Scopes)
		{
			if (scope.Depth == 1 && scope.Name == label)
			{
				ms = scope.GpuMs;
				break;
			}
		}
		auto previous = s_CameraGpuMs.find(camera);
		const double smoothed = previous == s_CameraGpuMs.end() ? ms : previous->second + (ms - previous->second) * 0.05; // as the profiler
		cameraGpuMs[camera] = smoothed;
		frame.Cameras.push_back({ label, smoothed });
		textureCamerasMs += smoothed;
	}
	s_CameraGpuMs = std::move(cameraGpuMs);
	if (!frame.Cameras.empty())
	{
		frame.Cameras.insert(frame.Cameras.begin(), { "Main camera", std::max(frame.GpuMs - textureCamerasMs, 0.0) });
	}
	return frame;
}

// The main view's antialiasing this frame: the scene's; the views of SMAA's and TAA's passes need them, and the other debug
// views show their data as it is
static AntialiasingMode GetViewAntialiasing()
{
	if (s_ViewOptions.DebugView == DebugViewSMAAEdges || s_ViewOptions.DebugView == DebugViewSMAAWeights)
	{
		return AntialiasingMode::SMAA;
	}
	if (s_ViewOptions.DebugView == DebugViewTAARejection)
	{
		return AntialiasingMode::TAA;
	}
	return s_ViewOptions.DebugView == DebugViewOff ? s_RenderSettings.Antialiasing : AntialiasingMode::Off;
}

// The scene's picture is smaller than the view and gets a pass that enlarges it well. The debug views that show data as it is
// don't: the composite draws them straight at the view's size
static bool IsUpscaling()
{
	return s_RenderSize != glm::uvec2(s_ViewportWidth, s_ViewportHeight) &&
		(s_ViewOptions.DebugView == DebugViewOff || GetViewAntialiasing() != AntialiasingMode::Off);
}

// Nobody chose a render scale, and a game runs: the GPU's speed decides
static bool IsRenderScaleAutomatic()
{
	return s_AutoRenderScaleFps > 0 && s_ViewOptions.RenderScale <= 0.0f && s_RenderScale <= 0.0f;
}

// The render scale to draw with: the view's (to compare), else the player's, else the quality tier's or, automatic, a lower one
static float ChooseRenderScale(float tierScale)
{
	const float automatic = IsRenderScaleAutomatic() ? std::min(tierScale, s_AutoRenderScale.Get()) : tierScale;
	const float scale = s_ViewOptions.RenderScale > 0.0f ? s_ViewOptions.RenderScale : s_RenderScale > 0.0f ? s_RenderScale : automatic;
	return std::clamp(scale, Upscaler::MinScale, 1.0f);
}

// How much slower than it is the automatic render scale takes the GPU for: 1, or a test's (--slow-gpu <factor>[:<seconds>]: slow and
// fast in turn, that long each)
static float GetPretendedSlowness()
{
	const ApplicationCommandLine& options = Application::Get()->GetCommandLine();
	if (options.SlowGpu <= 1.0f)
	{
		return 1.0f;
	}
	static const auto start = std::chrono::steady_clock::now();
	const float time = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
	return options.SlowGpuSeconds > 0.0f && std::fmod(time, 2.0f * options.SlowGpuSeconds) < options.SlowGpuSeconds ? 1.0f : options.SlowGpu;
}

// The automatic render scale, from the last measured frame (none without the GPU's timestamps: it stays the quality tier's)
static void UpdateAutoRenderScale(float tierScale)
{
	static auto last = std::chrono::steady_clock::now();
	static uint64_t lastFrame = 0;
	const auto now = std::chrono::steady_clock::now();
	const float seconds = std::chrono::duration<float>(now - last).count();
	last = now;
	if (!IsRenderScaleAutomatic())
	{
		s_AutoRenderScale.Reset(tierScale);
		return;
	}
	const Profiler::FrameResults& results = Profiler::GetResults();
	const bool isNew = results.Valid && results.FrameNumber != lastFrame;
	lastFrame = results.FrameNumber;
	const float budgetMs = 1000.0f / (float)s_AutoRenderScaleFps;
	const float before = s_AutoRenderScale.Get();
	if (s_AutoRenderScale.Update(isNew ? (float)results.GpuMs * GetPretendedSlowness() : 0.0f, seconds, budgetMs, tierScale))
	{
		const float scale = s_AutoRenderScale.Get();
		Log::GetLogger()->info("Render scale: {0:.0f} % to {1:.0f} %, automatic: {2}", before * 100.0f, scale * 100.0f, before != tierScale && scale == tierScale ?
			"the GPU has room again" : fmt::format("the GPU's frame took {0:.1f} ms, {1:.1f} are there for {2} fps", s_AutoRenderScale.GetMeasuredMs(), budgetMs, s_AutoRenderScaleFps));
	}
}

// The scene's size this frame, before anything of the frame uses it; another one: its images are made again (as for a resize)
static void UpdateRenderSize()
{
	UpdateAutoRenderScale(s_RenderSettings.RenderScale);
	const float scale = s_RenderSettings.RenderScale = ChooseRenderScale(s_RenderSettings.RenderScale);
	const glm::uvec2 size = glm::max(glm::uvec2(glm::round(glm::vec2((float)s_ViewportWidth, (float)s_ViewportHeight) * scale)), glm::uvec2(1));
	if (size != s_RenderSize)
	{
		s_RenderSize = size;
		Renderer::s_ViewportFBNeedsResize = true;
	}
}

// The bindings of Include/Samplers.glslh's shared samplers (set 0 of the shaders that read textures)
static constexpr uint32_t SamplerLinearRepeat = 18, SamplerLinearClamp = 19, SamplerNearestClamp = 20;

// The composite's RHI objects (s_CompositeRHI): its shaders from the shader library's SPIR-V, its binding layout, samplers,
// and the command list
static void CreateViewportCompositeRHI()
{
	RHI::Device* device = RHI::GetDevice();
	s_CompositeRHI.VertexShader = PassHelpers::LoadShader("ViewportComposite", RHI::ShaderType::Vertex);
	s_CompositeRHI.FragmentShader = PassHelpers::LoadShader("ViewportComposite", RHI::ShaderType::Fragment);
	if (!s_CompositeRHI.VertexShader || !s_CompositeRHI.FragmentShader)
	{
		return;
	}

	// The quad's vertices (s_Data.QuadVertexBuffer): a position and a texture coordinate
	RHI::VertexAttributeDesc attributes[2];
	attributes[0].Name = "a_Position";
	attributes[0].Format = RHI::Format::RGB32_FLOAT;
	attributes[0].ElementStride = 5 * sizeof(float);
	attributes[1].Name = "a_TexCoord";
	attributes[1].Format = RHI::Format::RG32_FLOAT;
	attributes[1].Offset = 3 * sizeof(float);
	attributes[1].ElementStride = 5 * sizeof(float);
	s_CompositeRHI.VertexInput = device->CreateVertexInputLayout(attributes, 2, s_CompositeRHI.VertexShader.Get());

	RHI::BindingLayoutDesc layoutDesc;
	layoutDesc.Visibility = RHI::ShaderType::Fragment;
	for (uint32_t slot = 0; slot < ViewportCompositeRHI::TextureCount; slot++)
	{
		layoutDesc.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, slot));
	}
	for (uint32_t slot : { SamplerLinearRepeat, SamplerLinearClamp, SamplerNearestClamp })
	{
		layoutDesc.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::Sampler, slot));
	}
	layoutDesc.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, 64)); // CompositeUniforms
	s_CompositeRHI.BindingLayout = device->CreateBindingLayout(layoutDesc);

	// The samplers its textures had (a framebuffer's, the lens dirt's, the G-buffer's and the ray-traced images')
	RHI::SamplerDesc samplerDesc;
	samplerDesc.MaxLod = 1.0f;
	samplerDesc.DebugName = "Viewport composite: linear clamp";
	s_CompositeRHI.LinearClamp = device->CreateSampler(samplerDesc);
	samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = RHI::SamplerAddressMode::Wrap;
	samplerDesc.MaxLod = 1000.0f;
	samplerDesc.DebugName = "Viewport composite: linear repeat";
	s_CompositeRHI.LinearRepeat = device->CreateSampler(samplerDesc);
	samplerDesc = RHI::SamplerDesc();
	samplerDesc.MinFilter = samplerDesc.MagFilter = samplerDesc.MipFilter = false;
	samplerDesc.MaxLod = 0.0f;
	samplerDesc.DebugName = "Viewport composite: nearest clamp";
	s_CompositeRHI.NearestClamp = device->CreateSampler(samplerDesc);

}

// The pipeline for a target of these formats (the composite's framebuffer, or the antialiasing's input)
static RHI::GraphicsPipeline* GetViewportCompositePipeline(RHI::Texture* color, RHI::Texture* depth)
{
	RHI::FramebufferInfo info;
	info.ColorFormats = { color->GetDesc().Format };
	info.DepthFormat = depth ? depth->GetDesc().Format : RHI::Format::UNKNOWN;
	for (const auto& [pipelineInfo, pipeline] : s_CompositeRHI.Pipelines)
	{
		if (pipelineInfo.ColorFormats == info.ColorFormats && pipelineInfo.DepthFormat == info.DepthFormat)
		{
			return pipeline.Get();
		}
	}
	RHI::GraphicsPipelineDesc desc;
	desc.VertexInputLayout = s_CompositeRHI.VertexInput;
	desc.VS = s_CompositeRHI.VertexShader;
	desc.FS = s_CompositeRHI.FragmentShader;
	desc.RenderState.RasterState.CullMode = RHI::RasterCullMode::None;
	desc.RenderState.DepthStencilState.DepthTestEnable = false; // (the quad covers the target; nothing after it reads the depth)
	desc.RenderState.DepthStencilState.DepthWriteEnable = false;
	desc.BindingLayouts = { s_CompositeRHI.BindingLayout };
	RHI::GraphicsPipelineHandle pipeline = RHI::GetDevice()->CreateGraphicsPipeline(desc, info);
	s_CompositeRHI.Pipelines.push_back({ info, pipeline });
	return pipeline.Get();
}

// Its textures (the first TextureCount bindings), in the order of ViewportComposite.glsl's bindings. One that isn't there
// (the G-buffer before it is made): the white texture (only the debug views read these)
static std::array<RHI::Texture*, ViewportCompositeRHI::TextureCount> GetViewportCompositeTextures()
{
	auto color = [](const Ref<Framebuffer>& framebuffer) { return framebuffer->GetRHIColorTexture(); };
	RHI::Texture* white = RenderServices::GetWhiteTexture()->GetRHITexture();
	auto orWhite = [&](RHI::Texture* texture) { return texture ? texture : white; };
	const bool gbuffer = s_GBuffer.IsValid();
	return {
		color(s_Framebuffer),
		s_Bloom.Up[0].Get(),
		orWhite(s_BloomDirtTexture->GetRHITexture()),
		color(s_OverlayFramebuffer),
		color(s_SelectionMaskFramebuffer),
		gbuffer ? orWhite(s_GBuffer.GetNormalRoughnessTexture()) : white,
		gbuffer ? orWhite(s_GBuffer.GetMotionTexture()) : white,
		gbuffer ? orWhite(s_GBuffer.GetDepthTexture()) : white,
		orWhite(s_RayTracing.GetViewTexture()),
		orWhite(s_PathTracer.GetImageTexture()),
		orWhite(s_Reflections.GetReflectionTexture()),
	};
}

// The binding set of these textures (made again when one of them is another one: a resize, a new lens dirt texture)
static RHI::BindingSet* GetViewportCompositeBindingSet(const std::array<RHI::Texture*, ViewportCompositeRHI::TextureCount>& textures)
{
	if (s_CompositeRHI.BindingSet && textures == s_CompositeRHI.SetTextures)
	{
		return s_CompositeRHI.BindingSet.Get();
	}
	RHI::BindingSetDesc desc;
	for (uint32_t slot = 0; slot < ViewportCompositeRHI::TextureCount; slot++)
	{
		desc.Bindings.push_back(RHI::BindingSetItem::Texture(slot, textures[slot]));
	}
	desc.Bindings.push_back(RHI::BindingSetItem::Sampler(SamplerLinearRepeat, s_CompositeRHI.LinearRepeat.Get()));
	desc.Bindings.push_back(RHI::BindingSetItem::Sampler(SamplerLinearClamp, s_CompositeRHI.LinearClamp.Get()));
	desc.Bindings.push_back(RHI::BindingSetItem::Sampler(SamplerNearestClamp, s_CompositeRHI.NearestClamp.Get()));
	desc.Bindings.push_back(RHI::BindingSetItem::DrawConstants(0, 64));
	s_CompositeRHI.BindingSet = RHI::GetDevice()->CreateBindingSet(desc, s_CompositeRHI.BindingLayout.Get());
	s_CompositeRHI.SetTextures = textures;
	return s_CompositeRHI.BindingSet.Get();
}

// Whether the last pass of the picture (the enlargement, then the UI) can draw into the window's back buffer itself, not into an
// image that CompositePass then copies there: on a phone each pass over the whole screen costs over a millisecond. Only the
// simple enlargement can turn the picture as the screen is; the editor shows the image in its Viewport panel
static RHI::Texture* DrawsIntoWindow(bool spatial, bool overlay, uint32_t width, uint32_t height, PassHelpers::PictureTarget& target)
{
	RHI::Swapchain* swapchain = RHI::GetDevice()->GetSwapchain();
	RHI::Texture* backBuffer = swapchain && !s_RecordUserInterface && spatial && !overlay && s_Upscaler.IsSimple() ?
		swapchain->GetBackBuffer(swapchain->GetCurrentBackBufferIndex()) : nullptr;
	if (!backBuffer)
	{
		return nullptr;
	}
	PassHelpers::PictureTarget window;
	window.Format = backBuffer->GetDesc().Format;
	window.Size = glm::uvec2(backBuffer->GetDesc().Width, backBuffer->GetDesc().Height);
	window.Turns = swapchain->GetQuarterTurns();
	window.Flipped = true;
	const glm::uvec2 upright = window.Turns % 2 == 1 ? glm::uvec2(window.Size.y, window.Size.x) : window.Size;
	if (upright != glm::uvec2(width, height))
	{
		return nullptr; // (the window was resized just now: the image, which CompositePass copies)
	}
	target = window;
	return backBuffer;
}

void Renderer::ViewportCompositePass(RHI::CommandList* commandList)
{
	s_PictureInWindow = false;
	// All through the RHI (R2.1 the tone mapping, R2.3b the antialiasing and the UI), on the frame's command list
	Ref<Framebuffer> framebuffer = s_ViewportCompositeFramebuffer;
	const uint32_t width = framebuffer->GetWidth();
	const uint32_t height = framebuffer->GetHeight();
	const AntialiasingMode antialiasing = s_AntialiasingTarget.Input ? GetViewAntialiasing() : AntialiasingMode::Off;
	RHI::Texture* pictureColor = framebuffer->GetRHIColorTexture();
	// A render scale under 100 %: the composite and SMAA or FXAA at the scene's size, then the enlargement (spatial), or TAA's;
	// the overlay and the selection's outline after it
	const bool upscale = IsUpscaling();
	const bool spatial = upscale && antialiasing != AntialiasingMode::TAA;
	if (spatial && !s_Upscaler.GetInput())
	{
		return; // (not made: logged)
	}
	const glm::uvec2 sceneSize = upscale ? s_RenderSize : glm::uvec2(width, height);
	RHI::Texture* targetColor = antialiasing != AntialiasingMode::Off ? s_AntialiasingTarget.Input.Get() : spatial ? s_Upscaler.GetInput() : pictureColor;

	// The tone mapping's textures, its binding set and pipeline
	const std::array<RHI::Texture*, ViewportCompositeRHI::TextureCount> textures = GetViewportCompositeTextures();
	RHI::BindingSet* bindings = GetViewportCompositeBindingSet(textures);
	RHI::GraphicsPipeline* pipeline = bindings ? GetViewportCompositePipeline(targetColor, nullptr) : nullptr;
	if (!pipeline)
	{
		return; // (logged where it failed)
	}

	// The game UI and the debug overlay over it (one list: the UI's buffers are written once a frame), built first: its
	// textures' states are set before the render pass it is drawn in
	s_UIDrawList.Clear();
	const bool gameUI = s_Scene && s_ViewOptions.UI;
	if (gameUI || s_DebugOverlayShown)
	{
		const glm::vec2 viewSize((float)width, (float)height);
		if (gameUI)
		{
			UILayout::Build(*s_Scene, viewSize, s_UIDrawList);
			if (s_ViewOptions.UIOutlinesInGame)
			{
				UILayout::AddInteractionOverlay(s_UIDrawList, s_ViewOptions.UIHovered, s_ViewOptions.UISelected);
			}
			else if (s_ViewOptions.UIOutlines && s_ViewOptions.PrimarySelection != NoEntity)
			{
				UILayout::AddSelectionOverlay(s_UIDrawList, s_ViewOptions.PrimarySelection);
			}
		}
		if (s_DebugOverlayShown)
		{
			DebugOverlayFrame frame = GatherDebugOverlayFrame();
			// The view's pixels (the editor's viewport, the player's window), the window's after them when they differ
			const auto [windowWidth, windowHeight] = Application::Get()->GetWindow()->GetFramebufferSize();
			frame.Resolution = std::to_string(width) + " x " + std::to_string(height);
			if ((windowWidth != width || windowHeight != height) && windowWidth > 0 && windowHeight > 0)
			{
				frame.Resolution += "  (window " + std::to_string(windowWidth) + " x " + std::to_string(windowHeight) + ")";
			}
			DebugOverlay::Build(s_UIDrawList, viewSize, s_DebugOverlayScale, frame,
				s_DebugOverlayHasGame ? &s_DebugOverlayGame : nullptr, s_DebugOverlaySceneName, s_DebugOverlayProjectName,
				gameUI ? UILayout::GetLeftOfTouchControls(*s_Scene, s_UIDrawList) : 0.0f);
			if (gameUI && DebugOverlay::GetWidth() > 0.0f)
			{
				UILayout::AddTouchControlsAgain(*s_Scene, s_UIDrawList, viewSize.x - DebugOverlay::GetWidth());
			}
		}
	}

	// The states the frame's passes left the inputs in (the scene pass, the overlays and the G-buffer's in ShaderResource,
	// the G-buffer's depth read-only and sampled since the scene pass ended); said again here, for a frame that drew no
	// scene; the lens dirt and the ray-traced images are kept in their initial state by the RHI
	const RHI::ResourceStates inputStates[ViewportCompositeRHI::TextureCount] = {
		RHI::ResourceStates::ShaderResource, RHI::ResourceStates::ShaderResource, RHI::ResourceStates::Unknown, RHI::ResourceStates::ShaderResource,
		RHI::ResourceStates::ShaderResource, RHI::ResourceStates::ShaderResource, RHI::ResourceStates::ShaderResource,
		RHI::ResourceStates::DepthRead | RHI::ResourceStates::ShaderResource, RHI::ResourceStates::Unknown, RHI::ResourceStates::Unknown,
		RHI::ResourceStates::Unknown,
	};
	for (uint32_t i = 0; i < ViewportCompositeRHI::TextureCount; i++)
	{
		if (!textures[i]->GetDesc().KeepInitialState)
		{
			commandList->BeginTrackingTextureState(textures[i], RHI::AllSubresources, inputStates[i]);
		}
	}
	// (The picture's target is cleared: from whatever state it was in. A Vulkan pass of the frame may have read it: the
	// Viewport panel's image, sampled by ImGui in the frame before)
	commandList->BeginTrackingTextureState(pictureColor, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->SetResourceStatesForBindingSet(bindings);
	commandList->CommitBarriers();
	s_UI.Prepare(commandList, s_UIDrawList);

	PassHelpers::BeginRenderPass(commandList, targetColor, RHI::LoadOp::Clear, RHI::Color(0.1f, 0.1f, 0.1f, 1.0f), nullptr, "Viewport composite");
	Profiler::CountRenderPass(sceneSize.x, sceneSize.y);
	RHI::GraphicsState state;
	state.Pipeline = pipeline;
	state.Bindings = { bindings };
	state.VertexBuffers = { { s_Data.QuadVertexBuffer->GetRHIBuffer(), 0, 0 } };
	state.IndexBuffer = { s_Data.QuadIndexBuffer->GetRHIBuffer(), RHI::Format::R32_UINT, 0 };
	RHI::Viewport viewport;
	viewport.MaxX = (float)sceneSize.x;
	viewport.MaxY = (float)sceneSize.y;
	state.Viewport.Viewports = { viewport };
	commandList->SetGraphicsState(state);

	struct CompositeUniforms
	{
		float Exposure;
		float BloomIntensity;
		float BloomDirtIntensity;
		float OutlineWidth;
		glm::vec4 OutlineColor;
		float HuePreservation;
		float RawScene;
		float DebugView;
		float WithoutOverlay;
		glm::vec4 DebugParams;
	} uniforms;
	static_assert(sizeof(CompositeUniforms) == 64, "layout mismatch with the Uniforms block of ViewportComposite.glsl");
	uniforms.Exposure = GetViewExposure();
	uniforms.BloomIntensity = s_RenderSettings.Bloom.Enabled ? s_RenderSettings.Bloom.Intensity : 0.0f;
	uniforms.BloomDirtIntensity = (s_RenderSettings.Bloom.Enabled && s_RenderSettings.Bloom.DirtEnabled) ? s_RenderSettings.Bloom.DirtIntensity : 0.0f;
	uniforms.OutlineWidth = s_ViewOptions.Overlays.Outline ? s_ViewOptions.Overlays.OutlineWidth : 0.0f;
	uniforms.OutlineColor = s_ViewOptions.Overlays.OutlineColor;
	uniforms.HuePreservation = s_TonemapHuePreservation;
	int shadowsOnlyIndex = 0;
	uniforms.RawScene = s_ViewOptions.ShadowsOnly && GetShadowsOnlyLight(shadowsOnlyIndex) != SceneData::LightKind::None ? 1.0f : 0.0f;
	if (s_ViewOptions.DebugView == DebugViewLightGrid)
	{
		uniforms.RawScene = 1.0f; // colors that count: not exposed, not tonemapped
	}
	// The G-buffer views have the numbers of ViewportComposite.glsl's GBufferView (the lighting views are the PBR shaders')
	const glm::mat4& projection = s_Data.SceneData.SceneCamera.Camera.GetProjectionMatrix();
	uniforms.DebugView = s_ViewOptions.DebugView >= DebugViewNormals && s_ViewOptions.DebugView <= DebugViewMotion ? (float)s_ViewOptions.DebugView : 0.0f;
	if (IsRayTracedDebugView(s_ViewOptions.DebugView))
	{
		uniforms.DebugView = 5.0f; // the ray-traced view's image, whichever of the views it holds
	}
	if (s_ViewOptions.DebugView == DebugViewPathTraced)
	{
		uniforms.DebugView = 6.0f; // the path tracer's image in the scene's place (exposed and tonemapped like it)
	}
	if (IsReflectionDebugView(s_ViewOptions.DebugView))
	{
		uniforms.DebugView = 7.0f; // the reflection image, likewise
	}
	uniforms.WithoutOverlay = upscale ? 1.0f : 0.0f;
	uniforms.DebugParams = glm::vec4(projection[2][2], projection[3][2], s_ViewOptions.DebugViewDepthRange, s_ViewOptions.DebugViewMotionScale);
	commandList->SetDrawConstants(uniforms);

	RHI::DrawArguments draw;
	draw.VertexCount = s_Data.QuadIndexBuffer->GetCount();
	commandList->DrawIndexed(draw);
	Profiler::CountDraw(s_Data.QuadIndexBuffer->GetCount() / 3);

	PassHelpers::PictureTarget target; // where the enlargement and the UI go
	target.Format = pictureColor->GetDesc().Format;
	target.Size = glm::uvec2(width, height);
	if (targetColor != pictureColor)
	{
		// The picture smoothed and enlarged into the composite's target, where the UI goes on
		commandList->EndRenderPass();
		commandList->SetTextureState(targetColor, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
		commandList->CommitBarriers();
		const RHI::Color clearColor(0.1f, 0.1f, 0.1f, 1.0f);
		const Antialiasing::Output output = s_ViewOptions.DebugView == DebugViewSMAAEdges ? Antialiasing::Output::Edges :
			s_ViewOptions.DebugView == DebugViewSMAAWeights ? Antialiasing::Output::Weights :
			s_ViewOptions.DebugView == DebugViewTAARejection ? Antialiasing::Output::TAARejection : Antialiasing::Output::Picture;
		if (antialiasing != AntialiasingMode::Off)
		{
			s_Antialiasing.RecordPrepasses(commandList, s_AntialiasingTarget, antialiasing, &s_TemporalFrame);
			s_Antialiasing.PrepareResolve(commandList, s_AntialiasingTarget, antialiasing);
		}
		if (spatial)
		{
			if (antialiasing != AntialiasingMode::Off)
			{
				RHI::Texture* small = s_Upscaler.GetInput();
				PassHelpers::BeginRenderPass(commandList, small, RHI::LoadOp::Clear, clearColor, nullptr, "Antialiasing");
				Profiler::CountRenderPass(sceneSize.x, sceneSize.y);
				s_Antialiasing.RecordResolve(commandList, s_AntialiasingTarget, antialiasing, small->GetDesc().Format, sceneSize.x, sceneSize.y, output);
				commandList->EndRenderPass();
				commandList->SetTextureState(small, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
			}
			s_Upscaler.RecordUpscale(commandList);
		}
		const bool overlay = upscale && (s_OverlayPass.HasDrawn() || s_DebugDrawingsDrawn);
		if (overlay)
		{
			s_Upscaler.PrepareOverlay(commandList, s_OverlayFramebuffer->GetRHIColorTexture(), s_SelectionMaskFramebuffer->GetRHIColorTexture());
		}
		if (RHI::Texture* backBuffer = DrawsIntoWindow(spatial, overlay, width, height, target))
		{
			pictureColor = backBuffer;
			s_PictureInWindow = true;
		}
		PassHelpers::BeginRenderPass(commandList, pictureColor, RHI::LoadOp::Clear, clearColor, nullptr, spatial ? "Upscale sharpen" : "Antialiasing");
		Profiler::CountRenderPass(width, height);
		if (spatial)
		{
			s_Upscaler.RecordFinish(commandList, target);
		}
		else
		{
			s_Antialiasing.RecordResolve(commandList, s_AntialiasingTarget, antialiasing, pictureColor->GetDesc().Format, width, height, output);
		}
		if (overlay)
		{
			s_Upscaler.RecordOverlay(commandList, pictureColor->GetDesc().Format, glm::uvec2(width, height), uniforms.OutlineColor, uniforms.OutlineWidth);
		}
	}

	if (!s_UIDrawList.IsEmpty())
	{
		Profiler::Scope uiScope(commandList, "UI", "The game UI: the canvases' images and text as quads, over the "
			"finished image (after tonemapping, so their colors are the colors given). Text is read from signed distance field "
			"font atlases, sharp at any size. The debug overlay (F3) is drawn with it.");
		s_UI.Record(commandList, s_UIDrawList, target, width, height, uniforms.Exposure, s_TonemapHuePreservation);
	}

	// The picture sampled after it (the window's image, the Viewport panel, a copy)
	commandList->EndRenderPass();
	if (!s_PictureInWindow)
	{
		commandList->SetTextureState(pictureColor, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
		commandList->CommitBarriers();
	}
}

// The window's image (Present.glsl) through the RHI: its shaders, binding layout and sampler (CreatePresentRHI); the
// pipeline for the back buffer's format and the binding set of the viewport composite's image (made again when either
// is another one)
static void CreatePresentRHI()
{
	RHI::Device* device = RHI::GetDevice();
	s_PresentRHI.VertexShader = PassHelpers::LoadShader("Present", RHI::ShaderType::Vertex);
	s_PresentRHI.FragmentShader = PassHelpers::LoadShader("Present", RHI::ShaderType::Fragment);
	if (!s_PresentRHI.VertexShader || !s_PresentRHI.FragmentShader)
	{
		return;
	}
	RHI::BindingLayoutDesc layoutDesc;
	layoutDesc.Visibility = RHI::ShaderType::Fragment;
	layoutDesc.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Sampler, SamplerLinearClamp) };
	s_PresentRHI.BindingLayout = device->CreateBindingLayout(layoutDesc);
	RHI::SamplerDesc samplerDesc;
	samplerDesc.MaxLod = 1.0f;
	samplerDesc.DebugName = "Present: linear clamp";
	s_PresentRHI.LinearClamp = device->CreateSampler(samplerDesc);
}

static RHI::GraphicsPipeline* GetPresentPipeline(RHI::Format backBufferFormat)
{
	if (s_PresentRHI.Pipeline && s_PresentRHI.Pipeline->GetFramebufferInfo().ColorFormats[0] == backBufferFormat)
	{
		return s_PresentRHI.Pipeline.Get();
	}
	RHI::GraphicsPipelineDesc desc;
	desc.VertexInputLayout = s_CompositeRHI.VertexInput; // (the quad's: the viewport composite's layout)
	desc.VS = s_PresentRHI.VertexShader;
	desc.FS = s_PresentRHI.FragmentShader;
	desc.RenderState.RasterState.CullMode = RHI::RasterCullMode::None;
	desc.RenderState.DepthStencilState.DepthTestEnable = false;
	desc.RenderState.DepthStencilState.DepthWriteEnable = false;
	desc.BindingLayouts = { s_PresentRHI.BindingLayout };
	RHI::FramebufferInfo info;
	info.ColorFormats = { backBufferFormat };
	s_PresentRHI.Pipeline = RHI::GetDevice()->CreateGraphicsPipeline(desc, info);
	return s_PresentRHI.Pipeline.Get();
}

static RHI::BindingSet* GetPresentBindingSet(RHI::Texture* image)
{
	if (s_PresentRHI.BindingSet && s_PresentRHI.SetTexture == image)
	{
		return s_PresentRHI.BindingSet.Get();
	}
	RHI::BindingSetDesc desc;
	desc.Bindings = { RHI::BindingSetItem::Texture(0, image), RHI::BindingSetItem::Sampler(SamplerLinearClamp, s_PresentRHI.LinearClamp.Get()) };
	s_PresentRHI.BindingSet = RHI::GetDevice()->CreateBindingSet(desc, s_PresentRHI.BindingLayout.Get());
	s_PresentRHI.SetTexture = image;
	return s_PresentRHI.BindingSet.Get();
}

// The frame's end: the viewport composite's image into the window's back buffer, the user interface over it (ImGui, the
// editor's windows: in the same render pass), and the frame's command list executed (the swapchain presents it)
void Renderer::CompositePass()
{
	RHI::CommandList* list = s_FrameList.Get();
	RHI::Swapchain* swapchain = RHI::GetDevice()->GetSwapchain();
	RHI::Texture* image = s_ViewportCompositeFramebuffer->GetRHIColorTexture();
	RHI::GraphicsPipeline* pipeline = swapchain ? GetPresentPipeline(swapchain->GetDesc().BackBufferFormat) : nullptr;
	RHI::BindingSet* bindings = pipeline ? GetPresentBindingSet(image) : nullptr;
	RHI::Texture* backBuffer = swapchain ? swapchain->GetBackBuffer(swapchain->GetCurrentBackBufferIndex()) : nullptr;
	if (!backBuffer)
	{
		RecordUserInterface(nullptr); // (WebGPU's window has none for this frame: the user interface's frame ends undrawn)
	}
	else if (s_PictureInWindow)
	{
		s_PictureInWindow = false; // (drawn: ViewportCompositePass)
	}
	else if (bindings)
	{
		const uint32_t width = backBuffer->GetDesc().Width; // (a turned screen's: height and width of the picture)
		const uint32_t height = backBuffer->GetDesc().Height;
		// (No pipeline statistics query here: as before, the user interface's draws aren't counted)
		Profiler::BeginScope(list, "Window + UI", "The window's image: the viewport image and every ImGui panel "
			"(text, buttons, this one too) drawn into the swapchain image that goes to the screen.", false);
		// The viewport composite's image is sampled (its render pass ended in SHADER_READ_ONLY)
		list->BeginTrackingTextureState(image, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);

		RHI::RenderPassDesc renderPass;
		RHI::RenderPassDesc::ColorTarget target;
		target.Attachment.Texture = backBuffer;
		target.ClearColor = RHI::Color(0.1f, 0.1f, 0.1f, 1.0f);
		renderPass.ColorTargets.push_back(target);
		renderPass.DebugName = "Window";
		list->BeginRenderPass(renderPass);
		Profiler::CountRenderPass(width, height);

		list->ClearState(); // (the frame's Vulkan commands bound their own)
		RHI::GraphicsState state;
		state.Pipeline = pipeline;
		state.Bindings = { bindings };
		state.VertexBuffers = { { s_Data.QuadVertexBuffer->GetRHIBuffer(), 0, 0 } };
		state.IndexBuffer = { s_Data.QuadIndexBuffer->GetRHIBuffer(), RHI::Format::R32_UINT, 0 };
		// (Flipped: the window's image as the composite has it, as before)
		RHI::Viewport viewport;
		viewport.MaxX = (float)width;
		viewport.MinY = (float)height;
		viewport.MaxY = 0.0f;
		state.Viewport.Viewports = { viewport };
		list->SetGraphicsState(state);
		RHI::DrawArguments draw;
		draw.VertexCount = s_Data.QuadIndexBuffer->GetCount();
		draw.StartVertexLocation = swapchain->GetQuarterTurns() * 4; // (the quad turned as the screen is)
		list->DrawIndexed(draw);
		Profiler::CountDraw(s_Data.QuadIndexBuffer->GetCount() / 3);

		RecordUserInterface(list);

		list->EndRenderPass();
		Profiler::EndScope(list); // Window + UI
	}
	Profiler::EndFrame(list);
	list->Close();
	RHI::GetDevice()->ExecuteCommandList(list);
}

// The window's user interface (SetUserInterface), recorded by its owner into the frame's command list, in the window's
// render pass, after the composite of the scene (ImGui sets its own viewport and scissor). Without one the window shows
// only the scene. Null: nothing to draw into this frame, the owner only ends its own.
void Renderer::RecordUserInterface(RHI::CommandList* commandList)
{
	if (s_RecordUserInterface)
	{
		s_RecordUserInterface(commandList);
	}
}

// A frame without a scene (the player before it opens one): the window is cleared, through the frame's command list
static void RecordEmptyFrame()
{
	RHI::Swapchain* swapchain = RHI::GetDevice()->GetSwapchain();
	RHI::Texture* backBuffer = swapchain ? swapchain->GetBackBuffer(swapchain->GetCurrentBackBufferIndex()) : nullptr;
	if (!backBuffer)
	{
		return;
	}
	s_FrameList->Open();
	RHI::RenderPassDesc renderPass;
	RHI::RenderPassDesc::ColorTarget target;
	target.Attachment.Texture = backBuffer;
	target.ClearColor = RHI::Color(0.1f, 0.1f, 0.1f, 1.0f);
	renderPass.ColorTargets.push_back(target);
	renderPass.DebugName = "Window (no scene)";
	s_FrameList->BeginRenderPass(renderPass);
	s_FrameList->EndRenderPass();
	s_FrameList->Close();
	RHI::GetDevice()->ExecuteCommandList(s_FrameList.Get());
}

void Renderer::Draw(::Camera* camera)
{
	// Before anything of this frame refers to them: a file the last scene left goes, and later its buffers (the RHI's
	// resources released, freed once no frame in flight uses them)
	::Model::OnFrame();
	RHI::GetDevice()->RunGarbageCollection();
	// Two frames in flight, not more: the frame two before this one used the same slot, the GPU must have finished it
	CpuStats::Add(CpuStats::StageGpuWait, RHI::GetDevice()->WaitForFrameSlot(), CpuStats::ParentDraw);
	if (!s_Scene)
	{
		RecordEmptyFrame(); // no scene yet (see SetScene)
		return;
	}
	// The frame's command list (executed at the end of CompositePass), open from here on: the frame's constant buffers are
	// written through it (WriteBuffer: when no frame in flight reads them any more, before this frame is submitted)
	s_FrameList->Open();
	s_RenderSettings = Quality::Apply(s_QualityTier, s_OwnerRenderSettings ? *s_OwnerRenderSettings : RenderSettings());
	s_ViewOptions = s_OwnerViewOptions ? *s_OwnerViewOptions : ViewOptions();
	UpdateRenderSize();
	CpuStats::Timer stages(CpuStats::ParentDraw); // where Draw's time goes (the Stats panel, F3, --frame-stats)

	// This frame's environment, lights, water and probe volume, from the scene (see ExtractEnvironment, ExtractLights,
	// ExtractWater, ExtractProbeVolume)
	ExtractEnvironment();
	ExtractLights();
	ExtractWater();
	ExtractProbeVolume();
	// The terrains' chunks and layers (made again when a shape's settings changed), before the models are listed below;
	// their levels of detail from this camera, in every pass
	TerrainRenderer::Update(*s_Scene);
	FoliageRenderer::Update(*s_Scene); // on the terrains' heights
	TerrainRenderer::SetViewPosition(glm::vec3(glm::inverse(camera->GetViewMatrix())[3]), s_DetailZoom, s_RenderSettings.TerrainLodScale);
	stages.Next("Environment, lights, water, probes, terrains");

	// Shadow map resolutions that differ from the settings (changed in the panel, a scene opened): the maps are recreated
	// before any command buffer of this frame is recorded (their descriptors in set 0 can't change while a recorded frame
	// uses them)
	if (s_RenderSettings.Shadows.Resolution != s_ShadowMap.GetResolution())
	{
		RHI::GetDevice()->WaitForIdle();
		CreateShadowMap(s_RenderSettings.Shadows.Resolution, true);
	}
	const LocalShadowSettings& localShadows = s_RenderSettings.LocalShadows;
	if (localShadows.SpotResolution != s_SpotShadowMaps.GetResolution() || GetSpotShadowLayers() != s_SpotShadowMaps.GetLayerCount() ||
		(s_PointShadowMaps.IsValid() && localShadows.PointResolution != s_PointShadowMaps.GetResolution()))
	{
		RHI::GetDevice()->WaitForIdle();
		CreateLocalShadowMaps();
		CreateGlassShadowMaps(); // (the per-frame set takes the new maps: UpdateFrameSet)
	}
	// The first tinted glass: the glass maps grow from a texel per layer to the shadow maps' size, once
	if (s_TintedGlassWanted && !s_TintedGlassSeen && !RHI::IsBasicLevel())
	{
		RHI::GetDevice()->WaitForIdle();
		s_TintedGlassSeen = true;
		CreateGlassShadowMaps();
		Log::GetLogger()->info("Tinted glass: its shadow maps are in use");
	}

	// The environment map the scene asks for (the panel, a file dropped, a scene opened) is loaded here, before any command
	// buffer of this frame is recorded, not in the middle of the ImGui pass that requested it
	UpdateEnvironmentMap();

	// Lens dirt texture chosen in the Bloom settings
	if (!s_PendingBloomDirtFilename.empty())
	{
		std::string filepath = s_PendingBloomDirtFilename;
		s_PendingBloomDirtFilename.clear();
		try
		{
			Ref<Texture2D> texture = Texture2D::Create(filepath, true);
			s_BloomDirtTexture = texture; // (the composite's binding set is made again for it; the old one is freed after the frames using it)
		}
		catch (...)
		{
			Log::GetLogger()->error("Lens dirt texture '{0}' could not be loaded.", filepath);
		}
	}
	// Set when a change below may leave cached textures unused (a material's inherited map replaced)
	bool texturesMayBeUnused = false;
	// Material variants get their parents' inherited values and maps (after every change above), and an inherited
	// property edited since the last frame becomes an override
	if (MaterialLibrary::ResolveVariants([] { RHI::GetDevice()->WaitForIdle(); }))
	{
		texturesMayBeUnused = true;
	}

	// Free the GPU memory of textures nothing uses any more. Each change above waited for the device to be idle, and no
	// command buffer of this frame has been recorded yet, so no frame in flight can still sample them.
	if (texturesMayBeUnused)
	{
		uint32_t released = ResourceManager::PurgeUnusedTextures2D();
		if (released > 0)
		{
			Log::GetLogger()->info("{0} unused texture(s) released", released);
		}
	}

	// The aspect ratio must follow the viewport panel, not the window (Scene::OnWindowResize sets the window size),
	// otherwise resizing the panel in one dimension stretches the scene. The FOV is vertical, as in SceneHazelEnvMap.
	camera->SetViewportSize((float)s_ViewportWidth, (float)s_ViewportHeight);
	s_Data.SceneData.SceneCamera.Camera = *camera;

	// Frame time for the animations (clamped: a long stall, e.g. loading a model, would otherwise skip ahead)
	static auto s_LastAnimationUpdate = std::chrono::steady_clock::now();
	auto now = std::chrono::steady_clock::now();
	float deltaTime = std::min(std::chrono::duration<float>(now - s_LastAnimationUpdate).count(), 0.1f);
	s_LastAnimationUpdate = now;

	// The exposure follows the picture on the game's time (a paused game: not at all)
	s_EyeAdaptation.Update(s_EyeAdaptationSettings, s_AutoExposureEnabled ? s_EnvMapAutoExposure : 1.0f,
		s_GameRunning ? deltaTime * s_GameTimeScale : deltaTime, FrameSlot(), s_GameRunning || s_ViewOptions.EyeAdaptation);

	// The particles: how many each emitter starts this frame, into this frame's emitter buffer (recorded after the scene pass)
	Particles::Update(*s_Scene, deltaTime, s_GameRunning, s_GameRunning ? s_GameTimeScale : 1.0f, s_ViewOptions.Selection,
		s_RenderSettings.ParticleScale, FrameSlot());
	// The decals: the scene's and the game's, into this frame's buffer (drawn after the opaque meshes)
	Decals::Update(*s_Scene, FrameSlot());
	// The trails: their new points, all into this frame's buffer (drawn after the opaque meshes)
	Trails::Update(*s_Scene, deltaTime, s_GameRunning, s_GameRunning ? s_GameTimeScale : 1.0f, s_ViewOptions.Selection,
		FrameSlot());

	// The scene into the frame: the parts' transforms into their meshes, then every model with its materials. For the motion
	// vectors each model is submitted with where its meshes and bones were in the previous frame (a model that's new, or
	// was replaced, didn't move).
	struct ModelMotionState
	{
		const ::Model* Model = nullptr;
		glm::mat4 World = glm::mat4(1.0f);     // the entity's (a level of detail's meshes: from it)
		std::vector<glm::mat4> MeshTransforms; // GetMeshTransform of each mesh (level 0's)
		std::vector<glm::mat4> BoneTransforms; // skinned models
	};
	// Kept over the frames, so that their arrays aren't allocated again in each: this frame's state is written over the one
	// before the last. A model not submitted this frame drops out below
	struct ModelMotion
	{
		ModelMotionState States[2];
		uint32_t Current = 0;      // the index of the last frame's (while submitting: this frame's)
		uint64_t Frame = 0;        // the frame it was submitted in last (0: never)
	};
	static std::unordered_map<EntityID, ModelMotion> s_ModelMotions;
	static uint64_t s_MotionFrame = 0;
	s_MotionFrame++;
	size_t submittedCount = 0;

	// For the probe volume: numbers that change whenever something its probes capture changed. Apart: what moves by
	// itself (the skinned models, and the models physics moves: dynamic and kinematic bodies), which the probes follow
	// more calmly than an edit (see Probes). And what decides where the probes can stand: the models that
	// stand still, where their meshes are and which materials they have (glass isn't captured).
	uint64_t probeSceneVersion = HashStart, probeAnimationVersion = HashStart, probeGeometryVersion = HashStart;

	stages.Next("Settings, maps, material variants");
	ApplyPartTransforms();
	stages.Next("Part transforms");
	const glm::vec3 lodViewPosition = glm::vec3(glm::inverse(camera->GetViewMatrix())[3]);
	s_LodStats = {};
	for (EntityID entity : s_FrameEntities.Models)
	{
		if (const ModelComponent* hidden = s_Scene->TryGet<ModelComponent>(entity); hidden && !hidden->Visible)
		{
			continue; // not drawn in any pass (ModelComponent::Visible off): not submitted, not in the probes' versions
		}
		Ref<::Model> model = SceneData::GetModel(*s_Scene, entity);
		if (!model)
		{
			continue; // a terrain without its mesh yet
		}
		if (model->IsSkinned())
		{
			model->OnUpdate(Timestep(deltaTime), false); // bone matrices of the current frame (bind pose when not animated)
		}
		glm::mat4 worldTransform = s_Scene->GetWorldTransform(entity);

		ModelMotion& motion = s_ModelMotions[entity];
		const bool submittedLastFrame = motion.Frame != 0 && motion.Frame == s_MotionFrame - 1;
		const ModelMotionState& last = motion.States[motion.Current];
		motion.Current = 1 - motion.Current;
		motion.Frame = s_MotionFrame;
		submittedCount++;
		ModelMotionState& state = motion.States[motion.Current];
		state.Model = model.Raw();
		state.World = worldTransform;
		state.MeshTransforms.clear();
		state.BoneTransforms.clear();
		for (const Ref<MeshPart>& mesh : model->GetMeshes())
		{
			state.MeshTransforms.push_back(SceneData::GetMeshTransform(model, mesh, worldTransform));
		}
		if (model->IsSkinned())
		{
			state.BoneTransforms = model->GetBoneTransforms();
		}
		const bool hasPrevious = submittedLastFrame && last.Model == state.Model && last.MeshTransforms.size() == state.MeshTransforms.size();
		const ModelMotionState& previousState = hasPrevious ? last : state;

		UpdateObjectUniforms(model, previousState.BoneTransforms);
		const std::vector<Ref<Material>> meshMaterials = SceneData::GetMeshMaterials(*s_Scene, entity);
		const ModelComponent* modelComponent = s_Scene->TryGet<ModelComponent>(entity);
		const bool viewModel = modelComponent && modelComponent->ViewModel;
		// Its level of detail: the passes draw the meshes of the level the main view picked (the far shadow cascades and the
		// render textures may take a coarser one: CoarserLod), with the materials of level
		// 0's meshes of the same file material; their previous transforms from where the entity was (a level's meshes
		// aren't moved by parts)
		model->SetDrawLod(viewModel ? 0 : PickModelLod(model, worldTransform, lodViewPosition, modelComponent && modelComponent->HiddenInMainView));
		if (model->GetDrawLod() == 0)
		{
			SubmitModelTemp(model, worldTransform, meshMaterials, previousState.MeshTransforms, modelComponent && modelComponent->HiddenInMainView, viewModel,
				!modelComponent || modelComponent->CastShadows);
		}
		else
		{
			std::vector<Ref<Material>> lodMaterials = GetLodMaterials(model, model->GetDrawLod(), meshMaterials);
			std::vector<glm::mat4> lodPrevious;
			for (const Ref<MeshPart>& mesh : model->GetDrawMeshes())
			{
				lodPrevious.push_back(SceneData::GetMeshTransform(model, mesh, previousState.World));
			}
			SubmitModelTemp(model, worldTransform, std::move(lodMaterials), lodPrevious, modelComponent && modelComponent->HiddenInMainView, viewModel,
				!modelComponent || modelComponent->CastShadows);
			s_SubmittedModels.back().BaseMaterials = meshMaterials;
		}
		if (model->GetLodCount() > 1)
		{
			s_LodStats.Models[model->GetDrawLod()]++;
			for (const Ref<MeshPart>& mesh : model->GetDrawMeshes())
			{
				s_LodStats.Triangles += mesh->IndexCount / 3;
			}
			for (const Ref<MeshPart>& mesh : model->GetMeshes())
			{
				s_LodStats.FullTriangles += mesh->IndexCount / 3;
			}
		}
		if (viewModel && s_ViewModelViewActive)
		{
			continue; // (the probes don't capture it)
		}

		// The model, where its meshes are, its pose and which materials they have (the materials' values: below)
		probeSceneVersion = HashBytes(probeSceneVersion, &state.Model, sizeof(state.Model));
		const RigidBodyComponent* rigidBody = s_Scene->TryGet<RigidBodyComponent>(entity);
		const bool movesByItself = model->IsSkinned() || (rigidBody && rigidBody->Type != RigidBodyComponent::BodyType::Static);
		uint64_t& motionVersion = movesByItself ? probeAnimationVersion : probeSceneVersion;
		motionVersion = HashBytes(motionVersion, state.MeshTransforms.data(), state.MeshTransforms.size() * sizeof(glm::mat4));
		motionVersion = HashBytes(motionVersion, state.BoneTransforms.data(), state.BoneTransforms.size() * sizeof(glm::mat4));
		for (const Ref<Material>& material : meshMaterials)
		{
			const Material* materialPointer = material.Raw();
			probeSceneVersion = HashBytes(probeSceneVersion, &materialPointer, sizeof(materialPointer));
		}
		if (!movesByItself)
		{
			probeGeometryVersion = HashBytes(probeGeometryVersion, &state.Model, sizeof(state.Model));
			probeGeometryVersion = HashBytes(probeGeometryVersion, state.MeshTransforms.data(), state.MeshTransforms.size() * sizeof(glm::mat4));
			for (const Ref<Material>& material : meshMaterials)
			{
				const Material* materialPointer = material.Raw();
				probeGeometryVersion = HashBytes(probeGeometryVersion, &materialPointer, sizeof(materialPointer));
			}
		}
	}
	if (s_ModelMotions.size() != submittedCount) // deleted or hidden models drop out
	{
		for (auto it = s_ModelMotions.begin(); it != s_ModelMotions.end();)
		{
			it = it->second.Frame != s_MotionFrame ? s_ModelMotions.erase(it) : std::next(it);
		}
	}
	stages.Next("Models submitted");
	// The materials into their GPU buffer, each with its index (after this frame's edits, before anything is recorded)
	// (with ray tracing, the maps they use get their elements in the array of all textures)
	if (s_MaterialBuffer.Update(s_RayTracing.GetTextureTable()))
	{
		s_RayTracing.SetMaterialBuffer(s_MaterialBuffer.GetBuffer()); // a bigger buffer (in the per-frame set: UpdateFrameSet)
	}
	s_RayTracing.UpdateTextures();
	// The probe volume: atlases for its probe counts, filled from the environment while new, and this frame's batch of
	// probes to update when what they capture changed: the models (above), the materials' values, the lights (as of the
	// last frame), the environment, the water the light passes through
	{
		const std::vector<MaterialBuffer::GPUMaterial>& materialEntries = s_MaterialBuffer.GetEntries();
		probeSceneVersion = HashBytes(probeSceneVersion, materialEntries.data(), materialEntries.size() * sizeof(MaterialBuffer::GPUMaterial));
		probeSceneVersion = HashBytes(probeSceneVersion, &s_LightsVersion, sizeof(s_LightsVersion));
		probeSceneVersion = HashBytes(probeSceneVersion, &s_EnvironmentVersion, sizeof(s_EnvironmentVersion));
		probeSceneVersion = HashBytes(probeSceneVersion, &s_EnvMapRotation, sizeof(s_EnvMapRotation));
		const float waterHeight = s_WaterSettings.Enabled ? s_WaterSettings.Height : -std::numeric_limits<float>::max();
		probeSceneVersion = HashBytes(probeSceneVersion, &waterHeight, sizeof(waterHeight));
	}
	s_PathTracerSceneVersion = HashBytes(probeSceneVersion, &probeAnimationVersion, sizeof(probeAnimationVersion));
	// (New atlases: the per-frame set takes them in UpdateFrameSet)
	if (s_Data.irradianceMap && s_Data.envFiltered)
	{
		s_Probes.Update(s_ProbeVolumeSettings, s_Data.irradianceMap->GetRHITexture(),
			s_Data.envFiltered->GetRHITexture(), s_EnvMapRotation, s_EnvironmentVersion, probeSceneVersion,
			probeGeometryVersion, probeAnimationVersion, IsRayTracingActive());
	}
	stages.Next("Material buffer, probe update");
	UpdateFrameUniforms();
	if (s_WaterSettings.Enabled)
	{
		::Camera& sceneCamera = s_Data.SceneData.SceneCamera.Camera;
		s_Water.Update(s_FrameList.Get(), s_WaterSettings, deltaTime, sceneCamera.GetViewMatrix(), sceneCamera.GetProjectionMatrix(), sceneCamera.GetPosition(),
			s_EnvMapRotation, GetWaterSunDirection(), GetDisplayTone(), s_HazeParams);
	}

	if (s_ViewportFBNeedsResize)
	{
		s_Framebuffer->Resize(s_RenderSize.x, s_RenderSize.y);
		s_HasLastSceneColor = false; // a new texture
		s_Water.Resize(s_Framebuffer->GetWidth(), s_Framebuffer->GetHeight());
		s_Glass.Resize(s_Framebuffer->GetWidth(), s_Framebuffer->GetHeight());
		s_GBuffer.Resize(s_Framebuffer); // after s_Framebuffer: it shares its depth image
		s_SSAO.Resize(s_GBuffer, s_RenderSettings.AmbientOcclusion.HalfResolution); // after the G-buffer: it reads its images
		s_Reflections.Resize(s_GBuffer, s_RenderSettings.Reflections.HalfResolution);
		s_RayTracing.ResizeView(s_GBuffer.GetWidth(), s_GBuffer.GetHeight()); // (the composite's binding set is made again: new textures)
		s_PathTracer.Resize(s_GBuffer.GetWidth(), s_GBuffer.GetHeight());     // the same
		s_ViewportCompositeFramebuffer->Resize(s_ViewportWidth, s_ViewportHeight);
		s_OverlayFramebuffer->Resize(s_ViewportWidth, s_ViewportHeight);
		s_SelectionMaskFramebuffer->Resize(s_ViewportWidth, s_ViewportHeight);
		s_OverlayImagesEmpty = false;
		ResizeBloomResources();
		s_ViewportFBNeedsResize = false;
	}
	if (s_Bloom.Small != s_RenderSettings.SmallBloom)
	{
		ResizeBloomResources(); // another quality tier
	}
	if (s_SSAO.IsHalfResolution() != s_RenderSettings.AmbientOcclusion.HalfResolution)
	{
		s_SSAO.Resize(s_GBuffer, s_RenderSettings.AmbientOcclusion.HalfResolution); // the setting changed (the panel, a scene opened)
	}

	if (s_Reflections.IsHalfResolution() != s_RenderSettings.Reflections.HalfResolution)
	{
		s_Reflections.Resize(s_GBuffer, s_RenderSettings.Reflections.HalfResolution); // the setting changed (the panel, a scene opened)
	}

	// A ray-traced debug view needs rays (the editor tells why it isn't shown)
	if (DebugViewNeedsRayTracing(s_ViewOptions.DebugView) && !IsRayTracingActive())
	{
		s_ViewOptions.DebugView = DebugViewOff;
	}

	// The debug views' images, only while they are shown (at 4K more than 150 MB)
	if (s_ViewOptions.DebugView != DebugViewPathTraced)
	{
		s_PathTracer.Release();
	}
	if (s_ViewOptions.DebugView < DebugViewRayTracedNormals || s_ViewOptions.DebugView > DebugViewRayTracedInstances)
	{
		s_RayTracing.ReleaseView();
	}

	Antialiasing::TemporalImages temporalImages;
	temporalImages.Motion = s_GBuffer.GetMotionTexture();
	temporalImages.Depth = s_GBuffer.GetDepthTexture();
	s_Antialiasing.Prepare(s_AntialiasingTarget, GetViewAntialiasing(), s_RenderSize.x, s_RenderSize.y, &temporalImages, s_ViewportWidth, s_ViewportHeight);
	s_Upscaler.Prepare(IsUpscaling() && GetViewAntialiasing() != AntialiasingMode::TAA, s_RenderSettings.SimpleUpscaling, s_RenderSize, glm::uvec2(s_ViewportWidth, s_ViewportHeight));

	// The per-frame set of what the renderer holds now (after everything above that may have replaced a part of it), and
	// the water reflection's
	UpdateFrameSet();
	s_Water.UpdateReflectionFrameSet(s_Data.FrameContents, s_SSAO.GetWhiteTexture(), s_Reflections.GetNoneTexture());

	// The cameras that draw into render textures: their views' set 0 holds what the per-frame set does, their cameras this
	// frame's places
	{
		TextureViews::FrameInputs inputs;
		inputs.MainFrame = &s_Data.FrameContents;
		inputs.WhiteAmbientOcclusion = s_SSAO.GetWhiteTexture();
		inputs.NoReflections = s_Reflections.GetNoneTexture();
		if (s_Data.envUnfiltered)
		{
			inputs.SkyboxCube = s_Data.envUnfiltered->GetRHITexture();
		}
		inputs.CreateSkyboxSet = [cube = inputs.SkyboxCube](RHI::Buffer* camera) { return s_ScenePass.CreateSkyboxSet(camera, cube); };
		inputs.SceneTarget = &s_ScenePass.GetFramebufferInfo();
		inputs.EnvMapRotation = s_EnvMapRotation;
		inputs.Water = &s_WaterSettings;
		inputs.SunDirection = GetWaterSunDirection();
		inputs.Exposure = GetViewExposure(); // as the viewport composite
		inputs.HuePreservation = s_TonemapHuePreservation;
		inputs.HazeParams = s_HazeParams;
		inputs.FrameSlot = FrameSlot();
		inputs.SimpleLighting = s_RenderSettings.SimpleLighting;
		inputs.Interval = s_RenderSettings.RenderTextureInterval;
		inputs.Scale = s_RenderSettings.RenderTextureScale;
		s_TextureViews.Update(*s_Scene, inputs);
	}

	stages.Next("Frame uniforms, water, render textures");
	GeometryPass();
	stages.Next("3D passes recorded");
	CompositePass();
	stages.Next("Composite and UI recorded");
}

std::pair<Ref<TextureCube>, Ref<TextureCube>> Renderer::CreateEnvironmentMap(const std::string& filepath)
{
	const uint32_t cubemapSize = 1024; // the sky itself
	const uint32_t filteredSize = s_EnvMapReflectionSize = s_EnvMapIsStandIn ? StandInReflectionSize : GetReflectionCubeSize();
	const uint32_t irradianceMapSize = 32;

	// The output cubemaps are created once and rewritten by every load, so descriptor sets that reference them
	// (skybox) stay valid. The reflections' cube is another one when the quality level changes its size (the per-frame set and
	// the probes take it anew each frame).
	if (s_Data.envFiltered && s_Data.envFiltered->GetWidth() != filteredSize)
	{
		std::vector<RHI::TextureHandle>& tracked = s_EnvMapCompute.TrackedCubes;
		tracked.erase(std::remove(tracked.begin(), tracked.end(), RHI::TextureHandle(s_Data.envFiltered->GetRHITexture())), tracked.end());
		s_Data.envFiltered = Ref<TextureCube>();
	}
	if (!s_Data.envUnfiltered)
	{
		s_Data.envUnfiltered = TextureCube::Create(ImageFormat::RGBA16F, cubemapSize, cubemapSize);
	}
	if (!s_Data.envFiltered)
	{
		s_Data.envFiltered = TextureCube::Create(ImageFormat::RGBA16F, filteredSize, filteredSize);
	}
	if (!s_Data.irradianceMap)
	{
		s_Data.irradianceMap = TextureCube::Create(ImageFormat::RGBA16F, irradianceMapSize, irradianceMapSize);
	}

	Ref<TextureCube> envUnfilteredCubemap = s_Data.envUnfiltered;
	Ref<TextureCube> envFilteredCubemap = s_Data.envFiltered;
	Ref<TextureCube> irradianceCubemap = s_Data.irradianceMap;

	// Loaded as 32-bit float (full dynamic range)
	s_Data.envEquirect = Texture2D::Create(filepath, false);

	// A real sun is taken out of the map before the environment lighting is built from it, and moved to the directional
	// sun (see ExtractSun): the texture is recreated from the edited pixels
	s_ExtractedSun = ExtractedSun();
	s_EnvMapSunExtracted = s_ExtractSunFromEnvironment;
	s_EnvMapLoadedIntensity = s_EnvMapIntensity;
	{
		ByteBuffer pixels = s_Data.envEquirect->GetWriteableBuffer();
		uint32_t width = s_Data.envEquirect->GetWidth(), height = s_Data.envEquirect->GetHeight();
		const bool editable = pixels.Data && s_Data.envEquirect->GetFormat() == ImageFormat::RGBA32F &&
			pixels.Size >= (uint64_t)width * height * 4 * sizeof(float);
		bool edited = false;
		if (s_ExtractSunFromEnvironment && editable && ExtractSun((float*)pixels.Data, width, height, s_ExtractedSun))
		{
			edited = true;
			Log::GetLogger()->info("Sun extracted from '{0}': {1} pixels, {2}x brighter than the map's average, intensity {3}",
				filepath, s_ExtractedSun.PixelCount, s_ExtractedSun.PeakToAverage, s_ExtractedSun.Intensity);
		}
		// The exposure the map as photographed asks for: a sky dimmed by its Intensity is then darker on the screen
		s_EnvMapAutoExposure = ComputeAutoExposure(s_Data.envEquirect, editable ? (const float*)pixels.Data : nullptr);
		if (editable && s_EnvMapIntensity != 1.0f)
		{
			float* rgba = (float*)pixels.Data;
			for (size_t i = 0; i < (size_t)width * height; i++)
			{
				rgba[i * 4 + 0] *= s_EnvMapIntensity;
				rgba[i * 4 + 1] *= s_EnvMapIntensity;
				rgba[i * 4 + 2] *= s_EnvMapIntensity;
			}
			edited = true;
			Log::GetLogger()->info("Environment map '{0}': intensity {1}", filepath, s_EnvMapIntensity);
		}
		if (edited)
		{
			s_Data.envEquirect = Texture2D::Create(ImageFormat::RGBA32F, width, height, pixels.Data);
		}
	}

	const uint32_t mipFilterLevels = s_MipMapsEnabled ? glm::min(11u, envFilteredCubemap->GetMipLevelCount()) : 1;
	RHI::Texture* unfiltered = envUnfilteredCubemap->GetRHITexture();
	RHI::Texture* filtered = envFilteredCubemap->GetRHITexture();
	RHI::Texture* irradiance = irradianceCubemap->GetRHITexture();
	RHI::Texture* equirect = s_Data.envEquirect->GetRHITexture();

	// First call: the layout and the compute pipelines (reused by later loads)
	if (!s_EnvMapCompute.Layout)
	{
		RHI::BindingLayoutDesc layout;
		layout.Visibility = RHI::ShaderType::Compute;
		layout.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageTexture, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 1) };
		PassHelpers::AddSamplers(layout, { PassHelpers::SharedSampler::LinearRepeat });
		s_EnvMapCompute.Layout = RHI::GetDevice()->CreateBindingLayout(layout);
		s_EnvMapCompute.EquirectPipeline = PassHelpers::CreateComputePipeline("EquirectangularToCubeMap", { s_EnvMapCompute.Layout });
		s_EnvMapCompute.MipFilterPipeline = PassHelpers::CreateComputePipeline("EnvironmentMipFilter", { s_EnvMapCompute.Layout });
		s_EnvMapCompute.IrradiancePipeline = PassHelpers::CreateComputePipeline("EnvironmentIrradiance", { s_EnvMapCompute.Layout });
	}
	// A set: a mip of a cube written (its six faces), a texture read (all its mips)
	auto createSet = [](RHI::Texture* output, uint32_t mip, RHI::Texture* input)
	{
		RHI::BindingSetDesc desc;
		desc.Bindings = { RHI::BindingSetItem::StorageTexture(0, output, RHI::TextureSubresourceRange(mip, 1, 0, 6)), RHI::BindingSetItem::Texture(1, input) };
		PassHelpers::AddSamplers(desc, { PassHelpers::SharedSampler::LinearRepeat });
		return RHI::GetDevice()->CreateBindingSet(desc, s_EnvMapCompute.Layout.Get());
	};
	std::vector<RHI::BindingSetHandle>& sets = s_EnvMapCompute.Sets;
	sets.clear();
	sets.push_back(createSet(unfiltered, 0, equirect));
	for (uint32_t i = 0; i < mipFilterLevels; i++)
	{
		sets.push_back(createSet(filtered, i, unfiltered));
	}
	sets.push_back(createSet(irradiance, 0, unfiltered));

	// Before the frame's command list, in short parts (automatic barriers: each set's cube in Storage while it is written,
	// the cube it reads in ShaderResource): billions of samples, too much for a slow GPU at once
	const auto beginPart = [&](RHI::CommandList* commandList)
	{
		for (RHI::Texture* cube : { unfiltered, filtered, irradiance })
		{
			// A new cube: left in Storage by RHITextureCube, which made it on a command list of its own
			std::vector<RHI::TextureHandle>& tracked = s_EnvMapCompute.TrackedCubes;
			if (std::find(tracked.begin(), tracked.end(), RHI::TextureHandle(cube)) == tracked.end())
			{
				commandList->BeginTrackingTextureState(cube, RHI::AllSubresources, RHI::ResourceStates::Storage);
				tracked.push_back(RHI::TextureHandle(cube));
			}
		}
	};
	// Sampled between the parts and from here on, and they stay so: said to the RHI, for the passes whose automatic barriers
	// ask (the frame set of a dispatch)
	const auto endPart = [&](RHI::CommandList* commandList)
	{
		for (RHI::Texture* cube : { unfiltered, filtered, irradiance })
		{
			commandList->SetTextureState(cube, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
		}
		commandList->CommitBarriers();
		for (RHI::Texture* cube : { unfiltered, filtered, irradiance })
		{
			commandList->SetPermanentTextureState(cube, RHI::ResourceStates::ShaderResource);
		}
	};
	LongCompute compute(beginPart, endPart);

	// The equirectangular map into the cube, then its mips
	LongCompute::Work work;
	work.Pipeline = s_EnvMapCompute.EquirectPipeline.Get();
	work.Set = sets[0].Get();
	work.Size = cubemapSize;
	compute.Run(work);
	compute.Record([&](RHI::CommandList* commandList) { commandList->GenerateMips(unfiltered); });
	const LongCompute::Result cube = compute.Finish();

	// Mip filtering (prefiltered radiance for PBR reflections: one roughness per mip level)
	const float deltaRoughness = 1.0f / glm::max((float)s_Data.envFiltered->GetMipLevelCount() - 1.0f, 1.0f);
	work.Pipeline = s_EnvMapCompute.MipFilterPipeline.Get();
	for (uint32_t i = 0, size = filteredSize; i < mipFilterLevels; i++, size /= 2)
	{
		work.Set = sets[1 + i].Get();
		work.Size = size;
		work.Roughness = glm::max(i * deltaRoughness, 0.05f);
		work.SamplesPerTexel = work.Roughness < 0.15f ? 256 : 1024; // (the shader's NumSamples)
		compute.Run(work);
	}
	const LongCompute::Result reflections = compute.Finish();

	// The irradiance map (diffuse lighting), then its mips
	work = LongCompute::Work();
	work.Pipeline = s_EnvMapCompute.IrradiancePipeline.Get();
	work.Set = sets.back().Get();
	work.Size = irradianceMapSize;
	work.SamplesPerTexel = 4096; // (the shader's NumSamples)
	compute.Run(work);
	compute.Record([&](RHI::CommandList* commandList) { commandList->GenerateMips(irradiance); });
	const LongCompute::Result all = compute.Finish();
	Log::GetLogger()->info("Environment map: its cubes made in {0:.0f} ms (the sky {1:.0f}, reflections of {2} x {2} {3:.0f}, ambient light {4:.0f}), in {5} parts, the longest {6:.0f} ms",
		all.TotalMs, cube.TotalMs, filteredSize, reflections.TotalMs - cube.TotalMs, all.TotalMs - reflections.TotalMs, all.Parts, all.LongestMs);
	// The map itself was only needed for the cubes (43 MB for one of 2048 x 1024). Its pixels stay, for the sun and the exposure
	sets.clear();
	if (Ref<RHITexture2D> map = s_Data.envEquirect.As<RHITexture2D>())
	{
		map->ReleaseTexture();
	}

	s_EnvironmentVersion++; // what was made from the old maps (the probe volume's fill) is out of date
	return { s_Data.envFiltered, s_Data.irradianceMap };
}


void Renderer::RenderMeshWithoutMaterial(Ref<::Pipeline> pipeline, Ref<::Model> model, const glm::mat4& transform)
{
}

void Renderer::RenderMesh(Ref<::Pipeline> pipeline, Ref<::Model> model, const glm::mat4& transform)
{
	// (The meshes are submitted (SubmitModelTemp) and drawn by the renderer's passes, through the RHI: R3.3)
	(void)pipeline;
	(void)model;
	(void)transform;
	Log::GetLogger()->error("Renderer::RenderMesh: not on this renderer any more");
}

void Renderer::RenderQuad(Ref<::Pipeline> pipeline, Ref<ShaderMaterial> material, const glm::mat4& transform)
{
	(void)pipeline;
	(void)material;
	(void)transform;
	Log::GetLogger()->error("Renderer::RenderQuad: not on this renderer any more");
}

void Renderer::DrawIndexed(uint32_t indexCount, PrimitiveType type, bool depthTest)
{
	Log::GetLogger()->warn("Renderer::DrawIndexed: Method not yet supported!");
}

void Renderer::DrawLines(Ref<VertexArray> vertexArray, uint32_t vertexCount)
{
	Log::GetLogger()->warn("Renderer::DrawLines: Method not yet supported!");
}

void Renderer::SetLineWidth(float width)
{
	Log::GetLogger()->warn("Renderer::SetLineWidth: Method not yet supported!");
}

void Renderer::SubmitFullscreenQuad(Ref<::Pipeline> pipeline, Ref<ShaderMaterial> material)
{
	// (The old full-window composite it drew with went with RHI R2.3a: the window is drawn through the RHI, CompositePass)
	(void)pipeline;
	(void)material;
	Log::GetLogger()->error("Renderer::SubmitFullscreenQuad: not on this renderer any more");
}

RendererCapabilities Renderer::GetCapabilities()
{
	return s_Data.RenderCaps;
}

/**** BEGIN to be removed from VulkanRenderer ****/
void Renderer::SetScene(Scene* scene, const RenderSettings* renderSettings, const ViewOptions* viewOptions)
{
	s_Scene = scene;
	s_OwnerRenderSettings = renderSettings;
	s_OwnerViewOptions = viewOptions;
}

void Renderer::SetUserInterface(const std::function<void(RHI::CommandList*)>& recordUserInterface)
{
	s_RecordUserInterface = recordUserInterface;
}

void Renderer::SetDebugOverlay(bool shown, const DebugOverlayGame* game, float scale, const std::string& sceneName,
	const std::string& projectName)
{
	s_DebugOverlaySceneName = sceneName;
	s_DebugOverlayProjectName = projectName;
	s_DebugOverlayShown = shown;
	if (!shown)
	{
		DebugOverlay::SetHidden();
	}
	s_DebugOverlayHasGame = shown && game;
	if (s_DebugOverlayHasGame)
	{
		s_DebugOverlayGame = *game;
	}
	s_DebugOverlayScale = scale;
}

uint64_t Renderer::GetViewportImage()
{
	// The tonemapped image (not the linear HDR s_Framebuffer); a new one after a resize
	return s_ViewportCompositeFramebuffer ? GetUIImage(s_ViewportCompositeFramebuffer->GetRHIColorTexture()) : 0;
}

void Renderer::SetViewportSize(uint32_t width, uint32_t height)
{
	if (width > 0 && height > 0 && (s_ViewportWidth != width || s_ViewportHeight != height))
	{
		s_ViewportWidth = width;
		s_ViewportHeight = height;
		s_ViewportFBNeedsResize = true;
	}
}

void Renderer::WaitIdle()
{
	RHI::GetDevice()->WaitForIdle();
}

const EyeAdaptation& Renderer::GetEyeAdaptation()
{
	return s_EyeAdaptation;
}

void Renderer::OnSceneReplaced()
{
	s_KeptProbeSunMap = KeptProbeSunMap();
	ForgetKeptCascades();
	s_Probes.RequestReset(); // what the probes captured belongs to the scene that went
	Antialiasing::ResetHistory(s_AntialiasingTarget); // and so does TAA's picture
	s_HasLastSceneColor = false; // and what the reflections in screen space would show
	s_EyeAdaptation.Reset();
	s_OcclusionCulling.Reset();
	UILayout::ClearImageCache(); // images that couldn't be read are tried again
}

const std::string& Renderer::GetEnvironmentMapFile()
{
	return s_EnvMapFilename;
}

bool Renderer::HasEnvironmentMap()
{
	return (bool)s_Data.envEquirect;
}

uint32_t Renderer::GetEnvironmentVersion()
{
	return s_EnvironmentVersion;
}

float Renderer::GetEnvironmentMaxLod()
{
	return s_Data.envUnfiltered ? (float)(s_Data.envUnfiltered->GetMipLevelCount() - 1) : 10.0f;
}

bool Renderer::WasEnvironmentIntensityOnlyLoad()
{
	return s_EnvMapIntensityOnlyLoad;
}

const ExtractedSun& Renderer::GetExtractedSun()
{
	return s_ExtractedSun;
}

bool Renderer::FindEnvironmentSun(ExtractedSun& sun)
{
	Ref<Texture2D> equirect = s_Data.envEquirect;
	if (!equirect)
	{
		return false;
	}
	if (s_ExtractedSun.Found)
	{
		sun = s_ExtractedSun;
		return true;
	}
	// No sun in the map: the brightest region (a window, bright sky), direction and color only
	sun = ExtractedSun();
	ByteBuffer pixels = equirect->GetWriteableBuffer();
	uint32_t width = equirect->GetWidth(), height = equirect->GetHeight();
	return pixels.Data && equirect->GetFormat() == ImageFormat::RGBA32F && pixels.Size >= (uint64_t)width * height * 4 * sizeof(float) &&
		FindBrightestDirection((const float*)pixels.Data, width, height, sun.Direction, sun.Color);
}

bool Renderer::IsRayTracingSupported()
{
	return RayTracing::IsSupported();
}

bool Renderer::IsRayTracingActive()
{
	const bool wanted = s_OwnerRenderSettings ? Quality::Apply(s_QualityTier, *s_OwnerRenderSettings).RayTracing : s_RenderSettings.RayTracing;
	return wanted && RayTracing::IsSupported();
}

void Renderer::SetQualityTier(QualityTier tier)
{
	s_QualityTier = tier == QualityTier::Auto ? QualityTier::High : tier;
}

QualityTier Renderer::GetQualityTier()
{
	return s_QualityTier;
}

void Renderer::SetReducedTextures(bool reduced)
{
	if (reduced == s_ReducedTextures)
	{
		return;
	}
	s_ReducedTextures = reduced; // (the environment's: at the start of the next frame, UpdateEnvironmentMap)
	WaitIdle(); // the maps may still be read by the frames in flight
	const auto start = std::chrono::steady_clock::now();
	const uint32_t changed = ResourceManager::SetReducedMaterialMaps(reduced);
	if (changed > 0)
	{
		MaterialLibrary::ForgetBindingSets();
		TerrainRenderer::ForgetBindings();
		if (TextureTable* table = s_RayTracing.GetTextureTable())
		{
			table->WriteAgain();
		}
	}
	Log::GetLogger()->info("Textures: {0}; {1} material maps read again in {2:.0f} ms", reduced ? "the large ones without their largest levels" : "whole", changed,
		std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

void Renderer::SetRenderScale(float scale)
{
	s_RenderScale = scale > 0.0f ? std::clamp(scale, Upscaler::MinScale, 1.0f) : 0.0f;
}

void Renderer::SetAutoRenderScale(int framesPerSecond)
{
	s_AutoRenderScaleFps = std::max(framesPerSecond, 0);
}

float Renderer::GetRenderScale()
{
	return ChooseRenderScale(Quality::Apply(s_QualityTier, RenderSettings()).RenderScale);
}

glm::uvec2 Renderer::GetRenderSize()
{
	return s_RenderSize;
}

void Renderer::SetGameTime(bool running, float timeScale)
{
	s_GameRunning = running;
	s_GameTimeScale = timeScale;
}

void Renderer::SetViewModelView(bool active, float fieldOfView)
{
	s_ViewModelViewActive = active;
	s_ViewModelFieldOfView = fieldOfView;
}

void Renderer::SetDetailZoom(float zoom)
{
	s_DetailZoom = glm::clamp(zoom, 0.01f, 100.0f);
}

QualityGPU Renderer::GetQualityGPU()
{
	QualityGPU gpu;
	gpu.RayTracing = RayTracing::IsSupported();
	gpu.Discrete = RHI::GetDevice()->GetDeviceInfo().Discrete;
#if defined(__ANDROID__)
	gpu.Phone = true;
#endif
	const RHI::GpuSpeed speed = GpuSpeedTest::GetOrMeasure();
	gpu.Speed = speed.Speed;
	gpu.RayTracingSpeed = speed.RayTracingSpeed;
	const int used = RHI::GetGpuChoice().Index;
	gpu.Memory = used >= 0 && used < (int)RHI::GetGpus().size() ? RHI::GetGpus()[used].Memory : 0;
	if (const RHI::Swapchain* swapchain = RHI::GetDevice()->GetSwapchain())
	{
		gpu.Pixels = (uint64_t)swapchain->GetDesc().BackBufferWidth * swapchain->GetDesc().BackBufferHeight;
	}
	return gpu;
}

bool Renderer::AreShadowsRendered()
{
	return s_ShadowsRendered;
}

const ShadowCascade& Renderer::GetShadowCascade(uint32_t cascade)
{
	return s_ShadowCascades[glm::min(cascade, ShadowCascadeCount - 1)];
}

uint64_t Renderer::GetShadowTransmittanceImage(uint32_t cascade)
{
	// The cascade's layer without its alpha (the most frosted surface)
	if (!s_ShadowGlass.IsFullSize() || cascade >= ShadowCascadeCount || !s_FrameHasTintedGlass)
	{
		return 0;
	}
	return GetUIImage(s_ShadowGlass.GetTexture(), cascade, RHI::ImGuiImageChannels::RGB);
}

uint64_t Renderer::GetShadowCascadeImage(uint32_t cascade)
{
	// The cascade's layer, its depth as gray
	if (!s_ShadowMap.IsValid() || cascade >= ShadowCascadeCount)
	{
		return 0;
	}
	return GetUIImage(s_ShadowMap.GetTexture(), cascade, RHI::ImGuiImageChannels::RedAsGray);
}

void Renderer::GetShadowCasterBounds(glm::vec3& boundsMin, glm::vec3& boundsMax)
{
	boundsMin = s_ShadowCasterBoundsMin;
	boundsMax = s_ShadowCasterBoundsMax;
}

void Renderer::GetShadowSlotsPerLight(std::vector<int>& pointSlots, std::vector<int>& spotSlots)
{
	::GetShadowSlotsPerLight(pointSlots, spotSlots);
}

void Renderer::GetShadowedLightCounts(uint32_t& pointLights, uint32_t& spotLights)
{
	pointLights = s_LocalShadowSlots.PointCount;
	spotLights = s_LocalShadowSlots.SpotCount;
}

bool Renderer::CanPointLightsCastShadows()
{
	return s_PointShadowMaps.IsValid();
}

bool Renderer::CanSpotLightsCastShadows()
{
	return s_SpotShadowMaps.IsValid();
}

uint64_t Renderer::ShowLocalShadowMap(SceneData::LightKind kind, int index)
{
	const bool spot = kind == SceneData::LightKind::Spot;
	if (!spot && kind != SceneData::LightKind::Point)
	{
		return 0;
	}
	int slot = -1;
	float range = 1.0f;
	if (spot)
	{
		for (uint32_t i = 0; i < s_LocalShadowSlots.SpotCount; i++)
		{
			slot = s_LocalShadowSlots.SpotLight[i] == index ? (int)i : slot;
		}
		range = index >= 0 && index < (int)s_Lights.SpotLights.size() ? s_Lights.SpotLights[index].Range : range;
	}
	else
	{
		for (uint32_t i = 0; i < s_LocalShadowSlots.PointCount; i++)
		{
			slot = s_LocalShadowSlots.PointLight[i] == index ? (int)i : slot;
		}
		range = index >= 0 && index < (int)s_Lights.PointLights.size() ? s_Lights.PointLights[index].Range : range;
	}
	if (slot < 0 || !s_ShadowMapViewer.IsValid())
	{
		return 0;
	}

	s_ShadowMapViewerRequest.Active = true;
	s_ShadowMapViewerRequest.Cube = !spot;
	s_ShadowMapViewerRequest.BaseLayer = spot ? (uint32_t)slot : (uint32_t)slot * 6;
	s_ShadowMapViewerRequest.Near = GetLocalShadowNearPlane(range);
	s_ShadowMapViewerRequest.Far = std::max(range, 0.02f);

	return GetUIImage(s_ShadowMapViewer.GetTexture());
}

void Renderer::SetBloomDirtTexture(const std::string& filepath)
{
	s_PendingBloomDirtFilename = filepath;
}

uint64_t Renderer::GetBloomDirtImage()
{
	return s_BloomDirtTexture ? s_BloomDirtTexture->GetImTextureID() : 0;
}

std::string Renderer::GetBloomDirtTextureFile()
{
	return s_BloomDirtTexture ? s_BloomDirtTexture->GetPath() : std::string();
}

Probes::UpdateStatus Renderer::GetProbeStatus()
{
	return s_Probes.GetStatus();
}

uint32_t Renderer::GetProbeCount()
{
	return s_Probes.GetProbeCount();
}

void Renderer::BakeProbes()
{
	s_Probes.RequestBake();
}

void Renderer::ResetProbes()
{
	s_Probes.RequestReset();
}

void Renderer::RestartPathTracer()
{
	s_PathTracer.Restart();
}

uint32_t Renderer::GetPathTracerSamples()
{
	return s_PathTracer.GetSamples();
}

const RayTracing::Stats& Renderer::GetRayTracingStats()
{
	return s_RayTracing.GetStats();
}

Reflections::Method Renderer::GetReflectionsMethod()
{
	return s_Reflections.GetMethod();
}

glm::uvec2 Renderer::GetReflectionsSize()
{
	return glm::uvec2(s_Reflections.GetWidth(), s_Reflections.GetHeight());
}

bool Renderer::IsAmbientOcclusionRayTraced()
{
	return s_SSAO.IsRayTraced();
}

glm::uvec2 Renderer::GetAmbientOcclusionSize()
{
	return glm::uvec2(s_SSAO.GetWidth(), s_SSAO.GetHeight());
}

Renderer::GPUInfo Renderer::GetGPUInfo()
{
	const RHI::DeviceInfo& device = RHI::GetDevice()->GetDeviceInfo();
	GPUInfo info;
	info.Name = device.Name;
	info.API = device.GraphicsAPI == RHI::GraphicsAPI::WEBGPU ? device.APIName + " on " + device.NativeAPI : device.NativeAPI;
	info.Driver = device.Driver;
	return info;
}

uint32_t Renderer::GetViewportWidth()
{
	return s_ViewportWidth;
}
	
uint32_t Renderer::GetViewportHeight()
{
	return s_ViewportHeight;
}
/**** END to be removed from VulkanRenderer ****/

int32_t& Renderer::GetSelectedDrawCall()
{
	return s_Data.SelectedDrawCall;
}


void Renderer::SetCamera(::Camera& camera)
{
	s_Data.SceneData.SceneCamera.Camera = camera;
}

/**** BEGIN code moved from VulkanTestLayer to VulkanRenderer****/
SceneRendererOptionsLegacy& Renderer::GetOptions()
{
	return s_Data.Options;
}
/**** END code moved from VulkanTestLayer to VulkanRenderer****/
