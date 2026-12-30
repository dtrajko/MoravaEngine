#type compute
#version 450 core

// Converts equirectangular (lat-long) projection texture into a cubemap

const float PI = 3.141592;

#include "Include/StorageCube.glslh"
layout(binding = 0, rgba16f) restrict writeonly uniform STORAGE_CUBE o_CubeMap; // must match the cube map's format (RGBA16F)
#include "Include/Samplers.glslh" // the samplers its textures are read with
layout(binding = 1) uniform texture2D u_EquirectangularTex;

vec3 GetCubeMapTexCoord()
{
    vec2 st = gl_GlobalInvocationID.xy / vec2(imageSize(o_CubeMap).xy);
    vec2 uv = 2.0 * vec2(st.x, 1.0 - st.y) - vec2(1.0);

    vec3 ret;
    if (gl_GlobalInvocationID.z == 0)      ret = vec3(  1.0, uv.y, -uv.x);
    else if (gl_GlobalInvocationID.z == 1) ret = vec3( -1.0, uv.y,  uv.x);
    else if (gl_GlobalInvocationID.z == 2) ret = vec3( uv.x,  1.0, -uv.y);
    else if (gl_GlobalInvocationID.z == 3) ret = vec3( uv.x, -1.0,  uv.y);
    else if (gl_GlobalInvocationID.z == 4) ret = vec3( uv.x, uv.y,   1.0);
    else if (gl_GlobalInvocationID.z == 5) ret = vec3(-uv.x, uv.y,  -1.0);
    return normalize(ret);
}

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in; // (64 threads: phones and WebGPU don't allow the 1024 of 32 x 32)
void main()
{
	vec3 cubeTC = GetCubeMapTexCoord();

    // Calculate sampling coords for equirectangular texture
	// https://en.wikipedia.org/wiki/Spherical_coordinate_system#Cartesian_coordinates
	float phi = atan(cubeTC.z, cubeTC.x);
	float theta = acos(cubeTC.y);
    vec2 uv = vec2(phi / (2.0 * PI) + 0.5, theta / PI);

	vec4 color = texture(sampler2D(u_EquirectangularTex, s_LinearRepeat), uv);
	imageStore(o_CubeMap, ivec3(gl_GlobalInvocationID), min(color, 65504.0)); // (16-bit floats go no further: a sun left in the map)
}
