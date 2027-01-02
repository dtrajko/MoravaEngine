#include "LightGrid.h"

#include "Bindings.h"
#include "PassHelpers.h"

#include <cmath>


static_assert(sizeof(glm::mat4) + sizeof(glm::vec4) == 80, "layout mismatch with the LightGridPush block in LightGrid.glsl");

void LightGrid::Create(RHI::Buffer* lightsBuffer)
{
	RHI::Device* device = RHI::GetDevice();
	RHI::BufferDesc desc;
	desc.ByteSize = (uint64_t)CellCount * Stride * sizeof(uint32_t);
	desc.IsStorageBuffer = true;
	desc.InitialState = RHI::ResourceStates::ShaderResource; // between command lists: read by the frame set's shaders
	desc.KeepInitialState = true;
	desc.DebugName = "Light grid";
	m_Buffer = device->CreateBuffer(desc);

	// LightGrid.glsl: the lights and the grid at their bindings of the frame set, here written
	RHI::BindingLayoutDesc layout;
	layout.Visibility = RHI::ShaderType::Compute;
	layout.Bindings = {
		RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, Bindings::Lights),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageBuffer, Bindings::LightGrid),
	};
	const RHI::BindingLayoutHandle setLayout = device->CreateBindingLayout(layout);
	m_Pipeline = PassHelpers::CreateComputePipeline("LightGrid", { setLayout });
	RHI::BindingSetDesc set;
	set.Bindings = { RHI::BindingSetItem::ConstantBuffer(Bindings::Lights, lightsBuffer),
		RHI::BindingSetItem::StorageBuffer(Bindings::LightGrid, m_Buffer.Get()) };
	m_Set = device->CreateBindingSet(set, setLayout.Get());
}

void LightGrid::Destroy()
{
	m_Set = nullptr;
	m_Pipeline = nullptr;
	m_Buffer = nullptr;
}

bool LightGrid::GetParams(const glm::mat4& view, const glm::mat4& projection, glm::mat4& gridView, glm::vec4& gridParams)
{
	gridView = view;
	gridParams = glm::vec4(0.0f);
	// A perspective projection: w = -z (glm's [column][row])
	if (projection[3][3] != 0.0f || projection[2][3] != -1.0f || projection[0][0] == 0.0f || projection[1][1] == 0.0f)
	{
		return false;
	}
	// The far plane, from the depth rows (the same for a depth range of 0..1 and -1..1); none: far enough
	const float denominator = projection[2][2] + 1.0f;
	float farPlane = std::abs(denominator) > 1e-7f ? projection[3][2] / denominator : 0.0f;
	if (!(farPlane > 0.0f) || !std::isfinite(farPlane))
	{
		farPlane = 1.0e6f;
	}
	gridParams = glm::vec4(projection[0][0], projection[1][1], farPlane, 1.0f);
	return true;
}

void LightGrid::Record(RHI::CommandList* commandList, const glm::mat4& view, const glm::mat4& projection)
{
	glm::mat4 gridView;
	glm::vec4 gridParams;
	if (!m_Pipeline || !m_Set || !GetParams(view, projection, gridView, gridParams))
	{
		return;
	}
	Push push;
	push.View = gridView;
	// The near plane at 0: the first slice's box reaches to the camera (a little larger than it needs to be, never smaller)
	push.Params = glm::vec4(gridParams.x, gridParams.y, 0.0f, gridParams.z);

	commandList->ClearState(); // (nothing kept from the pass before)
	RHI::ComputeState state;
	state.Pipeline = m_Pipeline.Get();
	state.Bindings = { m_Set.Get() };
	commandList->SetComputeState(state);
	commandList->SetDrawConstants(push);
	commandList->Dispatch(GridX / GroupX, GridY / GroupY, GridZ); // a group of threads for each block of cells
	// Read by the fragment shaders of this frame's passes, through the frame set
	commandList->SetBufferState(m_Buffer.Get(), RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}
