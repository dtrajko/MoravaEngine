// The editor overlay (wireframes, bounding boxes, debug drawings) and the selection's outline over the finished picture, when
// the scene is drawn smaller than the view (the render scale; docs/rendering/RHI_Plan.html, G2.1): they are drawn at the view's
// size, so they stay sharp. At 100 % the viewport composite adds them itself (ViewportComposite.glsl: the same result).
// The output is premultiplied (the pipeline blends "over" that way).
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

layout (binding = 0) uniform texture2D u_OverlayTexture; // display colors premultiplied by the coverage, alpha = coverage
layout (binding = 1) uniform texture2D u_SelectionMask;  // silhouette of the selection: r = 1 all of it, g = 1 its part that isn't hidden

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Uniforms
{
	vec4 OutlineColor;
	float OutlineWidth; // pixels; 0 = no outline
} u_Uniforms;

#include "Include/SelectionOutline.glslh"

void main()
{
	vec4 overlay = texelFetch(u_OverlayTexture, ivec2(gl_FragCoord.xy), 0);
	float outline = SelectionOutline(gl_FragCoord.xy / vec2(textureSize(u_SelectionMask, 0)), u_Uniforms.OutlineWidth) * u_Uniforms.OutlineColor.a;
	o_Color = overlay * (1.0 - outline) + vec4(u_Uniforms.OutlineColor.rgb, 1.0) * outline;
}
