// The light grid (clustered lighting, SceneEnvMapVulkan, see EnvMapVulkanLightGrid and Include/Lights.glslh): the main view's
// frustum in cells, each listing the point and spot lights that reach into it. A thread per cell: the cell's box in view
// space against every light's sphere (a spot light's, the sphere round its cone). Each frame, before the scene pass.
#type compute
#version 450 core

#include "Include/Lights.glslh"

layout (std430, set = 0, binding = 28) writeonly buffer LightGrid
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

layout (local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
void main()
{
	int cell = int(gl_GlobalInvocationID.x);
	if (cell >= LightGridX * LightGridY * LightGridZ)
	{
		return;
	}
	int x = cell % LightGridX;
	int y = (cell / LightGridX) % LightGridY;
	int slice = cell / (LightGridX * LightGridY);

	// The cell's box in view space: its tile's corners (normalized device coordinates) at its slice's near and far depth
	vec2 ndcMin = vec2(x, y) / vec2(LightGridX, LightGridY) * 2.0 - 1.0;
	vec2 ndcMax = vec2(x + 1, y + 1) / vec2(LightGridX, LightGridY) * 2.0 - 1.0;
	vec2 depths = LightGridSliceDepths(slice, u_Push.Params.z, u_Push.Params.w);
	vec3 boxMin = vec3(1e30), boxMax = vec3(-1e30);
	for (int i = 0; i < 8; i++)
	{
		vec2 ndc = vec2((i & 1) != 0 ? ndcMax.x : ndcMin.x, (i & 2) != 0 ? ndcMax.y : ndcMin.y);
		float depth = (i & 4) != 0 ? depths.y : depths.x;
		vec3 corner = vec3(ndc.x * depth / u_Push.Params.x, ndc.y * depth / u_Push.Params.y, -depth);
		boxMin = min(boxMin, corner);
		boxMax = max(boxMax, corner);
	}

	uint base = uint(cell * LightGridStride);
	uint count = 0u;
	uint points = 0u;
	int pointCount = min(u_PointLightCount, MaxPointLights);
	for (int i = 0; i < pointCount && count < uint(LightGridMaxLights); i++)
	{
		vec3 center = (u_Push.View * vec4(u_PointLights[i].Position, 1.0)).xyz;
		float range = u_PointLights[i].Range;
		if (DistanceSquared(center, boxMin, boxMax) < range * range && InBounds(i, boxMin, boxMax))
		{
			o_LightGrid[base + 1u + count] = uint(i);
			count++;
			points++;
		}
	}
	uint spots = 0u;
	int spotCount = min(u_SpotLightCount, MaxSpotLights);
	for (int i = 0; i < spotCount && count < uint(LightGridMaxLights); i++)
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
		if (DistanceSquared(center, boxMin, boxMax) < radius * radius)
		{
			o_LightGrid[base + 1u + count] = uint(i);
			count++;
			spots++;
		}
	}
	// The header: the counts listed (a full cell, LightGridMaxLights, may have left lights out: the debug view shows it red)
	o_LightGrid[base] = points | (spots << 16);
}
