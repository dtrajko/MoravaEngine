// Viewport composite (Vulkan): the linear HDR scene plus bloom, then exposure, ACES tonemapping (optionally hue-preserving)
// and gamma. Same as SceneComposite.glsl (still used by SceneHazelVulkan), with the bloom inputs added.
// Drawn through the RHI (docs/rendering/RHI_Plan.html, R2.1): its textures are read with the samplers of its own binding
// set (Include/Samplers.glslh), and its uniforms are the RHI's draw constants.
// The editor overlays (wireframe, bounding boxes) and the selection outline are added after tonemapping, so they keep
// their exact colors: exposure, tonemapping and bloom don't apply to them.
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
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

layout(location = 0) out vec4 o_Color;

struct OutputBlock
{
	vec2 TexCoord;
};

layout (location = 0) in OutputBlock Input;

layout (binding = 0) uniform texture2D u_Texture;           // linear HDR scene
layout (binding = 1) uniform texture2D u_BloomTexture;      // bloom (already exposed, see BloomPass.glsl)
layout (binding = 2) uniform texture2D u_BloomDirtTexture;  // lens dirt, lit by the bloom
layout (binding = 3) uniform texture2D u_OverlayTexture;    // wireframe, bounding boxes, debug drawings (display colors premultiplied by the coverage, alpha = coverage)
layout (binding = 4) uniform texture2D u_SelectionMask;     // silhouette of the selected mesh/submesh: r = 1 all of it, g = 1 its part that isn't hidden
// The G-buffer (see GBuffer), for the debug views
layout (binding = 5) uniform texture2D u_GBufferNormalRoughness; // xyz = world-space normal (0: no surface, the sky), w = roughness
layout (binding = 6) uniform texture2D u_GBufferMotion;          // screen-space motion in UV units
layout (binding = 7) uniform texture2D u_GBufferDepth;           // the scene's depth
// The ray-traced debug views (see RayTracing, RayTracingView.glsl): display colors
layout (binding = 8) uniform texture2D u_RayTracedView;
// The path tracer's image (see PathTracer, PathTrace.glsl): linear HDR, as the scene
layout (binding = 9) uniform texture2D u_PathTracedImage;
// The reflection image (see Reflections): rgb = the light each surface reflects, linear HDR; a = how much of it is used
layout (binding = 10) uniform texture2D u_ReflectionImage;
// The samplers (the shared ones): the images of the viewport's size filtered and clamped, the lens dirt repeated, the
// G-buffer and the ray-traced images texel by texel
#include "Include/SceneDepth.glslh"
#include "Include/Samplers.glslh"

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Uniforms
{
	float Exposure;
	float BloomIntensity;     // 0 when bloom is disabled
	float BloomDirtIntensity;
	float OutlineWidth;       // pixels; 0 = no outline
	vec4 OutlineColor;
	float HuePreservation;    // 0: ACES per channel (bright colors turn white), 1: hue-preserving ACES (see Tonemap)
	float RawScene;           // 1: the scene as it is, without exposure, bloom and tonemapping (Shadows Only view)
	float DebugView;          // a G-buffer view instead of the scene: 1 normals, 2 roughness, 3 linear depth, 4 motion;
	                          // 5 the ray-traced view's image (0: off); 6: the path tracer's image in the scene's place;
	                          // 7: the reflection image, likewise
	vec4 DebugParams;         // xy = the projection matrix's [2][2] and [3][2] (depth -> distance), z = the distance shown as
	                          // white (linear depth), w = the motion shown at full color, in pixels
} u_Uniforms;

#include "Include/Tonemap.glslh"

// How much of its strength the outline keeps around a part of the selection that is hidden (behind a model, under the water)
const float HiddenOutlineStrength = 0.3;

// The selection's outline on this pixel (0: none, 1: full): the pixels just outside its silhouette, within OutlineWidth
// pixels of it. Around the part that can be seen at full strength (also where the rest of the selection goes on hidden:
// along a waterline, an edge of what stands in front of it); around a hidden part faintly, so a hidden model can still be
// found, but doesn't look as if it were in front of what hides it.
float SelectionOutline()
{
	int radius = int(ceil(u_Uniforms.OutlineWidth));
	if (radius <= 0)
	{
		return 0.0;
	}

	ivec2 size = textureSize(u_SelectionMask, 0);
	ivec2 pixel = ivec2(Input.TexCoord * vec2(size));
	vec2 here = texelFetch(u_SelectionMask, clamp(pixel, ivec2(0), size - 1), 0).rg;
	if (here.g > 0.5)
	{
		return 0.0; // inside: the selected mesh stays visible
	}
	bool insideHidden = here.r > 0.5;

	float visible = 0.0;
	float hidden = 0.0;
	for (int y = -radius; y <= radius; y++)
	{
		for (int x = -radius; x <= radius; x++)
		{
			ivec2 neighbor = clamp(pixel + ivec2(x, y), ivec2(0), size - 1);
			vec2 mask = texelFetch(u_SelectionMask, neighbor, 0).rg;
			if (mask.r > 0.5)
			{
				// Round outline with a soft (anti-aliased) edge
				float coverage = clamp(u_Uniforms.OutlineWidth + 0.5 - length(vec2(x, y)), 0.0, 1.0);
				if (mask.g > 0.5)
				{
					visible = max(visible, coverage);
				}
				else if (!insideHidden)
				{
					hidden = max(hidden, coverage);
				}
			}
		}
	}
	return max(visible, hidden * HiddenOutlineStrength);
}

// The G-buffer as a display color (shown as it is: no exposure, tonemapping or gamma, so the values can be read off the
// screen). Where there is no surface (the sky): black, white in the depth view.
vec3 GBufferView(int view)
{
	if (view == 5)
	{
		return texture(sampler2D(u_RayTracedView, s_NearestClamp), Input.TexCoord).rgb;
	}
	vec4 normalRoughness = texture(sampler2D(u_GBufferNormalRoughness, s_NearestClamp), Input.TexCoord);
	bool surface = dot(normalRoughness.xyz, normalRoughness.xyz) > 0.0;
	if (view == 1)
	{
		// The world-space normal: x red, y green, z blue, from -1..1 to 0..1 (straight up is light green)
		return surface ? normalize(normalRoughness.xyz) * 0.5 + 0.5 : vec3(0.0);
	}
	if (view == 2)
	{
		return surface ? vec3(normalRoughness.w) : vec3(0.0);
	}
	if (view == 3)
	{
		// The distance along the camera's view direction, from the depth and the projection's two depth terms
		float depth = DEPTH_AT(u_GBufferDepth, Input.TexCoord);
		float distance = u_Uniforms.DebugParams.y / (depth + u_Uniforms.DebugParams.x);
		return depth < 1.0 ? vec3(clamp(distance / max(u_Uniforms.DebugParams.z, 0.001), 0.0, 1.0)) : vec3(1.0);
	}
	// Motion since the previous frame, in pixels: mid gray = none, more red = to the right, more green = down
	vec2 pixels = texture(sampler2D(u_GBufferMotion, s_NearestClamp), Input.TexCoord).rg * vec2(textureSize(u_GBufferMotion, 0));
	return vec3(clamp(0.5 + pixels * 0.5 / max(u_Uniforms.DebugParams.w, 0.001), 0.0, 1.0), 0.5);
}

void main()
{
	const float gamma = 2.2;

	// The path tracer's image takes the scene's place: the same exposure, tonemapping and gamma, so the two can be
	// compared. Without the bloom: that was made from the rasterized scene.
	// The reflection image by itself, the same way: the light as it arrives at each surface (before the surface's own color
	// and Fresnel), black where none was found and the environment's reflection is used.
	bool otherImage = u_Uniforms.DebugView > 5.5;
	vec3 color = texture(sampler2D(u_Texture, s_LinearClamp), Input.TexCoord).rgb;
	if (u_Uniforms.DebugView > 6.5)
	{
		vec4 reflection = texture(sampler2D(u_ReflectionImage, s_NearestClamp), Input.TexCoord);
		color = reflection.rgb * reflection.a;
	}
	else if (otherImage)
	{
		color = texture(sampler2D(u_PathTracedImage, s_NearestClamp), Input.TexCoord).rgb;
	}
	color *= u_Uniforms.Exposure;

	vec3 bloom = texture(sampler2D(u_BloomTexture, s_LinearClamp), Input.TexCoord).rgb;
	vec3 dirt = texture(sampler2D(u_BloomDirtTexture, s_LinearRepeat), Input.TexCoord).rgb;
	if (!otherImage)
	{
		color += bloom * u_Uniforms.BloomIntensity;
		color += bloom * dirt * u_Uniforms.BloomDirtIntensity;
	}

	vec3 mappedColor = Tonemap(color, u_Uniforms.HuePreservation);
	if (u_Uniforms.RawScene > 0.5 && !otherImage)
	{
		mappedColor = clamp(texture(sampler2D(u_Texture, s_LinearClamp), Input.TexCoord).rgb, 0.0, 1.0);
	}

	vec3 displayColor = pow(mappedColor, vec3(1.0 / gamma));
	if (u_Uniforms.DebugView > 0.5 && !otherImage)
	{
		displayColor = GBufferView(int(u_Uniforms.DebugView + 0.5));
	}

	vec4 overlay = texture(sampler2D(u_OverlayTexture, s_LinearClamp), Input.TexCoord);
	// Premultiplied: the overlay's pipelines blend into a cleared image (Renderer's RecordEditorOverlayPasses,
	// DebugDraw), so its color is already times its coverage
	displayColor = displayColor * (1.0 - overlay.a) + overlay.rgb;
	displayColor = mix(displayColor, u_Uniforms.OutlineColor.rgb, SelectionOutline() * u_Uniforms.OutlineColor.a);

	o_Color = vec4(displayColor, 1.0);
}
