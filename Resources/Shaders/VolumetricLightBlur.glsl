// Volumetric light, step 2 of 3 (see VolumetricLight): the blur that removes the noise of the steps, along x, then along y.
// Only pixels whose rays went about as far count: the light in front of a near wall doesn't mix with the far yard's.
#type compute
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

#include "Include/VolumetricLight.glslh"

layout (binding = 0) uniform texture2D u_Light;
layout (binding = 1, rgba16f) restrict writeonly uniform image2D o_Light;

const int Radius = 4;

layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	ivec2 size = imageSize(o_Light);
	if (any(greaterThanEqual(pixel, size)))
	{
		return;
	}
	ivec2 along = u_Volumetric.Params.w > 0.5 ? ivec2(0, 1) : ivec2(1, 0);
	vec4 center = texelFetch(u_Light, pixel, 0);
	vec3 sum = center.rgb;
	float weights = 1.0;
	for (int i = -Radius; i <= Radius; i++)
	{
		ivec2 source = pixel + along * i;
		if (i == 0 || any(lessThan(source, ivec2(0))) || any(greaterThanEqual(source, size)))
		{
			continue;
		}
		vec4 light = texelFetch(u_Light, source, 0);
		float x = float(i) / float(Radius);
		float weight = exp(-2.0 * x * x) * max(1.0 - abs(light.a - center.a) / (0.1 * max(center.a, 0.01)), 0.0);
		sum += light.rgb * weight;
		weights += weight;
	}
	imageStore(o_Light, pixel, vec4(sum / weights, center.a));
}
