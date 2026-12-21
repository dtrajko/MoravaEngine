#include "EnvMapVulkanUpload.h"

#include <algorithm>


namespace EnvMapVulkanUpload
{
	static RHI::CommandListHandle s_CommandList;

	static RHI::CommandList* OpenList()
	{
		if (!s_CommandList)
		{
			RHI::CommandListParameters params;
			params.DebugName = "Renderer uploads";
			s_CommandList = RHI::GetDevice()->CreateCommandList(params);
			s_CommandList->SetEnableAutomaticBarriers(true);
		}
		s_CommandList->Open();
		return s_CommandList.Get();
	}

	static void ExecuteList()
	{
		s_CommandList->Close();
		RHI::GetDevice()->ExecuteCommandList(s_CommandList.Get());
	}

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
		OpenList()->WriteBuffer(buffer, data, byteSize, destOffsetBytes);
		ExecuteList();
	}

	void InitializeTextures(std::initializer_list<RHI::Texture*> textures)
	{
		RHI::CommandList* list = OpenList();
		for (RHI::Texture* texture : textures)
		{
			if (texture)
			{
				list->SetTextureState(texture, RHI::AllSubresources, texture->GetDesc().InitialState);
			}
		}
		list->CommitBarriers();
		ExecuteList(); // (closing it leaves them in their initial state, known as such)
	}

	void ClearTextures(std::initializer_list<RHI::Texture*> textures, float clearValue)
	{
		RHI::CommandList* list = OpenList();
		for (RHI::Texture* texture : textures)
		{
			if (texture)
			{
				list->ClearTextureFloat(texture, RHI::AllSubresources, RHI::Color(clearValue, clearValue, clearValue, clearValue));
			}
		}
		ExecuteList(); // (closing it returns them to their initial state)
	}

	void Execute(const std::function<void(RHI::CommandList*)>& record)
	{
		record(OpenList());
		ExecuteList();
	}

	void Shutdown()
	{
		s_CommandList = nullptr;
	}
}
