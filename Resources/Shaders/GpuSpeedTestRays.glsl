// How fast this GPU traces rays (src/Renderer/GpuSpeedTest.h): for every pixel as many rays as asked, in all directions, among
// a field of bumpy hills made for the test. Only loaded for a GPU with ray tracing.
// A change here makes other numbers: raise FileVersion in src/RHI/GpuSpeed.cpp, and measure the reference in GpuSpeedTest.cpp again.
#type compute
#version 460 core

#extension GL_EXT_ray_query : require

layout (set = 0, binding = 0) uniform accelerationStructureEXT u_Hills;
layout (set = 0, binding = 1, rgba16f) restrict writeonly uniform image2D o_Result;

// Must match GpuSpeedTest's Push
#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS GpuSpeedTestPush
{
	ivec4 Counts; // x = rays for each pixel, y = the batch's number
} u_Test;

uint Hash(uint value)
{
	value = (value ^ 61u) ^ (value >> 16);
	value *= 9u;
	value ^= value >> 4;
	value *= 0x27d4eb2du;
	return value ^ (value >> 15);
}

float Random(inout uint state)
{
	state = Hash(state);
	return float(state & 0xFFFFFFu) / 16777216.0;
}

layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
void main()
{
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	uint state = Hash(uint(pixel.x) + uint(pixel.y) * 4096u + uint(u_Test.Counts.y) * 16777216u);
	float sum = 0.0;
	for (int i = 0; i < u_Test.Counts.x; i++)
	{
		// From above the field (8 x 8 units around the origin) down into it, as light bounces between things
		vec3 origin = vec3(Random(state) * 8.0 - 4.0, 0.9, Random(state) * 8.0 - 4.0);
		float angle = Random(state) * 6.2831853;
		float down = -0.05 - 0.5 * Random(state);
		vec3 direction = normalize(vec3(cos(angle), down, sin(angle)));
		rayQueryEXT query;
		rayQueryInitializeEXT(query, u_Hills, gl_RayFlagsOpaqueEXT, 0xFF, origin, 0.001, direction, 20.0);
		while (rayQueryProceedEXT(query))
		{
		}
		bool hit = rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionTriangleEXT;
		sum += hit ? rayQueryGetIntersectionTEXT(query, true) : 20.0;
	}
	imageStore(o_Result, pixel, vec4(sum / float(max(u_Test.Counts.x, 1))));
}
