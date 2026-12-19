// Skybox shader

#type vertex
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoord;

layout (std140, binding = 0) uniform Camera
{
	mat4 u_ViewProjectionMatrix;
	mat4 u_InverseViewProjection;
};

layout (location = 0) out vec3 v_Position;

void main()
{
	vec4 position = vec4(a_Position.xy, 1.0, 1.0);
	gl_Position = position;

	v_Position = (u_InverseViewProjection * position).xyz;
}

#type fragment
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

layout(location = 0) out vec4 finalColor;
// layout(location = 1) out vec4 o_Bloom;

#include "Include/Samplers.glslh" // the samplers its textures are read with
layout (binding = 1) uniform textureCube u_Texture;

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Uniforms
{
	float TextureLod;
	float Rotation; // degrees around the vertical (Y) axis, same as EnvMapRotation in the PBR shaders
	// The extracted sun (EnvMapVulkanLights.h, ExtractSun) on the skybox only (EnvironmentComponent::SunGlow): how much of
	// the photo's glow around it is shown, 1 the photo as it is (and nothing below is drawn)
	float SunGlow;
	float SunDiscRadius; // radians
	vec4 SunDirection;   // xyz: towards the sun, in the map's own space
	vec4 SunDisc;        // rgb: the disc's radiance (the level the photo's sun was dimmed to, times Sun Disc Brightness)
} u_Uniforms;

layout (location = 0) in vec3 v_Position;

const float PI = 3.14159265;
const int BlurSampleCount = 16;
const float GoldenAngle = 2.39996323; // radians

// A low mip level magnified over the screen shows its texel grid: bilinear filtering is only piecewise linear,
// so the gradient changes direction at every texel center. Averaging Gaussian-weighted samples in a small cone
// around the view direction (about 1.5 texels of the sampled mip level wide) hides that grid.
vec4 SampleBlurred(vec3 direction, float lod)
{
	// Angle covered by one texel of this mip level: a cube face spans 90 degrees
	float faceTexels = max(float(textureSize(u_Texture, 0).x) / exp2(lod), 1.0);
	float coneRadius = 1.5 * (0.5 * PI) / faceTexels;

	// Tangent frame around the view direction
	vec3 up = abs(direction.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
	vec3 tangent = normalize(cross(up, direction));
	vec3 bitangent = cross(direction, tangent);

	// Evenly spread samples (golden angle spiral) with Gaussian weights
	vec4 sum = vec4(0.0);
	float weightSum = 0.0;
	for (int i = 0; i < BlurSampleCount; i++)
	{
		float r = sqrt((float(i) + 0.5) / float(BlurSampleCount)); // 0..1, uniform over the disc
		float angle = float(i) * GoldenAngle;
		vec2 offset = r * vec2(cos(angle), sin(angle)) * coneRadius;
		float weight = exp(-2.0 * r * r);

		vec3 sampleDirection = normalize(direction + offset.x * tangent + offset.y * bitangent);
		sum += textureLod(samplerCube(u_Texture, s_LinearRepeat), sampleDirection, lod) * weight;
		weightSum += weight;
	}
	return sum / weightSum;
}

vec4 SampleSky(vec3 direction, float lod)
{
	// LOD 0 is the sharp environment: a single sample (the cone would only be a fraction of a pixel wide)
	return lod > 0.0 ? SampleBlurred(direction, lod) : textureLod(samplerCube(u_Texture, s_LinearRepeat), direction, 0.0);
}

// The photo's glow around its sun (kloppenheim_02's moon: 40x the sky's average 1 degree away, 5x at 5, 2.4x at 10)
const float GlowRadius = radians(10.0);
// Its sun clipped in the photo (a larger disc covers it all) and dimmed by ExtractSun, with the lens's colored fringe (bluer: a dark spot in the white)
const float CoreRadius = radians(1.0);
// The sky's own brightness around the sun: a blurred mip level (a texel of a 1024 face's 4th mip is 1.4 degrees), so a star
// at the sample point doesn't streak towards the sun
const float SkyLod = 4.0;

// The direction at an angle from the sun, on the great circle from the sun through the given direction
vec3 FromSun(vec3 sun, vec3 away, float angle)
{
	return sun * cos(angle) + away * sin(angle);
}

// Below Sun Glow 1: within GlowRadius of the sun, the photo's light above the sky around it is scaled down (Sun Glow at
// the sun, all of it at GlowRadius), and a clean disc replaces the photo's clipped sun. The environment lighting is built
// from the map as it was, and the sun entity's light is its own: the scene's light doesn't change.
vec3 DrawSun(vec3 direction, vec3 color, float lod)
{
	vec3 sun = u_Uniforms.SunDirection.xyz;
	float angle = 2.0 * asin(clamp(0.5 * length(direction - sun), 0.0, 1.0)); // (acos loses the small angles)
	float edge = max(fwidth(angle), 1e-5); // a pixel: a small disc still fades over one at least
	if (angle >= GlowRadius)
	{
		return color;
	}
	vec3 away = direction - sun * dot(direction, sun);
	away = length(away) > 1e-6 ? normalize(away) : normalize(cross(sun, abs(sun.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	vec3 sky = textureLod(samplerCube(u_Texture, s_LinearRepeat), FromSun(sun, away, GlowRadius), max(lod, SkyLod)).rgb;
	vec3 photo = angle < CoreRadius ? SampleSky(FromSun(sun, away, CoreRadius), lod).rgb : color;
	float glow = mix(u_Uniforms.SunGlow, 1.0, smoothstep(0.0, GlowRadius, angle));
	color = max(sky + (photo - sky) * glow, vec3(0.0));

	// No outline: the disc's light fades out into the glow, from full at a third of its radius to none at 1.6 times it
	// (the user: a hard edge looked drawn on)
	float radius = u_Uniforms.SunDiscRadius;
	float fade = 1.0 - smoothstep(0.35 * radius, 1.6 * radius + edge, angle);
	return mix(color, u_Uniforms.SunDisc.rgb, fade * fade);
}

vec3 RotateVectorAboutY(float angle, vec3 vec)
{
	angle = radians(angle);
	mat3x3 rotationMatrix = { vec3(cos(angle), 0.0, sin(angle)),
	                          vec3(0.0, 1.0, 0.0),
	                          vec3(-sin(angle), 0.0, cos(angle)) };
	return rotationMatrix * vec;
}

void main()
{
	vec3 direction = RotateVectorAboutY(u_Uniforms.Rotation, normalize(v_Position));
	float lod = u_Uniforms.TextureLod;

	finalColor = SampleSky(direction, lod);
	if (u_Uniforms.SunGlow < 1.0)
	{
		finalColor.rgb = DrawSun(direction, finalColor.rgb, lod);
	}
	// o_Bloom = vec4(0.0);
}
