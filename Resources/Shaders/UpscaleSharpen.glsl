// The render scale's last pass without TAA (Upscaler; docs/rendering/RHI_Plan.html, G2.1): the enlarged picture made sharper,
// each pixel by as much as its four neighbors allow without a value going past black or white, so it needs no clamp and
// makes no halos.
//
// After AMD FidelityFX Super Resolution 1.0 (its RCAS pass, written again for this engine):
//
// Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
// files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
// modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
// ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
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

layout (binding = 0) uniform texture2D u_ColorTexture; // UpscaleSpatial.glsl's result, as large as the view

const float Strength = 0.87;       // 1: the most
const float StrongestLobe = 0.1875; // of a neighbor's weight: past it the picture breaks into noise

vec3 Fetch(ivec2 pixel)
{
	return texelFetch(u_ColorTexture, clamp(pixel, ivec2(0), textureSize(u_ColorTexture, 0) - 1), 0).rgb;
}

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec3 up = Fetch(pixel + ivec2(0, -1)), left = Fetch(pixel + ivec2(-1, 0)), center = Fetch(pixel);
	vec3 right = Fetch(pixel + ivec2(1, 0)), down = Fetch(pixel + ivec2(0, 1));
	vec3 lowest = min(min(up, down), min(left, right));
	vec3 highest = max(max(up, down), max(left, right));
	// The (negative) weight of the neighbors at which the result would reach black, or white
	vec3 toBlack = lowest / max(4.0 * highest, vec3(1e-4));
	vec3 toWhite = (1.0 - highest) / min(4.0 * lowest - 4.0, vec3(-1e-4));
	vec3 lobes = max(-toBlack, toWhite);
	float lobe = clamp(max(lobes.r, max(lobes.g, lobes.b)), -StrongestLobe, 0.0) * Strength;
	o_Color = vec4(clamp((center + (up + left + right + down) * lobe) / (4.0 * lobe + 1.0), 0.0, 1.0), 1.0);
}
