#type vertex
#version 450 core
// Dear ImGui's triangles, drawn through the RHI (src/Editor/RHIImGuiRenderer): the editor's windows on WebGPU. ImGuiDepth.glsl
// is the same for depth textures

layout(location = 0) in vec2 a_Position; // in ImGui's display coordinates
layout(location = 1) in vec2 a_TexCoord;
layout(location = 2) in vec4 a_Color;

layout(location = 0) out vec2 v_TexCoord;
layout(location = 1) out vec4 v_Color;

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Constants
{
	vec2 Scale;     // display coordinates to clip space
	vec2 Translate;
	int Channels;   // RHI::ImGuiImageChannels: 0 as they are, 1 without the alpha, 2 the first one as gray
} u_Constants;

void main()
{
	v_TexCoord = a_TexCoord;
	v_Color = a_Color;
	gl_Position = vec4(a_Position * u_Constants.Scale + u_Constants.Translate, 0.0, 1.0);
}

#type fragment
#version 450 core

layout(location = 0) in vec2 v_TexCoord;
layout(location = 1) in vec4 v_Color;

layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_Image;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Constants
{
	vec2 Scale;
	vec2 Translate;
	int Channels;
} u_Constants;

void main()
{
	vec4 image = texture(sampler2D(u_Image, u_Sampler), v_TexCoord);
	if (u_Constants.Channels == 1)
	{
		image.a = 1.0;
	}
	else if (u_Constants.Channels == 2)
	{
		image = vec4(image.rrr, 1.0);
	}
	o_Color = v_Color * image;
}
