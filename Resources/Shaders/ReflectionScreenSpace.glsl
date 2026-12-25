// Screen-space reflections, step 1 without ray tracing (see Reflections and Phase H.5 of
// docs/rendering/SSAO_GI_RayTracing_Guide.html): what each pixel's surface reflects, looked up in the picture itself.
// A ray leaves the surface the way a reflection does and is followed across the screen, pixel by pixel in big steps. At
// each step its distance from the camera is compared with the depth buffer's: once the ray is behind what is drawn there,
// it has hit it. That pixel's color is the reflected light: from the last frame's picture (this frame's isn't drawn
// yet), at the place the surface had then (the G-buffer's motion).
//
// Only what is in the picture can be reflected: nothing beside it, behind the camera or hidden behind something else.
// There the ray finds nothing, and the environment's reflection stays, as without this pass. Close to the picture's
// edges the reflection fades out, so it doesn't end in a hard line.
//
// Needs no ray tracing and no pictures of its own: the depth buffer, the G-buffer and the last frame.
// Written: a = how sure the ray is of what it found (0: nothing, the environment's reflection stays), rgb = the reflected
// light times a, so that averages of several pixels count only those that found something; and the pixel's linear depth
// for the passes after this one. All positions and directions are in view space.
#type compute
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

#include "Include/Samplers.glslh" // the samplers its textures are read with
layout (binding = 0) uniform texture2D u_SceneDepth;       // the depth buffer
layout (binding = 1) uniform texture2D u_NormalRoughness;  // the G-buffer: xyz = world normal (0: no surface), w = roughness
layout (binding = 2) uniform texture2D u_Motion;           // the G-buffer: how far each pixel moved since the last frame (UV)
layout (binding = 3) uniform texture2D u_LastFrame;        // the last frame's scene, HDR
layout (binding = 4, rgba16f) restrict writeonly uniform image2D o_Reflection;
layout (binding = 5, r32f) restrict writeonly uniform image2D o_Depth;

// Must match Reflections::ScreenSpacePush
#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS ReflectionScreenSpacePush
{
	vec4 ViewX;      // offset 0:  xyz = the view matrix's first row (world to view space); w = this frame's noise number
	vec4 ViewY;      // offset 16: xyz = its second row; w = the max roughness
	vec4 ViewZ;      // offset 32: xyz = its third row; w = full-size pixels per pixel of the pass (along an axis)
	vec4 Projection; // offset 48: x = P[0][0], y = P[1][1], z = P[2][0], w = P[2][1]
	vec4 Depth;      // offset 64: x = P[2][2], y = P[3][2], z = P[2][3] (-1 or 1: clip w = view z * this)
} u_Trace;

#include "Include/ReflectionRays.glslh"

const int MaxSteps = 64;             // across the screen; a short ray takes fewer
const int RefineSteps = 6;           // then between the last two of them: half the way each time
const float MaxDistance = 1000.0;    // how far a ray goes (world units), if it stays in the picture
const float EdgeFade = 0.08;         // the part of the picture at each edge where the reflection fades out
const float ViewModelDepthMax = 0.1; // the view models' pressed depth (as in Include/SSAO.glslh): not a real place

// The depth buffer's value as the distance along the camera's view direction (positive in front of the camera)
float LinearDepth(float depth)
{
	float viewZ = u_Trace.Depth.y / (depth * u_Trace.Depth.z - u_Trace.Depth.x);
	return viewZ * u_Trace.Depth.z;
}

// The view-space position of what is seen at a screen position (UV) at that distance
vec3 ViewPosition(vec2 uv, float linearDepth)
{
	float viewZ = linearDepth * u_Trace.Depth.z;
	return vec3(((uv * 2.0 - 1.0) * linearDepth - u_Trace.Projection.zw * viewZ) / u_Trace.Projection.xy, viewZ);
}

// and back
vec2 ScreenPosition(vec3 view)
{
	return (u_Trace.Projection.xy * view.xy + u_Trace.Projection.zw * view.z) / (view.z * u_Trace.Depth.z) * 0.5 + 0.5;
}

vec3 PixelPosition(ivec2 pixel, ivec2 size)
{
	pixel = clamp(pixel, ivec2(0), size - 1);
	return ViewPosition((vec2(pixel) + 0.5) / vec2(size), LinearDepth(texelFetch(u_SceneDepth, pixel, 0).r));
}

vec3 ViewNormal(vec3 world)
{
	return vec3(dot(u_Trace.ViewX.xyz, world), dot(u_Trace.ViewY.xyz, world), dot(u_Trace.ViewZ.xyz, world));
}

// The distance of what is drawn at a screen position; negative: nothing a ray can hit (the sky, a view model)
float SceneDistance(vec2 uv, ivec2 size)
{
	float depth = texelFetch(u_SceneDepth, clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1), 0).r;
	return depth >= 1.0 || depth < ViewModelDepthMax ? -1.0 : LinearDepth(depth);
}

// 1 inside the picture, falling to 0 at its edges
float InsidePicture(vec2 uv)
{
	vec2 edge = smoothstep(vec2(0.0), vec2(EdgeFade), min(uv, 1.0 - uv));
	return edge.x * edge.y;
}

// Follows a ray across the screen. True: it hit something, seen at hitUV
bool March(vec3 origin, vec3 direction, float jitter, ivec2 size, out vec2 hitUV)
{
	hitUV = vec2(0.0);
	// The ray's end: at the max distance, or before it passes the camera's near plane
	float startDistance = origin.z * u_Trace.Depth.z;
	float away = direction.z * u_Trace.Depth.z; // how much farther from the camera it gets per unit
	float nearest = LinearDepth(0.0) * 1.01;
	if (startDistance <= nearest)
	{
		return false;
	}
	float rayLength = away < 0.0 ? min(MaxDistance, (startDistance - nearest) / -away) : MaxDistance;
	vec3 end = origin + direction * rayLength;
	vec2 startUV = ScreenPosition(origin);
	vec2 path = ScreenPosition(end) - startUV;
	// and before it leaves the picture (the part of the path to each edge)
	vec2 toEdge = vec2(path.x > 0.0 ? 1.0 - startUV.x : -startUV.x, path.y > 0.0 ? 1.0 - startUV.y : -startUV.y);
	float reach = 1.0;
	reach = abs(path.x) > 0.000001 ? min(reach, toEdge.x / path.x) : reach;
	reach = abs(path.y) > 0.000001 ? min(reach, toEdge.y / path.y) : reach;
	float pixels = length(path * reach * vec2(size));
	if (reach <= 0.0 || pixels < 1.0)
	{
		return false;
	}

	// Along the path on the screen 1 / distance changes evenly (perspective), the distance itself doesn't
	float startInverse = 1.0 / startDistance;
	float endInverse = 1.0 / (end.z * u_Trace.Depth.z);
	int steps = clamp(int(pixels * 0.5), 1, MaxSteps);
	float before = 0.0;                   // the last step's place on the path, and the ray's distance there
	float beforeDistance = startDistance;
	for (int i = 0; i < steps; i++)
	{
		// Closer steps at the start: most reflections are of something near
		float x = (float(i) + jitter) / float(steps);
		float here = reach * x * sqrt(x);
		float rayDistance = 1.0 / mix(startInverse, endInverse, here);
		float sceneDistance = SceneDistance(startUV + path * here, size);
		// Behind what is drawn there, but not far behind: then it passes behind the object, and its other side isn't known
		float thickness = 0.1 + 0.03 * sceneDistance;
		if (sceneDistance > 0.0 && rayDistance >= sceneDistance && min(rayDistance, beforeDistance) <= sceneDistance + thickness)
		{
			// The place where it went in, between the last step and this one
			float outside = before, inside = here;
			for (int r = 0; r < RefineSteps; r++)
			{
				float middle = 0.5 * (outside + inside);
				float middleScene = SceneDistance(startUV + path * middle, size);
				bool isInside = middleScene > 0.0 && 1.0 / mix(startInverse, endInverse, middle) >= middleScene;
				inside = isInside ? middle : inside;
				outside = isInside ? outside : middle;
			}
			vec2 uv = startUV + path * inside;
			float found = SceneDistance(uv, size);
			float ray = 1.0 / mix(startInverse, endInverse, inside);
			float interval = abs(ray - 1.0 / mix(startInverse, endInverse, outside)); // what the ray moves in the last interval
			if (found > 0.0 && ray - found <= 0.02 + 0.01 * found + 2.0 * interval)
			{
				// Only a side that faces the ray: of what it meets from behind, the picture shows the other side
				vec3 hitNormal = texelFetch(u_NormalRoughness, clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1), 0).xyz;
				if (dot(ViewNormal(hitNormal), direction) < 0.1)
				{
					hitUV = uv;
					return true;
				}
			}
			// It passes behind an object's edge: on
		}
		before = here;
		beforeDistance = rayDistance;
	}
	return false;
}

layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, imageSize(o_Reflection))))
	{
		return;
	}
	// A pixel of the pass stands for the first of the full-size pixels it covers
	ivec2 fullSize = textureSize(u_NormalRoughness, 0);
	int scale = int(u_Trace.ViewZ.w);
	ivec2 fullPixel = min(pixel * scale, fullSize - 1);
	float deviceDepth = texelFetch(u_SceneDepth, fullPixel, 0).r;
	float depth = LinearDepth(deviceDepth);
	imageStore(o_Depth, pixel, vec4(depth));

	vec4 normalRoughness = texelFetch(u_NormalRoughness, fullPixel, 0);
	float roughness = normalRoughness.w;
	if (dot(normalRoughness.xyz, normalRoughness.xyz) < 0.01 || roughness >= u_Trace.ViewY.w || deviceDepth < ViewModelDepthMax)
	{
		imageStore(o_Reflection, pixel, vec4(0.0)); // the sky, too rough, or a view model: no reflection from here
		return;
	}

	vec3 position = ViewPosition((vec2(fullPixel) + 0.5) / vec2(fullSize), depth);
	vec3 V = normalize(-position);
	vec3 N = normalize(ViewNormal(normalRoughness.xyz));
	if (dot(N, V) < 0.0)
	{
		N = -N; // the back of a two-sided mesh
	}

	// The surface's own normal, from the positions around the pixel (the G-buffer's is the shading normal, bent by the
	// normal map). On each axis the neighbor closer to the pixel is taken: the other may belong to another surface.
	vec3 left = position - PixelPosition(fullPixel - ivec2(1, 0), fullSize);
	vec3 right = PixelPosition(fullPixel + ivec2(1, 0), fullSize) - position;
	vec3 up = position - PixelPosition(fullPixel - ivec2(0, 1), fullSize);
	vec3 down = PixelPosition(fullPixel + ivec2(0, 1), fullSize) - position;
	vec3 geometryNormal = cross(dot(left, left) < dot(right, right) ? left : right, dot(up, up) < dot(down, down) ? up : down);
	geometryNormal = dot(geometryNormal, geometryNormal) > 0.0 ? normalize(geometryNormal) : N;
	if (dot(geometryNormal, V) < 0.0)
	{
		geometryNormal = -geometryNormal;
	}

	uint random = Hash(uint(pixel.x) + Hash(uint(pixel.y) + Hash(uint(u_Trace.ViewX.w))));
	vec3 direction = ReflectionDirection(V, N, geometryNormal, roughness, random);
	// The ray starts a little off the surface: the position comes from the depth buffer, which gets coarser with the distance
	vec3 origin = position + geometryNormal * (0.002 + 0.001 * depth + 0.00002 * depth * depth);

	vec4 result = vec4(0.0);
	vec2 hitUV;
	if (March(origin, direction, 0.05 + 0.95 * NextRandom(random), fullSize, hitUV))
	{
		// Where that surface was in the last frame's picture
		vec2 lastUV = hitUV - texelFetch(u_Motion, clamp(ivec2(hitUV * vec2(fullSize)), ivec2(0), fullSize - 1), 0).rg;
		float sure = InsidePicture(hitUV) * InsidePicture(lastUV);
		vec3 radiance = textureLod(sampler2D(u_LastFrame, s_LinearClamp), lastUV, 0.0).rgb;
		// (all of it finite: what isn't would come back every frame)
		if (all(greaterThanEqual(radiance, vec3(0.0))) && all(lessThan(radiance, vec3(65000.0))))
		{
			result = vec4(min(radiance, vec3(ReflectionMaxRadiance)) * sure, sure);
		}
	}
	imageStore(o_Reflection, pixel, result);
}
