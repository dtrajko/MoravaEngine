// Probe update, step 2 (see Probes and Include/ProbeUpdate.glslh): fills the ray buffer
// from the cube maps captured around the probes of the batch. Every ray reads the cube of its probe in its direction:
// what it would have hit, and how far away. A ray that hit nothing gets the environment's light.
// The only compute pass that knows about the cubes: ray tracing replaces the capture and this pass, and writes the same
// buffer.
// One thread per ray (x) and slot (y).
#type compute
#version 450 core
#extension GL_EXT_samplerless_texture_functions : require // texelFetch, textureSize of a texture without a sampler

#include "Include/ProbeUpdate.glslh"

#include "Include/Samplers.glslh" // the samplers its textures are read with
// A cube per slot, read as the six layers it was drawn into (CubeLookup): not every GPU has arrays of cube maps
layout (binding = 0) uniform texture2DArray u_CaptureRadiance; // rgb = the light a surface sends to the probe
layout (binding = 1) uniform texture2DArray u_CaptureDistance; // r = its distance from the probe (negative: its back), ProbeMissDistance: none
layout (binding = 2) uniform textureCube u_EnvRadianceTex;
layout (binding = 3, rgba16f) restrict writeonly uniform image2D o_RayBuffer;

// As in Include/ShadeSurface.glslh: the environment lookups are turned by the environment's rotation
vec3 RotateVectorAboutY(float angle, vec3 vec)
{
	angle = radians(angle);
	mat3x3 rotationMatrix = { vec3(cos(angle), 0.0, sin(angle)),
	                          vec3(0.0, 1.0, 0.0),
	                          vec3(-sin(angle), 0.0, cos(angle)) };
	return rotationMatrix * vec;
}

// Where a direction meets a cube: xy = the place on the face, z = the face (0 to 5: +X, -X, +Y, -Y, +Z, -Z), as the graphics
// APIs define it
vec3 CubeLookup(vec3 direction)
{
	vec3 size = abs(direction);
	if (size.z >= size.x && size.z >= size.y)
	{
		return vec3(vec2(direction.z < 0.0 ? -direction.x : direction.x, -direction.y) / size.z * 0.5 + 0.5, direction.z < 0.0 ? 5.0 : 4.0);
	}
	if (size.y >= size.x)
	{
		return vec3(vec2(direction.x, direction.y < 0.0 ? -direction.z : direction.z) / size.y * 0.5 + 0.5, direction.y < 0.0 ? 3.0 : 2.0);
	}
	return vec3(vec2(direction.x < 0.0 ? direction.z : -direction.z, -direction.y) / size.x * 0.5 + 0.5, direction.x < 0.0 ? 1.0 : 0.0);
}

layout (local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
void main()
{
	int ray = int(gl_GlobalInvocationID.x);
	int slot = int(gl_GlobalInvocationID.y);
	if (ray >= u_Update.Batch.y || !BatchSlotUsed(slot))
	{
		return;
	}
	vec3 direction = ProbeRayDirection(ray);
	vec3 texel = CubeLookup(direction) + vec3(0.0, 0.0, float(6 * slot));
	float distance = textureLod(sampler2DArray(u_CaptureDistance, s_NearestClamp), texel, 0.0).r;
	vec3 radiance;
	if (distance >= ProbeMissDistance * 0.5)
	{
		// The sky. A ray stands for its share of the sphere, so it reads the environment at the mip level whose texels are
		// about that large: a sharp lookup would make a small bright sun flicker in and out of the rays.
		float faceTexels = float(textureSize(u_EnvRadianceTex, 0).x);
		float lod = max(0.5 * log2(6.0 * faceTexels * faceTexels / float(u_Update.Batch.y)), 0.0);
		radiance = textureLod(samplerCube(u_EnvRadianceTex, s_LinearRepeat), RotateVectorAboutY(u_Update.Params.w, direction), lod).rgb;
		distance = ProbeMissDistance;
	}
	else
	{
		radiance = textureLod(sampler2DArray(u_CaptureRadiance, s_NearestClamp), texel, 0.0).rgb;
	}
	imageStore(o_RayBuffer, ivec2(ray, slot), vec4(radiance, distance));
}
