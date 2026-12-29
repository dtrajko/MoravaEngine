// The render scale's upscaling without TAA (Upscaler; docs/rendering/RHI_Plan.html, G2.1): the finished picture, drawn smaller
// than the view and already smoothed (SMAA, FXAA), made as large as the view. Each pixel looks at the 12 pixels around its
// place in the small picture, finds which way an edge runs there, and averages them with a filter stretched along that
// edge: the edge stays sharp and gets no stairs, where a plain (bilinear) enlargement would be soft everywhere.
// On the gamma encoded picture: the eye judges the steps between its values evenly. UpscaleSharpen.glsl comes after it.
//
// After AMD FidelityFX Super Resolution 1.0 (its EASU pass, written again for this engine):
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

layout (binding = 0) uniform texture2D u_ColorTexture; // the small picture

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Uniforms
{
	vec4 Scale; // xy: the small picture's size / the view's
} u_Uniforms;

vec3 Fetch(ivec2 pixel)
{
	return texelFetch(u_ColorTexture, clamp(pixel, ivec2(0), textureSize(u_ColorTexture, 0) - 1), 0).rgb;
}

float Luma(vec3 c)
{
	return c.g + 0.5 * (c.r + c.b);
}

// What one of the four middle pixels (c) and its neighbors say of the edge there, by the pixel's bilinear weight: which way
// the brightness changes, and how much of an edge it is (1: a step in one direction, 0: a thin line or nothing)
void AddEdge(inout vec2 direction, inout float amount, float weight, float up, float left, float c, float right, float down)
{
	vec2 change = vec2(right - left, down - up);
	vec2 largest = vec2(max(abs(right - c), abs(c - left)), max(abs(down - c), abs(c - up)));
	vec2 share = clamp(abs(change) / max(largest, vec2(1e-5)), 0.0, 1.0);
	direction += change * weight;
	amount += dot(share * share, vec2(weight));
}

// One of the 12 pixels into the sum: an approximation of the Lanczos window, turned along the edge and stretched
void AddTap(inout vec3 sum, inout float weights, vec2 offset, vec2 direction, vec2 stretch, float lobe, float reach, vec3 color)
{
	vec2 v = vec2(dot(offset, direction), dot(offset, vec2(-direction.y, direction.x))) * stretch;
	float d2 = min(dot(v, v), reach);
	float base = 0.4 * d2 - 1.0;
	float window = lobe * d2 - 1.0;
	float w = (1.5625 * base * base - 0.5625) * window * window;
	sum += color * w;
	weights += w;
}

void main()
{
	vec2 position = gl_FragCoord.xy * u_Uniforms.Scale.xy - 0.5;
	vec2 corner = floor(position);
	vec2 p = position - corner;
	ivec2 at = ivec2(corner);

	//      b c
	//    e f g h      the pixel lies between f, g, j and k
	//    i j k l
	//      n o
	vec3 b = Fetch(at + ivec2(0, -1)), c = Fetch(at + ivec2(1, -1));
	vec3 e = Fetch(at + ivec2(-1, 0)), f = Fetch(at), g = Fetch(at + ivec2(1, 0)), h = Fetch(at + ivec2(2, 0));
	vec3 i = Fetch(at + ivec2(-1, 1)), j = Fetch(at + ivec2(0, 1)), k = Fetch(at + ivec2(1, 1)), l = Fetch(at + ivec2(2, 1));
	vec3 n = Fetch(at + ivec2(0, 2)), o = Fetch(at + ivec2(1, 2));
	float bL = Luma(b), cL = Luma(c), eL = Luma(e), fL = Luma(f), gL = Luma(g), hL = Luma(h);
	float iL = Luma(i), jL = Luma(j), kL = Luma(k), lL = Luma(l), nL = Luma(n), oL = Luma(o);

	vec2 direction = vec2(0.0);
	float amount = 0.0;
	AddEdge(direction, amount, (1.0 - p.x) * (1.0 - p.y), bL, eL, fL, gL, jL);
	AddEdge(direction, amount, p.x * (1.0 - p.y), cL, fL, gL, hL, kL);
	AddEdge(direction, amount, (1.0 - p.x) * p.y, fL, iL, jL, kL, nL);
	AddEdge(direction, amount, p.x * p.y, gL, jL, kL, lL, oL);

	float length2 = dot(direction, direction);
	direction = length2 < 1.0 / 32768.0 ? vec2(1.0, 0.0) : direction / sqrt(length2);
	amount *= 0.5;
	amount *= amount;
	// Longer along the edge (by up to a diagonal's length), narrower across it; the window's lobe with it
	float diagonal = 1.0 / max(abs(direction.x), abs(direction.y));
	vec2 stretch = vec2(1.0 + (diagonal - 1.0) * amount, 1.0 - 0.5 * amount);
	float lobe = 0.5 - 0.29 * amount;
	float reach = 1.0 / lobe;

	vec3 sum = vec3(0.0);
	float weights = 0.0;
	AddTap(sum, weights, vec2(0.0, -1.0) - p, direction, stretch, lobe, reach, b);
	AddTap(sum, weights, vec2(1.0, -1.0) - p, direction, stretch, lobe, reach, c);
	AddTap(sum, weights, vec2(-1.0, 0.0) - p, direction, stretch, lobe, reach, e);
	AddTap(sum, weights, vec2(0.0, 0.0) - p, direction, stretch, lobe, reach, f);
	AddTap(sum, weights, vec2(1.0, 0.0) - p, direction, stretch, lobe, reach, g);
	AddTap(sum, weights, vec2(2.0, 0.0) - p, direction, stretch, lobe, reach, h);
	AddTap(sum, weights, vec2(-1.0, 1.0) - p, direction, stretch, lobe, reach, i);
	AddTap(sum, weights, vec2(0.0, 1.0) - p, direction, stretch, lobe, reach, j);
	AddTap(sum, weights, vec2(1.0, 1.0) - p, direction, stretch, lobe, reach, k);
	AddTap(sum, weights, vec2(2.0, 1.0) - p, direction, stretch, lobe, reach, l);
	AddTap(sum, weights, vec2(0.0, 2.0) - p, direction, stretch, lobe, reach, n);
	AddTap(sum, weights, vec2(1.0, 2.0) - p, direction, stretch, lobe, reach, o);

	// Inside the range of the four pixels around it: no bright or dark halos along the edges
	vec3 lowest = min(min(f, g), min(j, k));
	vec3 highest = max(max(f, g), max(j, k));
	o_Color = vec4(clamp(sum / weights, lowest, highest), 1.0);
}
