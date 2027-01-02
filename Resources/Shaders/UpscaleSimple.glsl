// The render scale's upscaling for a weak GPU (Upscaler, RenderSettings::SimpleUpscaling): the finished picture, drawn smaller than
// the view, made as large as the view in one pass of five lookups, in place of UpscaleSpatial.glsl (12 lookups and the
// direction of the edges) and UpscaleSharpen.glsl. Each pixel is the small picture's, filtered, moved away from the average of
// its surroundings: that gives back some of the sharpness the filter takes. An edge keeps its stairs a little more than there.
#type vertex
#version 450 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoord;

layout (location = 0) out vec2 v_TexCoord;

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Target
{
	vec2 Turn; // the cosine and sine of the target's turn, clockwise (1, 0: none): a phone's window is drawn turned as its screen is
} u_Target;

void main()
{
	v_TexCoord = a_Position.xy * 0.5 + 0.5;
	gl_Position = vec4(u_Target.Turn.x * a_Position.x + u_Target.Turn.y * a_Position.y, u_Target.Turn.x * a_Position.y - u_Target.Turn.y * a_Position.x, 0.0, 1.0);
}

#type fragment
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

// (mediump: 16 bits are enough for a color, and a phone's GPU does two such at once; others take it for 32)
layout(location = 0) out mediump vec4 o_Color;

layout (location = 0) in vec2 v_TexCoord;

#include "Include/Samplers.glslh" // the samplers its textures are read with
layout (binding = 0) uniform texture2D u_ColorTexture; // the small picture: gamma encoded

const float Sharpness = 0.5;

mediump vec3 Fetch(vec2 uv)
{
	return textureLod(sampler2D(u_ColorTexture, s_LinearClamp), uv, 0.0).rgb;
}

void main()
{
	vec2 texel = 0.75 / vec2(textureSize(u_ColorTexture, 0));
	mediump vec3 center = Fetch(v_TexCoord);
	mediump vec3 a = Fetch(v_TexCoord + vec2(-texel.x, -texel.y)), b = Fetch(v_TexCoord + vec2(texel.x, -texel.y));
	mediump vec3 c = Fetch(v_TexCoord + vec2(-texel.x, texel.y)), d = Fetch(v_TexCoord + vec2(texel.x, texel.y));
	mediump vec3 sharp = center + (center - (a + b + c + d) * 0.25) * Sharpness;
	// Between the surroundings' darkest and brightest: no halos
	mediump vec3 lowest = min(center, min(min(a, b), min(c, d))), highest = max(center, max(max(a, b), max(c, d)));
	o_Color = vec4(clamp(sharp, lowest, highest), 1.0);
}
