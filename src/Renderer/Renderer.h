/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Renderer/Resources/Camera.h"
#include "Renderer/Resources/Model.h"
#include "Renderer/MaterialLibrary.h"
#include "Renderer/Resources/RendererAPI.h"
#include "Renderer/Resources/RendererCapabilities.h"
#include "Legacy/Renderer/SceneRendererLegacy.h"

#include "Core/Window.h"

#include "EyeAdaptation.h"
#include "Lights.h"
#include "Probes.h"
#include "RayTracing.h"
#include "RenderSettings.h"
#include "Scene/SceneData.h"
#include "ViewOptions.h"

#include "Renderer/QualityTier.h"

#include <functional>


struct DebugOverlayGame;

namespace PassHelpers
{
	struct DrawState;
}

class Renderer : public RendererAPI
{
public:
	// Made before the shaders are loaded (RenderServices::Init): declares the shared binding layouts (Bindings)
	Renderer();

	virtual void Init() override;
	virtual void Shutdown() override;

	virtual void BeginFrame() override;
	virtual void EndFrame() override;

	virtual void BeginRenderPass(const Ref<RenderPass>& renderPass) override;
	virtual void EndRenderPass() override;
	virtual void SubmitFullscreenQuad(Ref<::Pipeline> pipeline, Ref<ShaderMaterial> material) override;

	virtual void SetSceneEnvironment(Ref<Environment> environment, Ref<Image2D> shadow) override;

	virtual void RenderMesh(Ref<::Pipeline> pipeline, Ref<::Model> model, const glm::mat4& transform) override;
	virtual void RenderMeshWithoutMaterial(Ref<::Pipeline> pipeline, Ref<::Model> model, const glm::mat4& transform) override;
	virtual void RenderQuad(Ref<::Pipeline> pipeline, Ref<ShaderMaterial> material, const glm::mat4& transform) override;

	virtual void DrawIndexed(uint32_t indexCount, PrimitiveType type, bool depthTest = true) override;
	virtual void DrawLines(Ref<VertexArray> vertexArray, uint32_t vertexCount) override;

	virtual void SetLineWidth(float width) override;

	virtual std::pair<Ref<TextureCube>, Ref<TextureCube>> CreateEnvironmentMap(const std::string& filepath) override;

	virtual RendererCapabilities GetCapabilities() override;

	// materials: the Material Library material of each mesh (same order as the model's meshes)
	// previousMeshTransforms: where each mesh of the model was drawn in the previous frame, for the motion vectors (empty: where
	// it's drawn now). hiddenInMainView: not in the main view's passes (ModelComponent::HiddenInMainView). viewModel: a view
	// model (ModelComponent::ViewModel): while SetViewModelView is active only in the main view, with the view models' camera
	static void SubmitModelTemp(const Ref<::Model>& model, const glm::mat4& transform, std::vector<Ref<Material>> materials,
		const std::vector<glm::mat4>& previousMeshTransforms = {}, bool hiddenInMainView = false, bool viewModel = false, bool castShadows = true); // to be removed from Renderer
	static void OnResize(uint32_t width, uint32_t height);                                                 // to be removed from Renderer
	static uint32_t GetViewportWidth();                                                                    // to be removed from Renderer
	static uint32_t GetViewportHeight();                                                                   // to be removed from Renderer

	// Which pipelines draw a model's opaque meshes (all with the same layouts, so the same descriptor sets and push constants):
	// Scene: the PBR shaders, depth EQUAL against the G-buffer prepass; WaterReflection and TextureView (a camera that draws
	// into a render texture, 7.5): the PBR shaders with their own depth test (no prepass there, nor the main view's culling);
	// GBuffer: the prepass shaders. All through the RHI (the renderer's RecordModel: R3.3)
	enum class MeshPass { Scene, WaterReflection, TextureView, GBuffer };

	static void RenderSkybox(PassHelpers::DrawState& state); // the main view's, in its scene pass

	static void Draw(::Camera* camera); // TODO: there should be no parameters

	// The scene Draw draws, how (the settings saved with it) and what the view shows besides it (debug views, the
	// selection): its owner's, read at the start of every Draw. The owner changes the scene only between frames.
	static void SetScene(Scene* scene, const RenderSettings* renderSettings, const ViewOptions* viewOptions);
	// The user interface over the scene (the editor's ImGui windows): recorded into the given command buffer of the window's
	// render pass while the window's image is recorded. Without one the window shows only the scene.
	static void SetUserInterface(const std::function<void(RHI::CommandList*)>& recordUserInterface);
	// The debug overlay (7.4, UI/DebugOverlay) over the view, after the game UI, from the next frame on: shown or not, the
	// running game's numbers (nullptr: no game runs, only the frame's) and the display's content scale. Copied
	static void SetDebugOverlay(bool shown, const DebugOverlayGame* game = nullptr, float scale = 1.0f, const std::string& sceneName = "",
		const std::string& projectName = ""); // projectName: the scene's project (empty: none)
	// The quality tier the scene's settings are drawn with (Quality), from the next frame on. High (the start):
	// the scene as it was made, as the editor shows it
	static void SetQualityTier(QualityTier tier);
	static QualityTier GetQualityTier();
	// Material maps without their largest levels, and a smaller cube map for the environment's reflections (Quality::HasReducedTextures:
	// Low). It reads the loaded maps again, so its owner calls it before a scene is opened, not in the middle of one
	static void SetReducedTextures(bool reduced);
	// The render scale (RenderSettings::RenderScale), from the next frame on: the scene is drawn at this share of the view's width
	// and height (0.5 to 1) and scaled up; the UI stays at the view's size. 0 (the start): the quality tier's. ViewOptions' wins
	static void SetRenderScale(float scale);
	static float GetRenderScale(); // in use: never 0
	// While no render scale is chosen: lower than the quality tier's as long as the GPU can't draw this many frames a second, and
	// back when it can (AutoRenderScale). 0 (the start): never. A running game's owner sets it each frame
	static void SetAutoRenderScale(int framesPerSecond);
	static glm::uvec2 GetRenderSize(); // the scene's size in the last frame (GetViewportWidth, GetViewportHeight: the view's)
	// The game's clock for what moves on its own (the particles: Particles), each frame while a game runs: its
	// time scale (0 while it is paused). Not running (the editor's Edit, the start): only the selected emitters emit, on
	// real time
	static void SetGameTime(bool running, float timeScale);
	// The view models (ModelComponent::ViewModel, Shooter E2): active while the main view is the game camera's (Play, the
	// player), with that camera's View Model Field Of View (degrees). Inactive (Edit, Simulate) they are drawn as any model
	static void SetViewModelView(bool active, float fieldOfView);
	// Detail by the field of view (Shooter E10): the main view's distances that pick a level of detail (the terrain's
	// chunks, the foliage's impostors) are times zoom, the game camera's CameraComponent::DetailZoom (1: as they are; the
	// editor's view). Set with SetViewModelView
	static void SetDetailZoom(float zoom);
	// What Auto picks by (Quality::ChooseTier): this GPU, its speed (measured now if it never was: a third of a second) and the
	// size of the window's picture
	static struct QualityGPU GetQualityGPU();

	// --- What the editor asks the renderer (src/Editor)

	// The images for ImGui::Image below are IDs of the user interface (ImTextureID; 0 without one: RHI::ImGuiRenderer), asked
	// for every frame they are shown

	// The finished viewport image, for ImGui::Image, and the size it is drawn at (from the next frame on)
	static uint64_t GetViewportImage();
	static void SetViewportSize(uint32_t width, uint32_t height);
	// The refresh rate of the monitor the window is on, in Hz (0: not known)
	static int GetDisplayRefreshRate();
	// Waits until the GPU is idle: before resources a recorded frame may use are destroyed (models, materials, textures)
	static void WaitIdle();
	// The scene's content was replaced (New, Open): what was captured from the old one is thrown away (the probes)
	static void OnSceneReplaced();
	static const EyeAdaptation& GetEyeAdaptation(); // what it measures and does now

	// The environment map loaded, a number that changes whenever another one is loaded, its blur levels (the last: one
	// average color), and the sun taken out of it (ExtractedSun::Found)
	static const std::string& GetEnvironmentMapFile();
	static bool HasEnvironmentMap(); // its pixels are loaded (FindEnvironmentSun)
	static uint32_t GetEnvironmentVersion();
	static bool WasEnvironmentIntensityOnlyLoad(); // the last load changed only the map's Intensity (its sun is as it was)
	static float GetEnvironmentMaxLod();
	static const ExtractedSun& GetExtractedSun();
	// The map's sun: the extracted one, else its brightest region (direction and color only, Found false). False when the
	// map's pixels are not available.
	static bool FindEnvironmentSun(ExtractedSun& sun);

	static bool IsRayTracingSupported();
	// Rays can be traced this frame: the GPU can, and the settings' Ray Tracing is on
	static bool IsRayTracingActive();

	// The sun's shadow cascades of the last frame (false: none were drawn), and an image of one, for ImGui::Image
	static bool AreShadowsRendered();
	static const ShadowCascade& GetShadowCascade(uint32_t cascade);
	static uint64_t GetShadowCascadeImage(uint32_t cascade);
	// The light through tinted glass in that cascade, for the user interface; 0 when no tinted glass is drawn this frame
	static uint64_t GetShadowTransmittanceImage(uint32_t cascade);
	// The box around everything that casts shadows (min > max: nothing)
	static void GetShadowCasterBounds(glm::vec3& boundsMin, glm::vec3& boundsMax);
	// The shadow slot of each point and spot light of the scene's lists (-1: no shadow this frame), and how many have one
	static void GetShadowSlotsPerLight(std::vector<int>& pointSlots, std::vector<int>& spotSlots);
	static void GetShadowedLightCounts(uint32_t& pointLights, uint32_t& spotLights);

	// Frustum culling of the main view (the G-buffer prepass, the scene pass and the glass) in the last frame: each mesh's
	// box against the camera's frustum. Skinned meshes are always drawn (their bones move them out of their boxes).
	struct CullingStats
	{
		uint32_t Meshes = 0;  // of the submitted models
		uint32_t Culled = 0;  // outside the frustum (or too small to see: RenderSettings::LeastMeshPixels): not drawn
		uint32_t Hidden = 0;  // behind others (occlusion culling): not drawn
		uint32_t Skinned = 0; // not tested
	};
	static const CullingStats& GetCullingStats();
	// The models with levels of detail (Model::GetLodCount) submitted this frame, by the level they are drawn at, and the
	// triangles those models' meshes have at it (frustum culling aside), and would have at full detail
	struct LodStats
	{
		uint32_t Models[4] = {}; // Model::MaxLods
		uint64_t Triangles = 0;
		uint64_t FullTriangles = 0;
	};
	static const LodStats& GetLodStats();
	// Point and spot lights can cast shadows on this GPU (point lights: not at the renderer's Basic level)
	static bool CanPointLightsCastShadows();
	static bool CanSpotLightsCastShadows();
	// A point or spot light's shadow map, drawn with the next frame into an image for ImGui::Image (a spot light's map is
	// the left 3/4 of it, a point light's cube is unfolded); 0 when the light has no shadow map this frame
	static uint64_t ShowLocalShadowMap(SceneData::LightKind kind, int index);

	// The bloom's lens dirt texture: loaded at the start of the next frame
	static void SetBloomDirtTexture(const std::string& filepath);
	static uint64_t GetBloomDirtImage();
	static std::string GetBloomDirtTextureFile();

	// The probe volume's state, and its commands (see Probes)
	static Probes::UpdateStatus GetProbeStatus();
	static uint32_t GetProbeCount();
	static void BakeProbes();
	static void ResetProbes();

	// The Path Traced view: start over, and the samples per pixel so far
	static void RestartPathTracer();
	static uint32_t GetPathTracerSamples();

	// Numbers for the panels: the ray tracing scene, the reflection and ambient occlusion images
	static const RayTracing::Stats& GetRayTracingStats();
	static Reflections::Method GetReflectionsMethod(); // how the last frame found its reflections
	static glm::uvec2 GetReflectionsSize();
	static bool IsAmbientOcclusionRayTraced();
	static glm::uvec2 GetAmbientOcclusionSize();

	// The GPU: its name, the graphics API and its version, the driver's version (empty when unknown)
	struct GPUInfo
	{
		std::string Name;
		std::string API;
		std::string Driver;
	};
	static GPUInfo GetGPUInfo();
	// The environment map (HDR) loaded at startup: set by the scene before Init (EditorAppScene, from its user preferences)
	static void SetEnvironmentMapFile(const std::string& filepath);
	static void ViewportCompositePass(RHI::CommandList* commandList);
	static void RenderGrid(PassHelpers::DrawState& state); // in the main view's scene pass
	static void GeometryPass();
	static void CompositePass();
	static void RecordUserInterface(RHI::CommandList* commandList);

	static int32_t& GetSelectedDrawCall();

	static void SetCamera(::Camera& camera);

	/**** BEGIN methods moved from VulkanTestLayer to Renderer ****/
	static SceneRendererOptionsLegacy& GetOptions(); // moved from VulkanTestLayer to Renderer
	/**** END methods moved from VulkanTestLayer to Renderer ****/

public:
	static bool s_MipMapsEnabled;
	static bool s_ViewportFBNeedsResize;

};
