// Ray-traced reflections, step 1 (see Reflections and Phase H.3 of
// docs/rendering/SSAO_GI_RayTracing_Guide.html): what each pixel's surface reflects, found by a ray.
// The mesh shaders take their reflections from the environment map, which shows the sky and nothing of the scene: a room
// reflects the sky through its walls. Here a ray leaves the surface the way a reflection does and brings back what it
// really meets: another surface, lit, or the sky when nothing is in the way.
//
// Per pixel of the pass (from the G-buffer: depth, normal, roughness):
//   - the direction: mirrored at the normal on a smooth surface; on a rougher one mirrored at a tiny facet whose tilt
//     is drawn from the surface's roughness (the GGX distribution, only the facets the viewer can see), a different
//     one for every pixel and frame. Averaged over pixels and frames (the passes after this one) that is the blurred
//     reflection of a rough surface.
//   - what the ray hits is lit as a matte surface (ShadeSurfaceDiffuse: the lights with shadow rays, what it emits, the
//     probes' light), plus the probes' light from the side it would mirror, as its own blurry reflection (a metal has
//     no matte light at all). When that is a mirror itself (smooth metal), the ray goes on from there the same way
//     (the Bounces setting): two chrome balls show each other with their reflections.
//   - a ray that hits nothing gets the environment's light, as the mesh shaders read it.
// A surface rougher than the Max Roughness setting gets no ray (its reflection is so blurred that the environment's is
// close enough, and its rays would be all noise): weight 0, and the mesh shaders keep the environment's reflection.
// Written: rgb = the reflected light, a = the weight (1: use it; falling to 0 towards the max roughness), and the
// pixel's linear depth for the passes after this one.
// Sets: 0 the per-frame set's contents, 1 the pass's own, 3 the ray tracing set.
#type compute
#version 460 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

#include "Include/RayTracing.glslh"

// Must match Reflections::TracePush
#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS ReflectionTracePush
{
	mat4 InverseViewProjection; // offset 0:   clip space to world space
	vec4 CameraPosition;        // offset 64:  xyz; w = this frame's noise number
	vec4 Params;                // offset 80:  x = the max roughness, y = full-size pixels per pixel of the pass (along an
	                            //             axis), z = 1: the sun casts shadows, w = the angle a full-size pixel covers
	vec4 Depth;                 // offset 96:  x = P[2][2], y = P[3][2], z = P[2][3] (the projection's depth terms), w = how
	                            //             many rays follow each other at most (1: no reflections in reflections)
} u_Trace;

#define RAY_TRACED_SUN_SHADOWS (u_Trace.Params.z > 0.5)
#include "Include/ShadeSurfaceRayTraced.glslh"

layout (set = 1, binding = 0) uniform texture2D u_SceneDepth;       // the depth buffer
layout (set = 1, binding = 1) uniform texture2D u_NormalRoughness;  // the G-buffer: xyz = world normal (0: no surface), w = roughness
layout (set = 1, binding = 2, rgba16f) restrict writeonly uniform image2D o_Reflection;
layout (set = 1, binding = 3, r32f) restrict writeonly uniform image2D o_Depth;

#include "Include/ReflectionRays.glslh"

const float MinFollowed = 0.2;       // a reflection in a reflection that keeps less of the light isn't followed
const float MissDistance = 10000.0;
const float FadeStart = 0.75;        // of the max roughness: from here the weight falls to 0

// The depth buffer's value as the distance from the camera along its view direction
float LinearDepth(float depth)
{
	float viewZ = u_Trace.Depth.y / (depth * u_Trace.Depth.z - u_Trace.Depth.x);
	return viewZ * u_Trace.Depth.z;
}

// The world position of a full-size pixel's surface point
vec3 PixelPosition(ivec2 fullPixel, ivec2 fullSize)
{
	fullPixel = clamp(fullPixel, ivec2(0), fullSize - 1);
	vec2 ndc = (vec2(fullPixel) + 0.5) / vec2(fullSize) * 2.0 - 1.0;
	vec4 world = u_Trace.InverseViewProjection * vec4(ndc, texelFetch(u_SceneDepth, fullPixel, 0).r, 1.0);
	return world.xyz / world.w;
}

layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	ivec2 size = imageSize(o_Reflection);
	if (any(greaterThanEqual(pixel, size)))
	{
		return;
	}
	// A pixel of the pass stands for the first of the full-size pixels it covers
	ivec2 fullSize = textureSize(u_NormalRoughness, 0);
	int scale = int(u_Trace.Params.y);
	ivec2 fullPixel = min(pixel * scale, fullSize - 1);
	float depth = LinearDepth(texelFetch(u_SceneDepth, fullPixel, 0).r);
	imageStore(o_Depth, pixel, vec4(depth));

	vec4 normalRoughness = texelFetch(u_NormalRoughness, fullPixel, 0);
	float roughness = normalRoughness.w;
	float maxRoughness = u_Trace.Params.x;
	if (dot(normalRoughness.xyz, normalRoughness.xyz) < 0.01 || roughness >= maxRoughness)
	{
		imageStore(o_Reflection, pixel, vec4(0.0)); // the sky, or too rough: no reflection from here
		return;
	}
	float weight = 1.0 - smoothstep(FadeStart * maxRoughness, maxRoughness, roughness);

	vec3 position = PixelPosition(fullPixel, fullSize);
	vec3 V = normalize(u_Trace.CameraPosition.xyz - position);
	vec3 N = normalize(normalRoughness.xyz);
	if (dot(N, V) < 0.0)
	{
		N = -N; // the back of a two-sided mesh
	}

	// The surface's own normal, from the positions around the pixel (the G-buffer's is the shading normal, bent by the
	// normal map). On each axis the neighbor closer to the pixel is taken: the other may belong to another surface.
	vec3 left = position - PixelPosition(fullPixel - ivec2(scale, 0), fullSize);
	vec3 right = PixelPosition(fullPixel + ivec2(scale, 0), fullSize) - position;
	vec3 up = position - PixelPosition(fullPixel - ivec2(0, scale), fullSize);
	vec3 down = PixelPosition(fullPixel + ivec2(0, scale), fullSize) - position;
	vec3 geometryNormal = cross(dot(left, left) < dot(right, right) ? left : right, dot(up, up) < dot(down, down) ? up : down);
	geometryNormal = dot(geometryNormal, geometryNormal) > 0.0 ? normalize(geometryNormal) : N;
	if (dot(geometryNormal, V) < 0.0)
	{
		geometryNormal = -geometryNormal;
	}

	// The reflection's direction: V mirrored at a facet of the rough surface
	uint random = Hash(uint(pixel.x) + Hash(uint(pixel.y) + Hash(uint(u_Trace.CameraPosition.w))));
	vec3 direction = ReflectionDirection(V, N, geometryNormal, roughness, random);

	// The ray starts a little off the surface: the position comes from the depth buffer, which gets coarser with the distance
	vec3 origin = position + geometryNormal * (0.001 + 0.0005 * depth + 0.00002 * depth * depth);
	vec3 radiance = vec3(0.0);
	vec3 throughput = vec3(1.0); // how much of what the ray finds next arrives (less after each mirror)
	float spread = roughness;    // how rough the surface was that the ray left
	float travelled = length(position - u_Trace.CameraPosition.xyz);
	float softness = 0.0;        // how wide the rays have spread so far
	int rays = int(u_Trace.Depth.w);
	for (int i = 0; i < rays; i++)
	{
		RayHit hit = i == 0 ? TraceRayFromMainView(origin, direction, 0.0, MissDistance, RayMaskOpaque) :
			TraceRay(origin, direction, 0.0, MissDistance, RayMaskOpaque);
		if (!hit.Hit)
		{
			// The sky, blurred by the roughness as the mesh shaders read it (IndirectSpecular in Include/PBRCommon.glslh)
			float levels = float(textureQueryLevels(u_EnvRadianceTex));
			radiance += throughput * textureLod(u_EnvRadianceTex, RotateVectorAboutY(u_EnvMapRotation, direction), spread * levels).rgb;
			break;
		}
		// The maps at the level that fits how wide the reflection is where it hits: a pixel's width at that distance,
		// and the spread of the rough surface's rays
		RaySurface raySurface = GetRaySurface(hit);
		travelled += hit.T;
		softness += hit.T * spread * spread;
		RayMaterial material = GetRayMaterial(raySurface, travelled * u_Trace.Params.w * float(scale) + softness);
		vec3 hitNormal = dot(material.Normal, direction) > 0.0 ? -material.Normal : material.Normal;

		SurfacePoint surface;
		surface.Position = raySurface.Position;
		surface.Normal = hitNormal;
		surface.ToViewer = -direction;
		surface.Albedo = material.Albedo;
		surface.Metalness = material.Metalness;
		surface.Emissive = material.Emissive;
		radiance += throughput * ShadeSurfaceDiffuse(surface, true);

		vec3 F0 = mix(vec3(0.04), material.Albedo, material.Metalness);
		vec3 kept = throughput * F0;
		if (i + 1 == rays || material.Roughness >= maxRoughness || max(kept.r, max(kept.g, kept.b)) < MinFollowed)
		{
			// Its own reflection, as blurry as the probes are: the light arriving from the side it mirrors
			radiance += kept * IndirectDiffuse(raySurface.Position, reflect(direction, hitNormal), -direction);
			break;
		}
		// A mirror: on with the ray, from its surface
		throughput *= F0 + (1.0 - F0) * pow(clamp(1.0 - dot(-direction, hitNormal), 0.0, 1.0), 5.0);
		vec3 side = dot(raySurface.GeometricNormal, direction) > 0.0 ? -raySurface.GeometricNormal : raySurface.GeometricNormal;
		direction = ReflectionDirection(-direction, hitNormal, side, material.Roughness, random);
		origin = raySurface.Position + side * (0.001 + 0.0005 * travelled);
		spread = material.Roughness;
	}
	imageStore(o_Reflection, pixel, vec4(min(radiance, vec3(ReflectionMaxRadiance)), weight));
}
