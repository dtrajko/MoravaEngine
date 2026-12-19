// Basic Texture Shader

#type vertex
#version 450 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec4 a_Color;
layout(location = 2) in vec2 a_TexCoord;
layout(location = 3) in float a_TexIndex;

layout (std140, binding = 0) uniform Camera
{
	mat4 u_ViewProjection;
};

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Transform
{
	mat4 Transform;
} u_Renderer;

struct VertexOutput
{
	vec4 Color;
	vec2 TexCoord;
};

layout (location = 0) out VertexOutput Output;
layout (location = 5) out flat float TexIndex;

void main()
{
	Output.Color = a_Color;
	Output.TexCoord = a_TexCoord;
	TexIndex = a_TexIndex;
	gl_Position = u_ViewProjection * u_Renderer.Transform * vec4(a_Position, 1.0);
}

#type fragment
#version 450 core

layout(location = 0) out vec4 color;

struct VertexOutput
{
	vec4 Color;
	vec2 TexCoord;
};

layout (location = 0) in VertexOutput Input;
layout (location = 5) in flat float TexIndex;

// 32 font atlases without samplers of their own, read with one shared sampler (as u_Textures in Renderer2D.glsl)
layout (binding = 1) uniform texture2D u_FontAtlases[32];
layout (binding = 2) uniform sampler s_LinearRepeat;

float median(float r, float g, float b)
{
    return max(min(r, g), min(max(r, g), b));
}

/* For 2D
float ScreenPxRange()
{
	float pixRange = 2.0f;
	float geoSize = 72.0f;
	return geoSize / 32.0f * pixRange;
}
*/

float ScreenPxRange()
{
	float pxRange = 2.0f;
    vec2 unitRange = vec2(pxRange)/vec2(textureSize(sampler2D(u_FontAtlases[int(TexIndex)], s_LinearRepeat), 0));
    vec2 screenTexSize = vec2(1.0)/fwidth(Input.TexCoord);
    return max(0.5*dot(unitRange, screenTexSize), 1.0);
}

void main()
{
	vec4 bgColor = vec4(Input.Color.rgb, 0.0); // TODO(Yan): outlines
	vec4 fgColor = Input.Color;

	// NOTE(Yan): MSDF texture has no mips (only LOD 0), but in the future it might
	//            be nice to do some sort of fading/smoothing when camera is far
	vec3 msd = texture(sampler2D(u_FontAtlases[int(TexIndex)], s_LinearRepeat), Input.TexCoord).rgb;
    float sd = median(msd.r, msd.g, msd.b);
    float screenPxDistance = ScreenPxRange() * (sd - 0.5f);
    float opacity = clamp(screenPxDistance + 0.5, 0.0, 1.0);
    color = mix(bgColor, fgColor, opacity);
	if (opacity == 0.0)
		discard;
}