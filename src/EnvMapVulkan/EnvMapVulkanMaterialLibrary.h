#pragma once

#include "Assets/TextureCook.h"
#include "H2M/Core/RefH2M.h"
#include "Core/EnginePaths.h"
#include "H2M/Platform/Vulkan/VulkanMaterialH2M.h"
#include "H2M/Renderer/ModelH2M.h"
#include "H2M/Renderer/TextureH2M.h"

#include <array>
#include <functional>
#include <string>
#include <vector>


/**
 * A material of the Vulkan Material Library (SceneEnvMapVulkan). It exists independently of any model and can be used by
 * any number of meshes of any models:
 * - values (albedo color, metalness, roughness, toggles...): the uniform storage of a VulkanMaterialH2M, pushed as push constants
 * - texture maps: the material's own binding set, set 1 of the mesh shaders (VulkanShaderH2M::MaterialDescriptorSet), of
 *   the layout EnvMapVulkanBindings declares; made again when a map changed (binding sets are immutable)
 */
class EnvMapVulkanMaterial : public H2M::RefCountedH2M
{
public:
	// Material map slots, in the order of the set 1 bindings in HazelPBR_Static.glsl / HazelPBR_Anim.glsl
	enum Map : uint32_t { Albedo = 0, Normal, Metalness, Roughness, Emissive, AmbientOcclusion, MapCount };

	static const char* GetMapTextureName(uint32_t slot); // "u_AlbedoTexture"...
	static const char* GetMapToggleName(uint32_t slot);  // "u_MaterialUniforms.AlbedoTexToggle"...
	static bool IsColorMap(uint32_t slot) { return slot == Albedo || slot == Emissive; } // sRGB data; the others are linear
	static TextureCook::MapKind GetMapKind(uint32_t slot)
	{
		return IsColorMap(slot) ? TextureCook::MapKind::Color : slot == Normal ? TextureCook::MapKind::Normal : TextureCook::MapKind::Data;
	}

	// The use of a map by its key in a material file ("Albedo"). False: not a map's key
	static bool FindMapKind(const std::string& key, TextureCook::MapKind& kind);

	EnvMapVulkanMaterial(const std::string& name);

	const std::string& GetName() const { return m_Name; }
	void SetName(const std::string& name) { m_Name = name; }

	// Values, edited in place by the Material Editor (e.g. Get<float>("u_MaterialUniforms.Roughness"))
	template<typename T>
	T& Get(const std::string& name) { return m_Values->Get<T>(name); }
	H2M::BufferH2M GetUniformStorageBuffer() { return m_Values->GetUniformStorageBuffer(); }

	// The material set of its maps (white placeholders where none), made when a map changed since the last call; the
	// set before is freed after the frames in flight that use it. GetDescriptorSet: its Vulkan descriptor set, for the
	// passes that still bind sets themselves
	RHI::BindingSet* GetBindingSet();
	VkDescriptorSet GetDescriptorSet();

	// A map is "present" when a texture is bound to its slot; whether the shader samples it is the slot's toggle value
	bool HasMap(uint32_t slot) const { return slot < MapCount && m_Maps[slot]; }
	H2M::RefH2M<H2M::Texture2D_H2M> GetMap(uint32_t slot) const { return slot < MapCount ? m_Maps[slot] : H2M::RefH2M<H2M::Texture2D_H2M>(); }
	// Binds a texture to the slot and turns its toggle on (the next GetBindingSet makes a new set)
	void SetMap(uint32_t slot, H2M::RefH2M<H2M::Texture2D_H2M> texture);
	// Binds the white placeholder and turns the toggle off: the shader uses the material's value instead
	void RemoveMap(uint32_t slot);

	// The surface: how light meets the material
	// - Opaque: the PBR shaders. Light is reflected (specular) or scattered back (diffuse, the albedo); nothing passes through.
	// - Glass: Glass_Static.glsl. Light passes through it, bent by its index of refraction: what's behind is seen through it,
	//   moved by the refraction, tinted by the albedo color (or map), blurred by the roughness (frosted glass) and rippled
	//   by the normal map; it reflects the environment and the lights more at grazing angles (Fresnel). Metalness and AO
	//   don't apply. Drawn after the opaque meshes and the water, sorted back to front (see EnvMapVulkanGlass).
	// - Cutout: opaque, with holes: where the albedo map's alpha is below the cutoff there is no surface at all (leaves,
	//   eyelashes, a fence). The passes that write depth (the G-buffer prepass, the shadow maps, the water's reflection)
	//   draw it with pipelines that discard those pixels; the scene pass then shades only what is left (depth EQUAL). The
	//   ray tracing and the probes see it as opaque.
	// - Display: a screen (7.5: a monitor showing a render texture). Not lit: it shows its emissive map's colors as they
	//   are, as the picture's camera saw them (the view's exposure and tonemapping undone for it, so they reach the screen
	//   unchanged), times the emissive intensity (1: as the picture is). No reflections, no albedo. Opaque in every pass;
	//   the ray tracing and the probes see its emissive map as light.
	enum class Surface : uint32_t { Opaque = 0, Glass = 1, Cutout = 2, Display = 3 };
	// The glass values (used only by glass)
	enum GlassValue : uint32_t
	{
		GlassIOR = 0,     // index of refraction: 1 (air: no bending), 1.33 water, 1.5 glass, 2.42 diamond
		GlassThickness,   // meters the light travels inside the glass: how far what's behind seems to move
		GlassCastShadows, // GlassShadowMode: its shadow. As a number in the file: materials saved when this was on (1) or off (0) stay so
		GlassSolid,       // 1: a solid body (a block, a ball): the light bends entering and leaving, as through a lens;
		                  // 0: thin (a pane, a shell, a hollow vase): what's behind only shifts a little
		GlassValueCount
	};
	// What glass does to the light that passes through it
	enum class GlassShadowMode : uint32_t
	{
		None = 0,   // the light passes as if it weren't there
		Full = 1,   // a full shadow, as an opaque mesh casts
		Tinted = 2, // the light passes, with the glass's color: lighter than an opaque mesh's shadow
	};
	GlassShadowMode GetGlassShadowMode() const
	{
		const float value = m_GlassValues[GlassCastShadows];
		return value > 1.5f ? GlassShadowMode::Tinted : value > 0.5f ? GlassShadowMode::Full : GlassShadowMode::None;
	}
	Surface GetSurface() const { return m_Surface; }
	void SetSurface(Surface surface) { m_Surface = surface; }
	bool IsGlass() const { return m_Surface == Surface::Glass; }
	bool IsCutout() const { return m_Surface == Surface::Cutout; }
	bool IsDisplay() const { return m_Surface == Surface::Display; }
	// Cutout: the alpha below which the surface is cut away (0 to 1); edited in place by the Material Editor
	float& GetCutoff() { return m_Cutoff; }
	float GetCutoff() const { return m_Cutoff; }
	// Every map read mirrored left-right (u -> 1 - u, before the tiling): a mirror showing a render texture (7.5), whose
	// camera is an ordinary camera looking back. Opaque, cutout and display surfaces (not glass). Edited in place
	bool& GetFlipHorizontally() { return m_FlipHorizontally; }
	bool GetFlipHorizontally() const { return m_FlipHorizontally; }
	// Edited in place by the Material Editor, like Get<float>
	float& GetGlassValue(GlassValue value) { return m_GlassValues[value]; }
	float GetGlassValue(GlassValue value) const { return m_GlassValues[value]; }

	// Where an imported material came from (empty for materials created in the editor)
	const std::string& GetSourceFile() const { return m_SourceFile; }
	uint32_t GetSourceIndex() const { return m_SourceIndex; }

	// Identity and file: a random ID, unique and kept in the material's file (scenes refer to materials by it), and the
	// .mmat file the material was last saved to or loaded from (empty: never saved)
	uint64_t GetID() const { return m_ID; }
	const std::string& GetFilePath() const { return m_FilePath; }
	// Not saved yet, or changed (name, values, maps) since it was saved or loaded
	bool HasUnsavedChanges() const;
	// A hash of the name, the values and the maps (files and toggles); of a variant: its parent, its overrides and their values
	uint64_t ComputeContentHash() const;

	// Variants ("Make Unique"): a material with a parent material. Each property is either inherited (the parent's value,
	// including later changes to the parent) or overridden (the variant's own value). A new variant overrides nothing, so it
	// looks like its parent; editing an inherited property overrides it (see EnvMapVulkanMaterialLibrary::ResolveVariants).
	// The variant still has all the values and maps itself (the inherited ones copied from the parent), so it is drawn
	// like any other material.
	enum Property : uint32_t
	{
		AlbedoColorProperty = 0,
		MetalnessProperty, RoughnessProperty, TilingFactorProperty, EmissiveIntensityProperty, MetalRoughPackedProperty, RadiancePrefilterProperty,
		FirstMapProperty, // a map slot's property (its texture and its toggle): FirstMapProperty + Map
		SurfaceProperty = FirstMapProperty + MapCount,
		FirstGlassProperty, // a glass value's property: FirstGlassProperty + GlassValue
		CutoffProperty = FirstGlassProperty + GlassValueCount,
		FlipHorizontallyProperty,
		PropertyCount
	};
	static Property GetMapProperty(uint32_t slot) { return (Property)(FirstMapProperty + slot); }
	static Property GetGlassProperty(GlassValue value) { return (Property)(FirstGlassProperty + value); }
	static bool IsMapProperty(Property property) { return property >= FirstMapProperty && property < FirstMapProperty + MapCount; }
	static bool IsGlassProperty(Property property) { return property >= FirstGlassProperty && property < CutoffProperty; }
	static const char* GetPropertyKey(Property property); // as in material files: "AlbedoColor", "Metalness"... "AlbedoMap"...

	bool IsVariant() const { return m_ParentID != 0; }
	uint64_t GetParentID() const { return m_ParentID; }
	bool IsOverridden(Property property) const { return (m_Overrides & (1u << property)) != 0; }
	uint32_t GetOverrideCount() const;

private:

	// Remembers the current values as the resolved ones: a later difference is an edit (see ResolveVariants)
	void TakeResolvedSnapshot();

	// The values and maps of a material at one moment
	struct State
	{
		glm::vec3 AlbedoColor = glm::vec3(0.0f);
		std::array<float, FirstMapProperty - MetalnessProperty> Values{}; // [property - MetalnessProperty]
		std::array<H2M::RefH2M<H2M::Texture2D_H2M>, MapCount> Maps;
		std::array<float, MapCount> Toggles{};
		Surface SurfaceType = Surface::Opaque;
		std::array<float, GlassValueCount> Glass{};
		float Cutoff = 0.5f;
		bool FlipHorizontally = false;
	};
	State CaptureState();
	static bool PropertyEquals(const State& a, const State& b, Property property);
	static void CopyProperty(State& to, const State& from, Property property);
	// Sets a property to its value in the state (a map: writes the descriptor if the texture differs, see SetMap)
	void ApplyProperty(const State& state, Property property);

private:
	uint64_t m_ParentID = 0;  // 0: not a variant
	uint32_t m_Overrides = 0; // a bit per Property
	State m_Resolved;         // a variant's values as ResolveVariants last left them

private:
	uint64_t m_ID = 0;
	std::string m_FilePath;
	uint64_t m_SavedHash = 0; // ComputeContentHash when saved or loaded
	std::string m_Name;
	H2M::RefH2M<H2M::VulkanMaterialH2M> m_Values; // created with the shared HazelPBR_Static shader: the values
	std::array<H2M::RefH2M<H2M::Texture2D_H2M>, MapCount> m_Maps; // keeps the bound images alive (null: placeholder bound)
	RHI::BindingSetHandle m_BindingSet; // of m_Maps; null: to be made (a map changed)
	Surface m_Surface = Surface::Opaque;
	std::array<float, GlassValueCount> m_GlassValues = { 1.5f, 0.2f, 2.0f, 1.0f }; // see GlassValue. New glass: a tinted shadow
	float m_Cutoff = 0.5f;
	bool m_FlipHorizontally = false;

	std::string m_SourceFile;
	uint32_t m_SourceIndex = 0;

	friend class EnvMapVulkanMaterialLibrary;
};

/**
 * All materials of the scene, in creation order. Materials loaded with a model are imported once per model file and
 * material index: loading the same model again reuses them (as a model asset's materials in Unity or Unreal).
 */
class EnvMapVulkanMaterialLibrary
{
public:
	static const std::vector<H2M::RefH2M<EnvMapVulkanMaterial>>& GetMaterials() { return s_Materials; }

	// A new material with default values and no maps ("New Material")
	static H2M::RefH2M<EnvMapVulkanMaterial> CreateMaterial(const std::string& name = "New Material");
	// A copy with the same values and maps, independent of the original ("Duplicate"); a copy of a variant is a variant of
	// the same parent with the same overrides
	static H2M::RefH2M<EnvMapVulkanMaterial> Duplicate(H2M::RefH2M<EnvMapVulkanMaterial> material);

	// Variants (see EnvMapVulkanMaterial::Property)
	// A new variant of the material, "<name> (Variant)", overriding nothing ("Make Unique")
	static H2M::RefH2M<EnvMapVulkanMaterial> CreateVariant(H2M::RefH2M<EnvMapVulkanMaterial> parent);
	// The variant's parent in the library (null: not a variant, or its parent isn't in the library)
	static H2M::RefH2M<EnvMapVulkanMaterial> GetParent(const H2M::RefH2M<EnvMapVulkanMaterial>& material);
	// The property is inherited again: it gets the parent's value at the next ResolveVariants
	static void ResetOverride(H2M::RefH2M<EnvMapVulkanMaterial> material, EnvMapVulkanMaterial::Property property);
	// The variant becomes an independent material with its current values ("Make Independent")
	static void Detach(H2M::RefH2M<EnvMapVulkanMaterial> material);
	// Gives each variant its parent's value of every inherited property (parents first, so variants of variants follow).
	// An inherited property whose value changed since the last call was edited (Material Editor, a map dropped or removed,
	// a value set by code): it becomes an override, and keeps its value. Called at the start of a frame, before anything
	// is recorded: beforeMapChange runs once before the first descriptor write (to wait for frames in flight).
	// Returns whether a map changed.
	static bool ResolveVariants(const std::function<void()>& beforeMapChange);
	// The library's material for one of a model's own materials (index into ModelH2M::GetMaterials), imported if needed: a
	// material imported from (or saved from) the same model file and index is reused. The Default material for a bad index.
	static H2M::RefH2M<EnvMapVulkanMaterial> ImportModelMaterial(H2M::RefH2M<H2M::ModelH2M> model, uint32_t index);
	// The fallback for meshes whose model has no material for them (created on first use)
	static H2M::RefH2M<EnvMapVulkanMaterial> GetDefaultMaterial();

	// Removes the material from the library. Callers make sure no mesh uses it any more, and that the GPU is idle.
	// Its variants become independent materials (Detach).
	static void Remove(H2M::RefH2M<EnvMapVulkanMaterial> material);
	static void Clear();

	// Renames the material; the name is trimmed and kept unique ("name (2)"...). An empty or unchanged name does nothing.
	static void Rename(H2M::RefH2M<EnvMapVulkanMaterial> material, const std::string& name);

	// "name", or "name (2)", "name (3)"... if the name is taken
	static std::string MakeUniqueName(const std::string& name);

	// Material files (.mmat, YAML): the name, the values, the maps (image files and whether they are used) and, for an
	// imported material, the model file and material index it came from (so loading that model again reuses it).
	// Paths are written and read through ProjectPaths: relative to the open project's folder or to the engine's.
	static constexpr const char* MaterialsFolder = ASSETS_DIR "/Materials"; // the engine's (its assets folder is lowercase)
	static constexpr const char* FileExtension = ".mmat";

	// Where materials never saved go: the open project's asset folder's Materials, else the engine's MaterialsFolder
	static std::string GetMaterialsFolder();

	// A file name (without extension) for files the engine saves: only letters, digits, '-', '_' and '.'. A run of spaces
	// and other characters becomes one '_' (dropped at the start and the end): "DamagedHelmet Material 1" ->
	// "DamagedHelmet_Material_1", "Glass/Metal: 50%" -> "Glass_Metal_50". fallback: when nothing is left.
	static std::string MakeFileName(const std::string& name, const std::string& fallback);

	static H2M::RefH2M<EnvMapVulkanMaterial> FindByID(uint64_t id);
	// Writes the material to filepath (its file name made by MakeFileName); empty: to its own file, or (never saved) to
	// GetMaterialsFolder()/<name>.mmat (MakeFileName, "_2", "_3"... when taken). Returns false (logged) when it can't be written.
	// A variant's file has its parent (ID and file) and the list of its overrides; a parent never saved is saved first.
	static bool Save(H2M::RefH2M<EnvMapVulkanMaterial> material, const std::string& filepath = "");
	// Reads a material file: into the library's material with the same ID (its values and maps are replaced: the GPU must
	// be idle, its descriptor set may be in use), or as a new material. Returns the material, or null (logged) on failure.
	// A variant whose parent isn't in the library loads the parent's file too.
	static H2M::RefH2M<EnvMapVulkanMaterial> Load(const std::string& filepath);

private:
	static std::vector<H2M::RefH2M<EnvMapVulkanMaterial>> s_Materials;
	static H2M::RefH2M<EnvMapVulkanMaterial> s_DefaultMaterial;
};
