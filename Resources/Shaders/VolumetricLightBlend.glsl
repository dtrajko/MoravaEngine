// Volumetric light, step 3 of 3 (see VolumetricLight): the half-size light at the viewport's size, added to the scene's color
// (the pipeline's blending). A pixel takes the four half-size values around it, each counted by how close it is and by how
// well its ray's length fits the pixel's own: at an object's edge the light in front of the surface behind it is left out.
#type vertex
#version 450 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoord;

void main()
{
	gl_Position = vec4(a_Position.xy, 0.0, 1.0);
}

#type fragment
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

layout(location = 0) out vec4 o_Color;

#include "Include/VolumetricLight.glslh"

layout (binding = 0) uniform texture2D u_Light;      // half size
layout (binding = 1) uniform texture2D u_SceneDepth; // the depth buffer

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	float depth = RayDepth(texelFetch(u_SceneDepth, pixel, 0).r);
	if (depth <= 0.0)
	{
		o_Color = vec4(0.0); // a view model
		return;
	}
	ivec2 last = textureSize(u_Light, 0) - 1;
	ivec2 base = pixel / 2;
	vec2 between = vec2(pixel - base * 2) * 0.5; // (a half-size pixel holds the first of its full-size pixels)
	vec3 sum = vec3(0.0);
	float weights = 0.0;
	for (int i = 0; i < 4; i++)
	{
		ivec2 offset = ivec2(i & 1, i >> 1);
		vec4 light = texelFetch(u_Light, min(base + offset, last), 0);
		vec2 near = mix(1.0 - between, between, vec2(offset));
		float weight = near.x * near.y / (0.01 + abs(light.a - depth) / depth);
		sum += light.rgb * weight;
		weights += weight;
	}
	o_Color = vec4(sum / max(weights, 1e-6), 0.0);
}
