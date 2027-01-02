// The depth of skinned meshes with a cutout material (only what is left of it), first in the scene pass of a frame without the G-buffer prepass (the quality levels for
// phones: RenderSettings::SkipPrepass): no color. The mesh's own shader then shades each pixel once (its depth test is EQUAL, its
// vertex stage this one). In one render pass the depth never leaves a phone's tile memory. Drawn with the HazelPBR_Static
// pipeline's layout, and the bones (HazelPBR_Anim).
#type vertex
#version 450 core

#include "Include/MeshVertex_Anim.glslh"

// ---------------------------------------------------------------------------------------------------

#type fragment
#version 450 core

#define MATERIAL_CUTOUT
#include "Include/MeshVertexOutput.glslh"
#include "Include/MeshMaterial.glslh"

layout (location = 0) in VertexOutput Input;

void main()
{
	MaterialSetup(Input.WorldPosition, Input.Normal);
	MaterialCutAway(MaterialTexCoord(Input.TexCoord));
}
