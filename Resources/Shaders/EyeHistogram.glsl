// Eye adaptation (see EyeAdaptation): how many pixels of the scene have which brightness. The linear HDR scene before any
// exposure, one pixel in 4 x 4 (the average hardly changes, the work is a sixteenth). Bins of a quarter stop from 2^-14 to
// 2^10; darker and brighter pixels are in the first and the last.
#type compute
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

layout (binding = 0) uniform texture2D u_Scene;
layout (std430, binding = 1) buffer Histogram
{
	uint o_Bins[];
};

const int PixelStep = 4;
const float MinStop = -14.0;
const float BinsPerStop = 4.0;
const uint BinCount = 96;

// Counted for the group first: 64 pixels cost the shared buffer at most 96 additions, and mostly far fewer
// (barrier() alone: it waits for the shared variables too, and WebGPU has no memoryBarrierShared by itself)
shared uint s_Bins[BinCount];

layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
void main()
{
	const uint i = gl_LocalInvocationIndex;
	atomicExchange(s_Bins[i], 0u);
	if (i + 64u < BinCount)
	{
		atomicExchange(s_Bins[i + 64u], 0u);
	}
	barrier();

	const ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) * PixelStep + PixelStep / 2;
	if (all(lessThan(pixel, textureSize(u_Scene, 0))))
	{
		const float brightness = dot(texelFetch(u_Scene, pixel, 0).rgb, vec3(0.2126, 0.7152, 0.0722));
		uint bin = 0u; // (black, and a pixel that isn't a number)
		if (brightness > 0.0)
		{
			bin = uint(clamp((log2(brightness) - MinStop) * BinsPerStop, 0.0, float(BinCount) - 1.0));
		}
		atomicAdd(s_Bins[bin], 1u);
	}
	barrier();

	for (uint bin = i; bin < BinCount; bin += 64u)
	{
		const uint count = atomicAdd(s_Bins[bin], 0u);
		if (count > 0u)
		{
			atomicAdd(o_Bins[bin], count);
		}
	}
}
