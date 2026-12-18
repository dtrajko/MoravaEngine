#include "EnvMapVulkanUpload.h"

#include <algorithm>


namespace EnvMapVulkanUpload
{
	static RHI::CommandListHandle s_CommandList;

	bool Reserve(RHI::BufferHandle& buffer, const RHI::BufferDesc& desc, uint64_t byteSize, uint64_t minimumSize)
	{
		const uint64_t capacity = buffer ? buffer->GetDesc().ByteSize : 0;
		if (buffer && capacity >= byteSize)
		{
			return false;
		}
		RHI::BufferDesc grown = desc;
		grown.ByteSize = std::max({ byteSize, capacity * 2, minimumSize, (uint64_t)4 });
		buffer = RHI::GetDevice()->CreateBuffer(grown);
		return true;
	}

	void WriteBuffer(RHI::Buffer* buffer, const void* data, size_t byteSize, uint64_t destOffsetBytes)
	{
		if (!buffer || byteSize == 0)
		{
			return;
		}
		RHI::Device* device = RHI::GetDevice();
		if (!s_CommandList)
		{
			RHI::CommandListParameters params;
			params.DebugName = "Renderer uploads";
			s_CommandList = device->CreateCommandList(params);
		}
		s_CommandList->Open();
		s_CommandList->WriteBuffer(buffer, data, byteSize, destOffsetBytes);
		s_CommandList->Close();
		device->ExecuteCommandList(s_CommandList.Get());
	}

	void Shutdown()
	{
		s_CommandList = nullptr;
	}
}
