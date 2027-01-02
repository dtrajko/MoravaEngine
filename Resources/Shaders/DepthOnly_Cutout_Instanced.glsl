// The depth of the foliage's copies, and of cutout meshes drawn instanced: DepthOnly_Instanced.glsl with the pixels left out of a
// copy cross-fading with its impostor and of a cutout material (leaves). Leaf behind leaf then costs a look at a texture, not the
// whole lighting.
#type vertex
#version 450 core

#define MESH_VERTEX_INSTANCED
#include "Include/MeshVertex_Static.glslh"

// ---------------------------------------------------------------------------------------------------

#type fragment
#version 450 core

#define MATERIAL_CUTOUT
#include "Include/MeshVertexOutput.glslh"
#include "Include/MeshMaterial.glslh"

layout (location = 0) in VertexOutput Input;
layout (location = 12) flat in vec2 v_InstanceData; // x: the fade (Include/MeshInstance.glslh)
#include "Include/InstanceFade.glslh"

void main()
{
	InstanceFadeCutAway();
	MaterialSetup(Input.WorldPosition, Input.Normal);
	if ((MaterialFlags() & GPUMaterialFlagCutout) != 0u) // (a tree's trunk is drawn by it too)
	{
		MaterialCutAway(MaterialTexCoord(Input.TexCoord));
	}
}
