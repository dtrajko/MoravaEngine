// The light grid (clustered lighting, see LightGrid and Include/Lights.glslh): the main view's
// frustum in cells, each listing the point and spot lights that reach into it. Each frame, before the scene pass.
//
// In two steps, as a post office sorts: first by town, then by street. A group of threads has a block of GroupX x GroupY cells
// of one slice. First its threads share out all the lights and mark those whose sphere (a spot light's, the sphere round its
// cone) reaches the block's box: usually none or a few. Then each thread tests its own cell's box against the marked ones only.
// The marks are bits in the lights' order, so a cell's list has the same order every frame.
#type compute
#version 450 core

#include "Include/Lights.glslh"

layout (std430, set = 0, binding = 28) buffer LightGrid
{
	uint o_LightGrid[];
};

#include "Include/DrawConstants.glslh"
DRAW_CONSTANTS LightGridPush
{
	mat4 View;   // world -> view space (the camera looks down -z)
	vec4 Params; // x, y = the projection's [0][0] and [1][1], z = the near plane, w = the far plane
} u_Push;

// The squared distance from a point to a box (0 inside)
float DistanceSquared(vec3 p, vec3 boxMin, vec3 boxMax)
{
	vec3 d = max(max(boxMin - p, p - boxMax), 0.0);
	return dot(d, d);
}

// Whether a point light's Bounds (a world box, when it has them) overlap the cell's box: the box in view space, as the
// box round its turned corners
bool InBounds(int i, vec3 boxMin, vec3 boxMax)
{
	if (u_PointLights[i].Bounded < 0.5)
	{
		return true;
	}
	vec3 center = (u_PointLights[i].BoundsMin + u_PointLights[i].BoundsMax) * 0.5;
	vec3 extent = (u_PointLights[i].BoundsMax - u_PointLights[i].BoundsMin) * 0.5;
	vec3 viewCenter = (u_Push.View * vec4(center, 1.0)).xyz;
	mat3 rotation = mat3(u_Push.View);
	vec3 viewExtent = abs(rotation[0]) * extent.x + abs(rotation[1]) * extent.y + abs(rotation[2]) * extent.z;
	return all(lessThanEqual(viewCenter - viewExtent, boxMax)) && all(greaterThanEqual(viewCenter + viewExtent, boxMin));
}

// The box in view space round the tiles from..to (the last one not in it) of a slice: the corners (normalized device
// coordinates) at the slice's near and far depth
void TilesBox(ivec2 from, ivec2 to, vec2 depths, out vec3 boxMin, out vec3 boxMax)
{
	vec2 ndcMin = vec2(from) / vec2(LightGridX, LightGridY) * 2.0 - 1.0;
	vec2 ndcMax = vec2(to) / vec2(LightGridX, LightGridY) * 2.0 - 1.0;
	boxMin = vec3(1e30);
	boxMax = vec3(-1e30);
	for (int i = 0; i < 8; i++)
	{
		vec2 ndc = vec2((i & 1) != 0 ? ndcMax.x : ndcMin.x, (i & 2) != 0 ? ndcMax.y : ndcMin.y);
		float depth = (i & 4) != 0 ? depths.y : depths.x;
		vec3 corner = vec3(ndc.x * depth / u_Push.Params.x, ndc.y * depth / u_Push.Params.y, -depth);
		boxMin = min(boxMin, corner);
		boxMax = max(boxMax, corner);
	}
}

bool PointLightReaches(int i, vec3 boxMin, vec3 boxMax)
{
	vec3 center = (u_Push.View * vec4(u_PointLights[i].Position, 1.0)).xyz;
	float range = u_PointLights[i].Range;
	return DistanceSquared(center, boxMin, boxMax) < range * range && InBounds(i, boxMin, boxMax);
}

bool SpotLightReaches(int i, vec3 boxMin, vec3 boxMax)
{
	// The sphere round the cone ("Cull that cone", Bart Wronski): for a wide cone the circle of its base, for a narrow
	// one the sphere through its tip and its base's rim
	float range = u_SpotLights[i].Range;
	float cosAngle = clamp(u_SpotLights[i].CosOuter, 0.0, 1.0);
	float sinAngle = sqrt(1.0 - cosAngle * cosAngle);
	vec3 direction = u_SpotLights[i].Direction;
	vec3 center;
	float radius;
	if (u_SpotLights[i].CosOuter < 0.70710678) // wider than 45 degrees (a half angle over 90: the whole sphere)
	{
		center = u_SpotLights[i].Position + direction * (range * max(u_SpotLights[i].CosOuter, 0.0));
		radius = u_SpotLights[i].CosOuter > 0.0 ? range * sinAngle : range;
		center = u_SpotLights[i].CosOuter > 0.0 ? center : u_SpotLights[i].Position;
	}
	else
	{
		radius = range / (2.0 * cosAngle);
		center = u_SpotLights[i].Position + direction * radius;
	}
	center = (u_Push.View * vec4(center, 1.0)).xyz;
	return DistanceSquared(center, boxMin, boxMax) < radius * radius;
}

// A group's cells across and up (LightGrid::GroupX, GroupY: they divide the grid's)
const int GroupX = 8;
const int GroupY = 7;
const int GroupThreads = GroupX * GroupY;

// The lights that reach the group's block of cells, a bit each
shared uint s_Points[MaxPointLights / 32];
shared uint s_Spots[MaxSpotLights / 32];

layout (local_size_x = 8, local_size_y = 7, local_size_z = 1) in;
void main()
{
	const int thread = int(gl_LocalInvocationIndex);
	const int slice = int(gl_WorkGroupID.z);
	const int pointCount = min(u_PointLightCount, MaxPointLights);
	const int spotCount = min(u_SpotLightCount, MaxSpotLights);
	const vec2 depths = LightGridSliceDepths(slice, u_Push.Params.z, u_Push.Params.w);

	if (thread < MaxPointLights / 32)
	{
		s_Points[thread] = 0u;
	}
	if (thread < MaxSpotLights / 32)
	{
		s_Spots[thread] = 0u;
	}
	barrier();

	// The block: its box, and this thread's share of the lights
	vec3 boxMin, boxMax;
	const ivec2 first = ivec2(gl_WorkGroupID.xy) * ivec2(GroupX, GroupY);
	TilesBox(first, first + ivec2(GroupX, GroupY), depths, boxMin, boxMax);
	for (int i = thread; i < pointCount; i += GroupThreads)
	{
		if (PointLightReaches(i, boxMin, boxMax))
		{
			atomicOr(s_Points[i >> 5], 1u << uint(i & 31));
		}
	}
	for (int i = thread; i < spotCount; i += GroupThreads)
	{
		if (SpotLightReaches(i, boxMin, boxMax))
		{
			atomicOr(s_Spots[i >> 5], 1u << uint(i & 31));
		}
	}
	barrier();

	// The cell, against the block's lights
	const ivec2 tile = ivec2(gl_GlobalInvocationID.xy);
	TilesBox(tile, tile + 1, depths, boxMin, boxMax);
	const uint base = uint((slice * LightGridY + tile.y) * LightGridX + tile.x) * uint(LightGridStride);
	uint count = 0u;
	uint points = 0u;
	for (int word = 0; word * 32 < pointCount; word++)
	{
		for (uint bits = s_Points[word]; bits != 0u && count < uint(LightGridMaxLights); bits &= bits - 1u)
		{
			const int i = word * 32 + findLSB(bits);
			if (PointLightReaches(i, boxMin, boxMax))
			{
				o_LightGrid[base + 1u + count] = uint(i);
				count++;
				points++;
			}
		}
	}
	uint spots = 0u;
	for (int word = 0; word * 32 < spotCount; word++)
	{
		for (uint bits = s_Spots[word]; bits != 0u && count < uint(LightGridMaxLights); bits &= bits - 1u)
		{
			const int i = word * 32 + findLSB(bits);
			if (SpotLightReaches(i, boxMin, boxMax))
			{
				o_LightGrid[base + 1u + count] = uint(i);
				count++;
				spots++;
			}
		}
	}
	// The header: the counts listed (a full cell, LightGridMaxLights, may have left lights out: the debug view shows it red)
	o_LightGrid[base] = points | (spots << 16);
}
