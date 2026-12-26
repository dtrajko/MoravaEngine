// Occlusion culling (see OcclusionCulling), after the G-buffer prepass. For each block of 16 x 16 pixels: its farthest depth
// (a mesh whose box is behind that in every block it covers can't be seen), and the edges in it, where something in front
// ends and something farther goes on: a camera that moves sees past them. Depths from 0 to 1 are compared by their bits: of two
// of them, the farther one has the larger bits.
#type compute
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

layout (binding = 0) uniform texture2D u_Depth;
struct Block // OcclusionCulling::Block
{
	uint Farthest;
	uint EdgeJump;
	uint EdgeNearest;
};
layout (std430, binding = 1) buffer Blocks
{
	Block o_Blocks[]; // row by row
};
#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS Uniforms
{
	float LeastJump; // smaller ones uncover less than a pixel
} u_Uniforms;

const float ViewModelDepthMax = 0.1; // the view models' pressed depth (as in Include/SSAO.glslh): not a real place

shared uint s_Farthest;
shared uint s_EdgeJump;
shared uint s_EdgeNearest;

// The depth of a plane changes evenly from pixel to pixel: what is left of the change is a jump
void FindEdge(float before, float depth, float after)
{
	const float nearest = min(depth, min(before, after));
	const float jump = abs(before - 2.0 * depth + after);
	if (nearest >= ViewModelDepthMax && jump > u_Uniforms.LeastJump)
	{
		atomicMax(s_EdgeJump, floatBitsToUint(jump));
		atomicMin(s_EdgeNearest, floatBitsToUint(nearest));
	}
}

layout (local_size_x = 16, local_size_y = 16, local_size_z = 1) in;
void main()
{
	if (gl_LocalInvocationIndex == 0u)
	{
		atomicExchange(s_Farthest, 0u);
		atomicExchange(s_EdgeJump, 0u);
		atomicExchange(s_EdgeNearest, floatBitsToUint(1.0));
	}
	barrier();
	const ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	const ivec2 size = textureSize(u_Depth, 0);
	if (all(lessThan(pixel, size)))
	{
		const float depth = texelFetch(u_Depth, pixel, 0).r;
		// (the first person's arms and gun hide nothing: they move with the camera)
		atomicMax(s_Farthest, floatBitsToUint(depth < ViewModelDepthMax ? 1.0 : depth));
		if (pixel.x > 0 && pixel.x < size.x - 1)
		{
			FindEdge(texelFetch(u_Depth, pixel - ivec2(1, 0), 0).r, depth, texelFetch(u_Depth, pixel + ivec2(1, 0), 0).r);
		}
		if (pixel.y > 0 && pixel.y < size.y - 1)
		{
			FindEdge(texelFetch(u_Depth, pixel - ivec2(0, 1), 0).r, depth, texelFetch(u_Depth, pixel + ivec2(0, 1), 0).r);
		}
	}
	barrier();
	if (gl_LocalInvocationIndex == 0u)
	{
		const uint columns = uint(size.x + 15) / 16u;
		const uint block = gl_WorkGroupID.y * columns + gl_WorkGroupID.x;
		o_Blocks[block].Farthest = atomicAdd(s_Farthest, 0u);
		o_Blocks[block].EdgeJump = atomicAdd(s_EdgeJump, 0u);
		o_Blocks[block].EdgeNearest = atomicAdd(s_EdgeNearest, 0u);
	}
}
