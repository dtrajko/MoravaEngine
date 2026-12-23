#pragma once

#include "Mesh/Mesh.h"

#include "Renderer/Resources/VertexBuffer.h"
#include "Renderer/Resources/IndexBuffer.h"


class SkyboxCube : public Mesh
{
public:
	SkyboxCube();
	~SkyboxCube();

public:
	Ref<VertexBuffer> m_VertexBuffer;
	Ref<IndexBuffer> m_IndexBuffer;

	uint32_t m_IndexCount;

};
