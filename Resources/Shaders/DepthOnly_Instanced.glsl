// The depth of meshes drawn instanced, first in the scene pass of a frame without the G-buffer prepass (the quality levels for
// phones: RenderSettings::SkipPrepass): no color. The mesh's own shader then shades each pixel once (its depth test is EQUAL, its
// vertex stage this one). In one render pass the depth never leaves a phone's tile memory. Drawn with the HazelPBR_Static
// pipeline's layout.
#type vertex
#version 450 core

#define MESH_VERTEX_INSTANCED
#define MESH_VERTEX_DEPTH
#include "Include/MeshVertex_Static.glslh"

// ---------------------------------------------------------------------------------------------------

#type fragment
#version 450 core

void main()
{
}
