// The probes of the probe volume, shown as small balls (SceneEnvMapVulkan, see EnvMapVulkanProbes): each ball is lit by
// its own probe only, so it shows what the probe holds: the light arriving there from every direction, as a white matte
// ball would show it. Drawn into the scene pass after the opaque meshes.
// No mesh: one square per probe (6 vertices, an instance per probe) that faces the camera; the fragment stage cuts the
// ball out of it and gives it the ball's depth.
// Set 0 is the per-frame set, declared as in the PBR shaders (Include/FrameCamera.glslh, Include/FrameSet.glslh).
// Set 1 is the balls' own: the probes' offsets from the grid for the vertex stage (set 0 has them for the fragment stage
// only, and its layout is the same in every shader).
#type vertex
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

#include "Include/FrameCamera.glslh"
#include "Include/ProbeOctahedral.glslh"

layout (set = 1, binding = 0) uniform texture2D u_ProbePlacement; // a texel per probe: xyz = its offset from the grid

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Probes
{
	vec4 OriginRadius; // xyz: the position of probe (0, 0, 0); w: the balls' radius
	vec4 Spacing;      // xyz: from a probe to its neighbors; w: what the balls show (0 the light, 1 how far the probe
	                   // sees, 2 its state)
	ivec4 Counts;      // xyz: probes along each axis
	vec4 CameraRight;  // xyz: the camera's right and up directions in the world
	vec4 CameraUp;
} u_Probes;

layout (location = 0) out vec2 v_Local;                // the position in the square, -1..1
layout (location = 1) flat out ivec3 v_Probe;
layout (location = 2) flat out vec4 v_CenterRadius;
layout (location = 3) flat out vec3 v_CameraRight;
layout (location = 4) flat out vec3 v_CameraUp;
layout (location = 5) flat out mat4 v_ViewProjection;  // locations 5 to 8
layout (location = 9) flat out float v_Show;

const vec2 Corners[6] = vec2[6](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));

void main()
{
	// The instance index counts the probes layer by layer, row by row
	ivec3 counts = u_Probes.Counts.xyz;
	int index = gl_InstanceIndex;
	ivec3 probe = ivec3(index % counts.x, (index / counts.x) % counts.y, index / (counts.x * counts.y));
	vec3 center = u_Probes.OriginRadius.xyz + vec3(probe) * u_Probes.Spacing.xyz + texelFetch(u_ProbePlacement, ProbeTile(probe, counts), 0).xyz;

	vec2 corner = Corners[gl_VertexIndex];
	vec3 position = center + (corner.x * u_Probes.CameraRight.xyz + corner.y * u_Probes.CameraUp.xyz) * u_Probes.OriginRadius.w;

	v_Local = corner;
	v_Probe = probe;
	v_CenterRadius = vec4(center, u_Probes.OriginRadius.w);
	v_CameraRight = u_Probes.CameraRight.xyz;
	v_CameraUp = u_Probes.CameraUp.xyz;
	v_ViewProjection = u_ViewProjectionMatrix;
	v_Show = u_Probes.Spacing.w;
	gl_Position = u_ViewProjectionMatrix * vec4(position, 1.0);
}

// ---------------------------------------------------------------------------------------------------

#type fragment
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

// The per-frame set 0 (with the probe atlases) and the probes' functions
#include "Include/ShadeSurface.glslh"

layout (location = 0) in vec2 v_Local;
layout (location = 1) flat in ivec3 v_Probe;
layout (location = 2) flat in vec4 v_CenterRadius;
layout (location = 3) flat in vec3 v_CameraRight;
layout (location = 4) flat in vec3 v_CameraUp;
layout (location = 5) flat in mat4 v_ViewProjection;
layout (location = 9) flat in float v_Show;

layout (location = 0) out vec4 o_Color;

void main()
{
	float distance2 = dot(v_Local, v_Local);
	if (distance2 > 1.0)
	{
		discard; // outside the ball's outline
	}
	// The ball's normal at this pixel (the camera is treated as far away: fine for a small ball)
	vec3 toCamera = normalize(cross(v_CameraRight, v_CameraUp));
	vec3 normal = normalize(v_Local.x * v_CameraRight + v_Local.y * v_CameraUp + sqrt(1.0 - distance2) * toCamera);

	// The ball's own depth, so it is hidden by (and hides) the scene as a ball would
	vec4 clip = v_ViewProjection * vec4(v_CenterRadius.xyz + normal * v_CenterRadius.w, 1.0);
	gl_FragDepth = clip.z / clip.w;

	// What the probe holds for the normal: the light arriving from that side, as a white matte surface sends it back.
	// A probe that isn't in use is shown dark red.
	vec3 shown = pow(ProbeStoredIrradiance(v_Probe, normal), vec3(u_ProbeSpacing.w));
	if (v_Show > 0.5)
	{
		// Visibility: how far the probe sees towards the normal, white = as far as it stores (1.5 x a cell's diagonal),
		// dark = a surface close by
		float seen = textureLod(u_ProbeVisibility, ProbeAtlasUV(v_Probe, normal, ProbeVisibilityTexels, u_ProbeAtlasSizes.zw), 0.0).r;
		shown = vec3(seen / (1.5 * length(u_ProbeSpacing.xyz)));
	}
	vec4 data = ProbeData(v_Probe);
	if (v_Show > 1.5)
	{
		// State: green = where the grid puts it, yellow = moved out of a mesh or away from a surface, red = switched off
		// (inside a mesh with no way out). Shaded a little so the balls read as balls.
		vec3 state = data.w < 0.5 ? vec3(0.8, 0.08, 0.08) : (dot(data.xyz, data.xyz) > 1.0e-8 ? vec3(1.0, 0.72, 0.1) : vec3(0.15, 0.7, 0.25));
		o_Color = vec4(state * (0.6 + 0.4 * normal.y), 1.0);
		return;
	}
	o_Color = data.w > 0.5 ? vec4(shown, 1.0) : vec4(0.25, 0.0, 0.0, 1.0);
}
