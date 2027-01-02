// The depth of skinned meshes, first in the scene pass of a frame without the G-buffer prepass (the quality levels for
// phones: RenderSettings::SkipPrepass): no color. The mesh's own shader then shades each pixel once (its depth test is EQUAL, its
// vertex stage this one). In one render pass the depth never leaves a phone's tile memory. Drawn with the HazelPBR_Static
// pipeline's layout, and the bones (HazelPBR_Anim).
#type vertex
#version 450 core

#define MESH_VERTEX_DEPTH
#include "Include/MeshVertex_Anim.glslh"

// ---------------------------------------------------------------------------------------------------

#type fragment
#version 450 core

void main()
{
}
