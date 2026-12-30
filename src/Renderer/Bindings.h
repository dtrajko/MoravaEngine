#pragma once

#include "RHI/RHIDevice.h"


#include <glm/glm.hpp>

#include <array>
#include <cstdint>


/**
 * The binding sets the mesh shaders share (docs/rendering/RHI_Plan.html, R3.1), as RHI binding layouts declared here and
 * not only reflected from the shaders:
 * - set 0, the frame: Include/FrameSet.glslh, Include/FrameCamera.glslh, Include/Lights.glslh and the shared samplers of
 *   Include/Samplers.glslh (29 bindings);
 * - set 1, a material: its six maps (Include/MaterialMaps.glslh; a terrain's layers too);
 * - set 2, an object: a skinned model's bone matrices (the BoneTransforms block).
 *
 * The layouts are declared to the shader library before the shaders are loaded (Declare, from the renderer's constructor;
 * Shader::DeclareSharedSetLayout):
 * a shader whose set has exactly these bindings uses the declared layout, so the sets made here bind to its pipeline.
 *
 * Binding sets are immutable: a set whose contents change is made again (FrameSet::Update), the old one freed after the
 * frames in flight that use it.
 */
namespace Bindings
{
	constexpr uint32_t FrameSetIndex = 0;
	constexpr uint32_t MaterialSetIndex = 1;
	constexpr uint32_t ObjectSetIndex = 2;
	constexpr uint32_t DrawSetIndex = 3;   // no resources: the draw constants (the pipelines made through the RHI, R3.2 on)
	// The compute passes that trace rays (Include/RayTracing.glslh; R4.2)
	constexpr uint32_t TextureTableSetIndex = 2; // the array of all textures (a bindless table)
	constexpr uint32_t RayTracingSetIndex = 3;   // the scene for the rays: the top level structure, the instance table, the material buffer
	constexpr uint32_t TextureTableCapacity = 2048;

	// The frame set's bindings (the shared samplers, 18 to 21, are added by the set itself). At the renderer's Basic level the set
	// has no PointShadowMaps, Caustics, AmbientOcclusion, Reflections and nothing of glass
	enum FrameBinding : uint32_t
	{
		Camera = 0,                // constant buffer (Include/FrameCamera.glslh)
		SceneData = 1,             // constant buffer
		EnvironmentRadiance = 2,   // cube
		EnvironmentIrradiance = 3, // cube
		BRDFLUT = 4,
		Lights = 5,                // constant buffer (Include/Lights.glslh)
		ShadowMap = 6,             // depth, 2D array: the sun's cascades
		Shadows = 7,               // constant buffer
		SpotShadowMaps = 8,        // depth, 2D array
		PointShadowMaps = 9,       // depth, cube array
		Caustics = 10,
		ProbeIrradiance = 11,
		ProbeVisibility = 12,
		ProbeVolume = 13,          // constant buffer
		ProbeData = 14,
		AmbientOcclusion = 15,
		Reflections = 16,
		Materials = 17,            // buffer (the material buffer)
		ShadowGlassDepth = 22,     // depth, 2D array
		ShadowTransmittance = 23,  // 2D array
		SpotGlassDepth = 24,       // depth, 2D array
		SpotTransmittance = 25,    // 2D array
		PointGlassDepth = 26,      // depth, cube array
		PointTransmittance = 27,   // cube array
		LightGrid = 28,            // buffer
		FrameBindingEnd = 29
	};

	// The Camera block, binding 0 (Include/FrameCamera.glslh). A view that isn't the main one (the water's reflection, a render
	// texture's camera) writes no motion and no view models: its previous view-projection is this frame's, the last two zero
	struct CameraBlock
	{
		glm::mat4 ViewProjection = glm::mat4(1.0f), PreviousViewProjection = glm::mat4(1.0f);
		glm::vec4 Position = glm::vec4(0.0f);
		glm::mat4 ViewModelViewProjection = glm::mat4(0.0f), PreviousViewModelViewProjection = glm::mat4(0.0f);

		static CameraBlock OfView(const glm::mat4& viewProjection, const glm::vec3& position)
		{
			CameraBlock block;
			block.ViewProjection = block.PreviousViewProjection = viewProjection;
			block.Position = glm::vec4(position, 1.0f);
			return block;
		}
	};

	// The material set's maps, in the order of Material::Map
	constexpr uint32_t MaterialMapCount = 6;

	// The layouts made and declared to RHIShader: before the first shader is loaded
	void Declare();
	// Before the device goes
	void Shutdown();

	RHI::BindingLayout* GetFrameLayout();
	RHI::BindingLayout* GetMaterialLayout();
	RHI::BindingLayout* GetObjectLayout();
	// The draw constants (Include/DrawConstants.glslh: up to 128 bytes, every stage), a layout of their own in register
	// space 3 with no resources: a pipeline made through the RHI takes it beside the sets it binds. Not declared to
	// RHIShader (the Pipeline class makes its push constant ranges from the shaders)
	RHI::BindingLayout* GetDrawLayout();
	// The ray tracing passes' sets (compute stage): the array of all textures, and the scene for the rays, whose layout has
	// the draw constants too (its register space is theirs). Null without ray tracing (RHI::Feature::RayQuery)
	RHI::BindingLayout* GetTextureTableLayout();
	RHI::BindingLayout* GetRayTracingLayout();

	// Those two sets, as the passes that trace rays bind them (RayTracing::GetSets)
	struct RayTracingSets
	{
		RHI::BindingSet* Textures = nullptr;
		RHI::BindingSet* Scene = nullptr;
	};

	// What a frame set holds: a resource per binding (all of them; textures as made: their own dimension and format, read in
	// ShaderResource). Copied and changed in a few bindings for a pass of another camera (the water's reflection, a
	// render texture's view)
	struct FrameContents
	{
		std::array<RHI::Resource*, FrameBindingEnd> Resources = {};

		void Set(FrameBinding binding, RHI::Texture* texture) { Resources[binding] = texture; }
		void Set(FrameBinding binding, RHI::Buffer* buffer) { Resources[binding] = buffer; }
		bool operator==(const FrameContents& other) const { return Resources == other.Resources; }
		bool operator!=(const FrameContents& other) const { return !(*this == other); }
	};

	// A frame set, made again when its contents change
	class FrameSet
	{
	public:
		// The set of these contents (the one before when they are the same). Null: a binding has no resource (logged once;
		// the set before is kept). What the Basic level's set hasn't got is ignored (RHI/GpuFeatures.h)
		RHI::BindingSet* Update(const FrameContents& contents);
		RHI::BindingSet* Get() const { return m_Set.Get(); }
		void Reset();

	private:
		FrameContents m_Contents;
		RHI::BindingSetHandle m_Set;
		bool m_Reported = false;
	};

	// A material set of these maps (every one present: the material's placeholders stand in for missing maps)
	RHI::BindingSetHandle CreateMaterialSet(const std::array<RHI::Texture*, MaterialMapCount>& maps);
	// (An object set is made by its model, Model, with its own bone buffer and the layout its shader declares for set 2:
	// Shader::GetDeclaredLayout)
}
