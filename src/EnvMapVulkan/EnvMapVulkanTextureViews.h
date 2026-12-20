#pragma once

#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"

#include "EnvMapVulkanAntialiasing.h"
#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanComponents.h"
#include "EnvMapVulkanGlass.h"
#include "EnvMapVulkanRenderTexture.h"

#include <glm/glm.hpp>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>


class EnvMapVulkanScene;
struct EnvMapVulkanWaterSettings;

/**
 * The views of the cameras that draw into a render texture (docs/engine/Game_Engine_Runtime_Guide.html, 7.5.2): a camera
 * with a Target (CameraComponent) gets a view of its own, drawn before the main view, and its picture is copied into the
 * render texture's image, which the materials and UI images that name the .mrtex show.
 *
 * A texture view is a smaller version of the main view, built like the water's planar reflection: its own set 0 (the PBR
 * shaders' per-frame set) with its own camera and scene data, while the lights, the shadow maps, the probe volume, the
 * environment maps and the material buffer are the main set's (copied each frame). It has no G-buffer prepass: its meshes
 * are drawn with their own depth test, then the skybox where nothing was drawn, then the glass (7.5.3: each view has its
 * own copy of its scene for the glass to look through, EnvMapVulkanGlass). So it has no ambient occlusion and no
 * ray-traced reflections (the probes' indirect light and the environment's reflection instead), no bloom and no water.
 * The sun's shadow cascades are fitted to the main camera: where they don't reach, the texture view's surfaces are lit as
 * if unshadowed. A camera with Shadows off (CameraComponent::Shadows) gets a Shadows block of zeros instead of the main
 * view's: no sun shadow, and no spot or point shadow maps (Include/Shadows.glslh). A camera draws every Draw Every frames (CameraComponent::DrawEvery); its texture keeps the last picture.
 *
 * A Color render texture gets the view exposed and tonemapped with the scene's exposure (RenderTextureComposite.glsl),
 * then copied bit for bit into the texture (the composite is gamma encoded as the sRGB texture expects); an HDR one gets
 * the linear light as it is (exposed by the view that shows it). Then the texture's smaller mip levels are made again.
 * A Color texture's camera may choose antialiasing (CameraComponent::Antialiasing): it runs on the composite, before the copy.
 *
 * Through the RHI (R3.3c): a view is a scene pass (EnvMapVulkanScenePass, the renderer's drawScene) into its own color and
 * depth, its composite a pass of the RHI, its copy into the texture CopyTexture and GenerateMips.
 *
 * Each frame: Update finds the cameras and prepares their views, Record draws them. A view whose camera is gone is
 * destroyed. Its sets and uniform buffers are one per frame in flight (FrameInputs::FrameSlot): this frame's are written
 * while the GPU may still draw the last frame with the other's (written in use, the driver waited for the GPU, about 5 ms
 * a frame with the shooter's minimap: the speed PR, 2026-12-07).
 */
class EnvMapVulkanTextureViews
{
public:
	// The composite's pass (through the RHI: EnvMapVulkanRHI::Init first, the quad it draws), and the renderer's
	// antialiasing passes (they outlive this object's views)
	void Create(EnvMapVulkanAntialiasing* antialiasing);
	void Destroy();

	// What a view's camera draws with this frame, besides the scene: from the renderer
	struct FrameInputs
	{
		const EnvMapVulkanBindings::FrameContents* MainFrame = nullptr; // what the main view's set 0 holds this frame
		RHI::Texture* WhiteAmbientOcclusion = nullptr;    // u_AOImage: no occlusion
		RHI::Texture* NoReflections = nullptr;            // u_ReflectionImage: no ray-traced reflections
		RHI::Texture* SkyboxCube = nullptr;               // the skybox's cube map (the unfiltered environment)
		// The skybox's set 0 with a view's camera buffer and SkyboxCube (EnvMapVulkanScenePass::CreateSkyboxSet)
		std::function<RHI::BindingSetHandle(RHI::Buffer* camera)> CreateSkyboxSet;
		const RHI::FramebufferInfo* SceneTarget = nullptr; // the scene passes' formats (the views' color and depth, the glass)
		float EnvMapRotation = 0.0f;
		const EnvMapVulkanWaterSettings* Water = nullptr; // the scene's (Enabled or not): the light under it (the water itself isn't drawn)
		glm::vec3 SunDirection = glm::vec3(0.0f, -1.0f, 0.0f);
		float Exposure = 1.0f;        // Color textures: the scene's exposure (with the environment's auto exposure)
		float HuePreservation = 0.5f; // and tonemapping
		glm::vec4 HazeParams = glm::vec4(0.0f); // the distance haze (EnvMapVulkanSceneDataGPU::HazeParams)
		uint32_t FrameSlot = 0;                 // the frame in flight (the swap chain's): which of each view's sets and buffers
	};
	// This frame's views, from the scene's cameras with a target (their render textures loaded the first time). Called before
	// anything of the frame is recorded: a view that changed size may wait for the GPU.
	void Update(const EnvMapVulkanScene& scene, const FrameInputs& inputs);

	// What drawScene gets to draw a view: its scene pass's targets (the color cleared to black, the depth cleared; the color
	// left sampled at its end) and sets
	struct ViewDraw
	{
		RHI::BindingSet* FrameSet = nullptr;  // set 0 of the mesh pipelines
		RHI::BindingSet* SkyboxSet = nullptr; // the skybox shader's set (its camera, the cube map)
		glm::mat4 ViewProjection = glm::mat4(1.0f);
		glm::vec3 Position = glm::vec3(0.0f);
		RHI::Texture* Color = nullptr;        // linear HDR
		RHI::Texture* Depth = nullptr;
		EnvMapVulkanGlass* Glass = nullptr;   // the view's copy of its scene for the glass
		bool CutTerrain = true;               // its camera's (CameraComponent::CutTerrain): false, the terrain drawn whole
	};
	// The views into their render textures: each view's scene pass (drawScene: the meshes, the skybox, the glass), its
	// composite and the copy into the texture
	void Record(RHI::CommandList* commandList, const std::function<void(RHI::CommandList*, const ViewDraw&)>& drawScene);

	// The number of views drawn this frame
	uint32_t GetViewCount() const { return m_ActiveViews; }
	// The cameras that draw into a render texture (drawn this frame or waiting for their next Draw Every frame; not the
	// disabled ones), by entity
	std::vector<EnvMapVulkanEntityID> GetCameras() const;
	// A short name of a texture camera, for the profiler and the debug overlay: "Camera #" and the last 6 digits of its
	// entity ID as the scene file writes it (unique enough in a scene, found by searching the file)
	static std::string GetCameraLabel(EnvMapVulkanEntityID camera);

private:
	struct View
	{
		std::string TargetFile;                                  // the camera's Target this view was made for
		std::shared_ptr<EnvMapVulkanRenderTexture> RenderTexture; // nullptr: it can't be loaded (not tried again for this file)
		bool Active = false;                                     // drawn this frame
		bool Enabled = true;                                     // its camera's (CameraComponent::Enabled): kept while off
		uint32_t Width = 0, Height = 0;                          // of its targets
		RenderTextureFormat Format = RenderTextureFormat::Color; // its texture's, as its picture was made for
		// Draw Every: the frames it waits before it draws again, whether it has drawn yet, and its place among the views
		// made (which frame of the N it draws in)
		uint32_t FramesUntilDraw = 0;
		bool Drawn = false;
		uint32_t Stagger = 0;
		ViewDraw Draw;

		RHI::TextureHandle SceneColor, SceneDepth;             // its scene pass's: linear HDR color (sampled between lists), depth
		// What is copied into the texture, in its format: a Color texture's tonemapped picture (8 bits, gamma encoded), an
		// HDR one's linear light as it is (32-bit floats). Sampled between command lists
		RHI::TextureHandle Picture;
		AntialiasingMode Antialiasing = AntialiasingMode::Off; // its camera's, this frame (Color textures)
		EnvMapVulkanAntialiasing::Target AntialiasingTarget;   // with antialiasing, the composite draws into this first
		std::unique_ptr<EnvMapVulkanGlass> Glass;              // the glass pipeline and the copy of the scene it looks through
		// What a frame in flight draws with (written in Update while the GPU may still draw with the other slot's)
		struct Slot
		{
			EnvMapVulkanBindings::FrameSet FrameSet;                     // set 0 of the PBR shaders
			H2M::VulkanShaderH2M::UniformBufferH2M CameraBuffer;         // binding 0: Camera
			H2M::VulkanShaderH2M::UniformBufferH2M SceneDataBuffer;      // binding 1: SceneData
			RHI::BindingSetHandle SkyboxSet;                             // the skybox shader's set
			H2M::VulkanShaderH2M::UniformBufferH2M SkyboxCameraBuffer;   // its binding 0: Camera
			RHI::Texture* SkyboxSetCube = nullptr;                       // the cube map its set holds
		};
		std::array<Slot, H2M::VulkanFrameSync::MaxFramesInFlight> Slots;
		H2M::VulkanShaderH2M::UniformBufferH2M NoShadowsBuffer;         // binding 7 when its camera has Shadows off: all zero (never written again)
		RHI::BindingSetHandle CompositeSet;                              // the composite's: the scene's color
	};

	void CreateView(View& view);
	void ResizeView(View& view, uint32_t width, uint32_t height, RenderTextureFormat format, const RHI::FramebufferInfo& sceneTarget);
	void DestroyView(View& view);
	void RecordCopy(RHI::CommandList* commandList, View& view);

	EnvMapVulkanRHIPass m_CompositePass; // RenderTextureComposite.glsl
	EnvMapVulkanAntialiasing* m_Antialiasing = nullptr;
	// A view per camera entity with a target
	std::map<EnvMapVulkanEntityID, View> m_Views;
	uint32_t m_ActiveViews = 0;
	uint32_t m_ViewsCreated = 0; // ever: each view's Stagger
	float m_Exposure = 1.0f;        // this frame's (FrameInputs)
	float m_HuePreservation = 0.5f;
};
