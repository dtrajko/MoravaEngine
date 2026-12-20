// Render texture composite (Vulkan, SceneEnvMapVulkan, 7.5 of docs/engine/Game_Engine_Runtime_Guide.html): a texture
// camera's linear HDR view, exposed, tonemapped and gamma corrected as the viewport composite does it (ViewportComposite.glsl),
// for a render texture of the Color format (a monitor, a minimap). No bloom, overlays or debug views: what a screen in the
// game shows. An HDR render texture gets the view's linear light as it is (Passthrough), in its 32-bit floats.
#type vertex
#version 450 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoord;

struct OutputBlock
{
	vec2 TexCoord;
};

layout (location = 0) out OutputBlock Output;

void main()
{
	Output.TexCoord = a_TexCoord;
	gl_Position = vec4(a_Position.xy, 0.0, 1.0);
}

#type fragment
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch of a texture without a sampler

layout(location = 0) out vec4 o_Color;

struct OutputBlock
{
	vec2 TexCoord;
};

layout (location = 0) in OutputBlock Input;

#include "Include/Samplers.glslh" // the samplers its textures are read with
layout (binding = 0) uniform texture2D u_Texture; // the texture camera's view: linear HDR

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Uniforms
{
	float Exposure;
	float HuePreservation; // 0: ACES per channel, 1: hue-preserving (see Tonemap)
	float Passthrough;     // 1: the view's texel as it is (an HDR texture), the same size: nothing filtered
} u_Uniforms;

#include "Include/Tonemap.glslh"

void main()
{
	if (u_Uniforms.Passthrough > 0.5)
	{
		o_Color = texelFetch(u_Texture, ivec2(gl_FragCoord.xy), 0);
		return;
	}
	const float gamma = 2.2;
	vec3 color = texture(sampler2D(u_Texture, s_LinearClamp), Input.TexCoord).rgb * u_Uniforms.Exposure;
	o_Color = vec4(pow(Tonemap(color, u_Uniforms.HuePreservation), vec3(1.0 / gamma)), 1.0);
}
