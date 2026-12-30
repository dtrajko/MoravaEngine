// How fast this GPU is, for the choice among several and for the quality level (src/Renderer/GpuSpeedTest.h). The work is a
// picture's usual one: textures read from memory and a surface lit with them, for every pixel, as many times over as asked.
// What it computes doesn't matter; it is written, so that no compiler leaves it out.
// A change here makes other numbers: raise FileVersion in src/RHI/GpuSpeed.cpp, and measure the reference in GpuSpeedTest.cpp again.
#type compute
#version 450 core

#include "Include/Samplers.glslh" // s_LinearRepeat

layout (set = 0, binding = 0) uniform texture2D u_Map; // with mips
layout (set = 0, binding = 1, rgba16f) restrict writeonly uniform image2D o_Result;

// Must match GpuSpeedTest's Push
#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS GpuSpeedTestPush
{
	ivec4 Counts; // x = rounds for each pixel, y = the batch's number
} u_Test;

const float PI = 3.14159265;

// Diffuse and specular light of one lamp (GGX), as Include/PBRCommon.glslh's
vec3 Light(vec3 albedo, vec3 normal, vec3 view, vec3 toLight, float roughness)
{
	vec3 halfway = normalize(view + toLight);
	float nDotL = max(dot(normal, toLight), 0.0);
	float nDotV = max(dot(normal, view), 0.001);
	float nDotH = max(dot(normal, halfway), 0.0);
	float alpha = roughness * roughness;
	float alpha2 = alpha * alpha;
	float denominator = nDotH * nDotH * (alpha2 - 1.0) + 1.0;
	float distribution = alpha2 / max(PI * denominator * denominator, 0.0001);
	float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
	float geometry = nDotL / (nDotL * (1.0 - k) + k) * nDotV / (nDotV * (1.0 - k) + k);
	float fresnel = 0.04 + 0.96 * pow(clamp(1.0 - max(dot(halfway, view), 0.0), 0.0, 1.0), 5.0);
	float specular = distribution * geometry * fresnel / max(4.0 * nDotL * nDotV, 0.001);
	return (albedo / PI + specular) * nDotL;
}

layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	vec2 uv = (vec2(pixel) + 0.5) / vec2(imageSize(o_Result));
	vec3 view = normalize(vec3(uv - 0.5, 1.0));
	vec3 sum = vec3(0.0);
	float number = float(u_Test.Counts.y % 64);
	for (int i = 0; i < u_Test.Counts.x; i++)
	{
		// Another part of the map each time, so it comes from the memory and not only from the GPU's caches
		vec2 place = uv * 2.0 + vec2(fract(float(i) * 0.618034 + number * 0.137), fract(float(i) * 0.754878 + number * 0.291));
		vec4 albedo = textureLod(sampler2D(u_Map, s_LinearRepeat), place, 0.0);
		vec3 bumps = textureLod(sampler2D(u_Map, s_LinearRepeat), place.yx + 0.37, 0.0).xyz * 2.0 - 1.0;
		vec4 second = textureLod(sampler2D(u_Map, s_LinearRepeat), place * 0.5 + bumps.xy * 0.01, 1.3);
		vec3 normal = normalize(vec3(bumps.xy * 0.4 + sum.xy * 0.0001, 1.0));
		float roughness = clamp(second.w, 0.1, 1.0);
		for (int lamp = 0; lamp < 4; lamp++)
		{
			float angle = float(lamp) * 1.5708 + albedo.x + float(i);
			sum += Light(albedo.rgb, normal, view, normalize(vec3(cos(angle), sin(angle), 0.8)), roughness) * second.rgb;
		}
	}
	imageStore(o_Result, pixel, vec4(sum / float(max(u_Test.Counts.x, 1)), 1.0));
}
