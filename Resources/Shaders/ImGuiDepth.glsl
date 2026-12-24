#type vertex
#version 450 core
// ImGui.glsl for depth textures (the shadow maps in the editor's panels), as gray. WebGPU filters a depth texture only through a
// comparison: the nearest texel is loaded

layout(location = 0) in vec2 a_Position;
layout(location = 1) in vec2 a_TexCoord;
layout(location = 2) in vec4 a_Color;

layout(location = 0) out vec2 v_TexCoord;
layout(location = 1) out vec4 v_Color;

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Constants
{
	vec2 Scale;
	vec2 Translate;
	int Channels;
} u_Constants;

void main()
{
	v_TexCoord = a_TexCoord;
	v_Color = a_Color;
	gl_Position = vec4(a_Position * u_Constants.Scale + u_Constants.Translate, 0.0, 1.0);
}

#type fragment
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

layout(location = 0) in vec2 v_TexCoord;
layout(location = 1) in vec4 v_Color;

layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_Image;

void main()
{
	ivec2 size = textureSize(u_Image, 0);
	float depth = texelFetch(u_Image, clamp(ivec2(v_TexCoord * vec2(size)), ivec2(0), size - 1), 0).r;
	o_Color = v_Color * vec4(vec3(depth), 1.0);
}
