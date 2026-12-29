#pragma once

#include "Scene/Components.h"
#include "PathTracer.h"

#include <glm/glm.hpp>

#include <vector>


// Debug views: what the viewport shows instead of the finished image. The G-buffer views are drawn by the viewport
// composite (ViewportComposite.glsl, GBufferView), as the reflections', the lighting views by the PBR shaders (u_ShadowDebug.z), the ray-traced
// views by a compute pass into an image the composite shows (RayTracing).
enum DebugView
{
	DebugViewOff = 0, DebugViewNormals, DebugViewRoughness, DebugViewLinearDepth, DebugViewMotion, DebugViewDirectLight, DebugViewIndirectLight,
	DebugViewSurfaceShading, DebugViewProbeIrradiance, DebugViewReflectionOcclusion, DebugViewAO, DebugViewAODenoised, DebugViewAORaw,
	DebugViewRayTracedNormals, DebugViewRayTracedAlbedo, DebugViewRayTracedInstances,
	DebugViewReflections, DebugViewReflectionsRaw, DebugViewPathTraced,
	DebugViewSMAAEdges, DebugViewSMAAWeights, // SMAA's passes, whichever antialiasing the scene has
	DebugViewTAARejection, // where TAA's history was pulled back, whichever antialiasing the scene has
	DebugViewShadowTransmittance, // the color the sun's light has at each surface, through tinted glass (u_ShadowDebug.z)
	DebugViewHaze, // the distance haze's amount at each surface (u_ShadowDebug.z)
	DebugViewLightGrid, // how many lights each pixel's light grid cell lists (u_ShadowDebug.z, LightGrid)
	DebugViewVolumetricLight, // the light in the air alone (VolumetricLight::Record's lightOnly)
	DebugViewCount
};

inline bool IsRayTracedDebugView(int view)
{
	return view >= DebugViewRayTracedNormals && view <= DebugViewRayTracedInstances;
}

// The views of the reflection image, ray-traced or found in screen space (shown by the viewport composite: the scene
// itself is drawn as usual, because reflections in screen space are looked up in it)
inline bool IsReflectionDebugView(int view)
{
	return view == DebugViewReflections || view == DebugViewReflectionsRaw;
}

// The views that trace rays: not available without ray tracing
inline bool DebugViewNeedsRayTracing(int view)
{
	return IsRayTracedDebugView(view) || view == DebugViewPathTraced;
}

// Which meshes an overlay is drawn for
enum OverlayScope { OverlayScopeOff = 0, OverlayScopeSelected = 1, OverlayScopeAll = 2 };

// Overlays drawn into the scene image for the selection: an outline, wireframes, bounding boxes, vertex vectors
struct OverlaySettings
{
	bool Outline = true;
	float OutlineWidth = 2.0f; // pixels (1..10)
	glm::vec4 OutlineColor = glm::vec4(1.0f, 0.5f, 0.0f, 1.0f);
	int Wireframe = OverlayScopeOff;
	glm::vec4 WireframeColor = glm::vec4(0.1f, 0.9f, 0.3f, 1.0f);
	int BoundingBoxes = OverlayScopeOff;
	glm::vec4 BoundingBoxColor = glm::vec4(0.2f, 0.6f, 1.0f, 1.0f);
	glm::vec4 SelectedBoundingBoxColor = glm::vec4(1.0f, 0.5f, 0.0f, 1.0f); // the selected mesh's box (all boxes of the selected model when no mesh is selected)
	float LineWidth = 1.0f; // wireframe, bounding boxes, and the normal/tangent/bitangent lines (pixels, 1..10)

	// Vertex vectors: a line per vertex along its normal, tangent and/or bitangent
	int Vectors = OverlayScopeOff;
	bool ShowNormals = true;
	bool ShowTangents = false;
	bool ShowBitangents = false;
	float VectorLength = 2.0f; // percent of the model's size (its bounding box diagonal), so it suits models of any scale
	int VectorColorMode = 0;   // 0: by vector (tangent red, bitangent green, normal blue), 1: by direction (xyz as rgb)
};

/**
 * How the renderer shows the scene apart from the finished image: debug views, the grid, the selection and its overlays.
 * The editor's view of the scene, changed in its panels; not saved with the scene. The defaults show nothing extra (a
 * game's view); Editor() gives what the editor starts with.
 */
struct ViewOptions
{
	int DebugView = DebugViewOff;
	float DebugViewDepthRange = 50.0f;  // Linear Depth: the distance shown as white (world units)
	float DebugViewMotionScale = 20.0f; // Motion: the motion shown at full color (pixels per frame)
	PathTracerSettings PathTracer; // the Path Traced view

	bool ShowCascades = false; // the scene tinted by sun shadow cascade: red, green, blue, yellow (nearest to farthest)
	bool ShadowsOnly = false;  // the selected light's shadow alone (see ShadowDebugValue in the PBR shaders)

	// Frustum culling of the main view: off draws every mesh (to compare). Freeze keeps the frustum of the moment it was
	// turned on, so the view can move out of it and look at what is culled; Show Culled draws the culled meshes' boxes
	// and the frozen frustum.
	bool FrustumCulling = true;
	// Occlusion culling of the main view (OcclusionCulling): what is hidden behind walls isn't drawn. Off draws it, to
	// compare; Freeze keeps what is hidden too, and Show Culled draws the hidden meshes' boxes in blue.
	bool OcclusionCulling = true;
	bool FreezeCulling = false;
	bool ShowCulled = false;
	// The main view's repeated static meshes as instanced draws (MeshInstancing): off, one draw per mesh (to
	// compare); Show Instanced tints the copies drawn instanced cyan
	bool MeshInstancing = true;
	bool ShowInstanced = false;
	// Models' levels of detail (their _LOD1, _LOD2 meshes, Model::GetLodCount): by distance, or every model at one level
	// (-1: by distance; 0: full detail, to compare; 1, 2, 3: that level or the model's last); Show Model LOD draws the models
	// at levels 1, 2, 3 in plain yellow, orange, red
	int ModelLod = -1;
	bool ShowModelLod = false;

	// Terrains' levels of detail (TerrainLods): off draws every chunk with every height (to compare); Show Terrain LOD tints
	// each chunk by its level (every height green, then yellow, orange, red, purple, blue, gray)
	bool TerrainLod = true;
	bool ShowTerrainLod = false;
	bool Foliage = true;           // the foliage's copies drawn (off: to compare the frame times)
	bool ShowFoliageCells = false; // the foliage's cells as boxes: green drawn by the main view, gray culled or too far
	// The foliage's models and impostors (Phase 8.4): by distance (each species' Impostor Distance), its models only, or its
	// impostors only (at any distance: to look at them up close)
	enum class FoliageLodMode : int { Distance = 0, ModelsOnly = 1, ImpostorsOnly = 2 };
	FoliageLodMode FoliageLod = FoliageLodMode::Distance;
	bool ShowImpostors = false; // the impostors' cards tinted magenta: which copies are cards

	// The share of the view's size the scene is drawn at (RenderSettings::RenderScale), to compare: 0.5 to 1. 0: as the quality
	// tier or the player's setting has it
	float RenderScale = 0.0f;

	bool EyeAdaptation = false; // the scene's eye adaptation while no game runs too (a changing picture is hard to edit in)

	bool Grid = false;
	float GridScale = 16.025f; // cells across the grid (it spans 32 x 32 units)
	float GridSize = 0.025f;   // line width, as a fraction of a cell

	OverlaySettings Overlays = NoOverlays();

	// The game UI over the image (a game shows it; the editor in Play, and in Edit unless the Viewport's UI toggle is off),
	// and the debug view UI Outlines: the selected UI element's rectangle, its anchors and pivot, and its parent's rectangle
	bool UI = true;
	bool UIOutlines = false;
	// UI Outlines while the game runs (7.3): the element under the mouse and the selected button, instead of the selection
	bool UIOutlinesInGame = false;
	EntityID UIHovered = NoEntity;
	EntityID UISelected = NoEntity;

	// The editor's selection: drawn with the outline and the Selected overlays. The primary entity (one of them) is the
	// light the Shadows Only view shows, when it is a light.
	std::vector<EntityID> Selection;
	EntityID PrimarySelection = NoEntity;

	static ViewOptions Editor()
	{
		ViewOptions options;
		options.Grid = true;
		options.Overlays = OverlaySettings();
		options.UIOutlines = true;
		return options;
	}

private:
	static OverlaySettings NoOverlays()
	{
		OverlaySettings overlays;
		overlays.Outline = false;
		return overlays;
	}
};
