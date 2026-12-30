// Volumetric light, step 1 of 3 (see VolumetricLight): the light that dust and damp in the air send to the camera, per pixel
// of half the viewport's size. From the camera to the surface the pixel shows, in steps: at each one, how much light arrives
// there (the sun through its cascades, the point and spot lights of the light grid's cell through their shadow maps), and the
// part of it the air turns towards the camera. So a lamp's cone shows, and what stands in it leaves a dark shaft.
//
// Every pixel's steps start a little further or nearer (a fixed pattern): few steps then give fine noise instead of bands,
// and the blur (VolumetricLightBlur.glsl) removes it. The pattern doesn't change with the frames: nothing flickers.
//
// Its own shadow lookups, not Include/Shadows.glslh's: a point in the air has no surface to offset along, and one lookup a
// step is enough (the steps and the blur soften the shafts).
//
// Set 0: the per-frame set (Include/FrameSet.glslh). Set 1: the depth buffer and the image.
#type compute
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler
#extension GL_EXT_texture_shadow_lod : require // textureLod of the shadow maps: a compute shader has no level of its own

#include "Include/FrameSet.glslh"

// (Include/ShadeSurface.glslh for the lights' cones, boxes and the light grid; the shadows are looked up here)
vec3 NoSurfaceShadow(vec3 P, vec3 geometryNormal) { return vec3(1.0); }
vec3 NoSurfaceShadow(vec3 P, vec3 geometryNormal, vec3 L, float distance) { return vec3(1.0); }
#define SHADE_SURFACE_SUN_SHADOW NoSurfaceShadow
#define SHADE_SURFACE_LIGHT_SHADOW NoSurfaceShadow
#include "Include/ShadeSurface.glslh"
#include "Include/VolumetricLight.glslh"

layout (set = 1, binding = 0) uniform texture2D u_SceneDepth;
layout (set = 1, binding = 1, rgba16f) restrict writeonly uniform image2D o_Light;

// The part of the light from L that the air turns towards the camera, per steradian (Henyey and Greenstein): with an
// anisotropy above 0 most of it goes on nearly straight, so a lamp's beam is brightest when one looks towards the lamp
float Phase(float cosine)
{
	float g = u_Volumetric.Air.y;
	float d = 1.0 + g * g - 2.0 * g * cosine;
	return (1.0 - g * g) / (4.0 * 3.14159265 * d * sqrt(d));
}

// The sun at a point in the air: white lit, black in shadow, the glass's color behind tinted glass
vec3 AirSunShadow(vec3 P)
{
	if (u_ShadowsEnabled < 0.5)
	{
		return vec3(1.0);
	}
	float viewDistance = dot(P - u_CameraPosition, u_CameraForward);
	float shadowDistance = u_CascadeSplits[3];
	if (viewDistance >= shadowDistance)
	{
		return vec3(1.0);
	}
	int cascade = viewDistance < u_CascadeSplits[0] ? 0 : (viewDistance < u_CascadeSplits[1] ? 1 : (viewDistance < u_CascadeSplits[2] ? 2 : 3));
	vec4 clip = u_CascadeViewProjection[cascade] * vec4(P, 1.0);
	vec3 coord = clip.xyz / clip.w;
	if (coord.z >= 1.0)
	{
		return vec3(1.0);
	}
	vec2 uv = coord.xy * 0.5 + 0.5;
	vec3 lit = vec3(SHADOW_LOOKUP(textureLod(u_ShadowMap, vec4(uv, float(cascade), coord.z), 0.0), uv));
#ifndef RENDERER_BASIC // (the Basic level has no maps of tinted glass and no shadows of point lights: Include/FrameSet.glslh)
	if (u_GlassShadowParams.x > 0.5 && lit.x > 0.0)
	{
		float inFront = SHADOW_LOOKUP(textureLod(u_ShadowGlassDepth, vec4(uv, float(cascade), coord.z), 0.0), uv);
		lit *= mix(textureLod(u_ShadowTransmittance, vec3(uv, float(cascade)), 0.0).rgb, vec3(1.0), inFront);
	}
#endif
	float fadeStart = shadowDistance * 0.9; // (as the surfaces' shadows)
	return mix(lit, vec3(1.0), clamp((viewDistance - fadeStart) / (shadowDistance - fadeStart), 0.0, 1.0));
}

float AirSpotShadow(int slot, vec3 P)
{
	vec4 clip = u_SpotShadowViewProjection[slot] * vec4(P, 1.0);
	if (u_LocalShadowParams.z <= 0.0 || clip.w <= 0.0)
	{
		return 1.0;
	}
	vec3 coord = clip.xyz / clip.w;
	vec2 uv = coord.xy * 0.5 + 0.5;
	return coord.z >= 1.0 ? 1.0 : SHADOW_LOOKUP(textureLod(u_SpotShadowMaps, vec4(uv, float(slot), coord.z), 0.0), uv);
}

float AirPointShadow(int slot, vec3 offset)
{
#ifndef RENDERER_BASIC
	if (u_LocalShadowParams.w > 0.0)
	{
		float z = max(abs(offset.x), max(abs(offset.y), abs(offset.z)));
		return textureLod(u_PointShadowMaps, vec4(offset, float(slot)), u_PointShadowDepthParams[slot].x - u_PointShadowDepthParams[slot].y / z, 0.0);
	}
#endif
	return 1.0;
}

// The falloff of Include/ShadeSurface.glslh, but no closer than 30 cm: a ray passing a lamp's middle isn't a white dot
float AirAttenuation(float distance, float range)
{
	return DistanceAttenuation(max(distance, 0.3), max(range, 0.31));
}

// The light that arrives at a point in the air, times the part of it that goes on to the camera (direction: from the camera)
vec3 AirLight(vec3 P, vec3 direction)
{
	vec3 light = vec3(0.0);
	if (u_Sun.Intensity > 0.0 && u_Volumetric.Params.x > 0.0)
	{
		vec3 L = u_Sun.Direction;
		vec3 underWater;
		vec3 sun = u_Sun.Color * (u_Sun.Intensity * u_Volumetric.Params.x);
		if (WaterSunlightAt(P, L, underWater))
		{
			sun *= underWater;
		}
		light += sun * AirSunShadow(P) * Phase(dot(direction, L));
	}
	uint cell;
	if (u_Volumetric.Params.y <= 0.0 || !LightGridCell(P, cell))
	{
		return light;
	}
	vec3 lamps = vec3(0.0);
	uint counts = u_LightGrid[cell];
	uint pointCount = counts & 0xffffu, spotCount = counts >> 16;
	for (uint n = 0u; n < pointCount; n++)
	{
		int i = int(u_LightGrid[cell + 1u + n]);
		vec3 toLight = u_PointLights[i].Position - P;
		float distance = length(toLight);
		if (distance >= u_PointLights[i].Range || !InPointLightBounds(i, P))
		{
			continue;
		}
		float lit = u_PointLights[i].ShadowIndex >= 0.0 ? AirPointShadow(int(u_PointLights[i].ShadowIndex), -toLight) : 1.0;
		lamps += u_PointLights[i].Color * (u_PointLights[i].Intensity * AirAttenuation(distance, u_PointLights[i].Range) * lit *
			Phase(dot(direction, toLight / max(distance, Epsilon))));
	}
	for (uint n = 0u; n < spotCount; n++)
	{
		int i = int(u_LightGrid[cell + 1u + pointCount + n]);
		vec3 toLight = u_SpotLights[i].Position - P;
		float distance = length(toLight);
		vec3 L = toLight / max(distance, Epsilon);
		float cone = distance < u_SpotLights[i].Range ? SpotCone(i, dot(-L, u_SpotLights[i].Direction)) : 0.0;
		if (cone <= 0.0)
		{
			continue;
		}
		float lit = u_SpotLights[i].ShadowIndex >= 0.0 ? AirSpotShadow(int(u_SpotLights[i].ShadowIndex), P) : 1.0;
		lamps += u_SpotLights[i].Color * (u_SpotLights[i].Intensity * AirAttenuation(distance, u_SpotLights[i].Range) *
			NearFalloff(distance, u_SpotLights[i].NearDistance) * cone * lit * Phase(dot(direction, L)));
	}
	return light + lamps * u_Volumetric.Params.y;
}

layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pixel, imageSize(o_Light))))
	{
		return;
	}
	// A half-size pixel stands for the first of the four full-size pixels it covers
	ivec2 fullSize = textureSize(u_SceneDepth, 0);
	ivec2 fullPixel = min(pixel * 2, fullSize - 1);
	float depth = texelFetch(u_SceneDepth, fullPixel, 0).r;
	float rayDepth = RayDepth(depth);
	if (rayDepth <= 0.0)
	{
		imageStore(o_Light, pixel, vec4(0.0));
		return;
	}
	vec2 uv = (vec2(fullPixel) + 0.5) / vec2(fullSize);
	vec4 onRay = u_Volumetric.InverseViewProjection * vec4(uv * 2.0 - 1.0, 0.5, 1.0);
	vec3 direction = normalize(onRay.xyz / onRay.w - u_CameraPosition);
	float rayLength = rayDepth / max(dot(direction, u_CameraForward), 0.01);

	// The steps get longer with the distance: near the camera a beam covers many pixels
	int steps = max(int(u_Volumetric.Params.z), 1);
	float noise = fract(52.9829189 * fract(dot(vec2(pixel), vec2(0.06711056, 0.00583715)))); // (interleaved gradient noise)
	vec3 light = vec3(0.0);
	float clearness = 1.0; // the part of a point's light that reaches the camera through the air before it
	float start = 0.0;
	for (int i = 0; i < steps; i++)
	{
		float part = float(i + 1) / float(steps);
		float end = rayLength * part * sqrt(part);
		float stepLength = end - start;
		vec3 P = u_CameraPosition + direction * mix(start, end, noise);
		float density = u_Volumetric.Air.x * exp(-u_Volumetric.Air.z * max(P.y - u_Volumetric.Air.w, 0.0));
		float through = exp(-density * stepLength);
		light += AirLight(P, direction) * (clearness * (1.0 - through));
		clearness *= through;
		start = end;
	}
	imageStore(o_Light, pixel, vec4(min(light, vec3(1000.0)), rayDepth));
}
