#include "TextureTable.h"


#include "Core/Log.h"

#include <algorithm>


void TextureTable::BeginUse()
{
	for (Slot& slot : m_Slots)
	{
		slot.Used = false;
	}
	// The elements given up long enough ago: no frame in flight reads them any more
	size_t kept = 0;
	for (auto& [index, passes] : m_RetiredSlots)
	{
		if (--passes == 0)
		{
			m_FreeSlots.push_back(index);
		}
		else
		{
			m_RetiredSlots[kept++] = { index, passes };
		}
	}
	m_RetiredSlots.resize(kept);
}

uint32_t TextureTable::GetSlot(const Ref<Texture2D>& textureRef)
{
	Ref<Texture2D> texture = textureRef;
	auto found = m_Index.find(texture.Raw());
	if (found != m_Index.end())
	{
		m_Slots[found->second].Used = true;
		return found->second;
	}

	uint32_t index;
	if (!m_FreeSlots.empty())
	{
		index = m_FreeSlots.back();
		m_FreeSlots.pop_back();
	}
	else if (m_Slots.size() < Capacity)
	{
		index = (uint32_t)m_Slots.size();
		m_Slots.emplace_back();
	}
	else
	{
		static bool s_Warned = false;
		if (!s_Warned)
		{
			Log::GetLogger()->warn("The array of all textures is full ({0}): ray hits show the other materials' values instead of their maps", Capacity);
			s_Warned = true;
		}
		return NoSlot;
	}
	m_Slots[index].Texture = texture;
	m_Slots[index].Used = true;
	m_Index[texture.Raw()] = index;
	m_Writes.push_back({ index, RHI::TextureHandle(texture->GetRHITexture()) });
	return index;
}

void TextureTable::EndUse()
{
	for (uint32_t index = 0; index < (uint32_t)m_Slots.size(); index++)
	{
		Slot& slot = m_Slots[index];
		if (!slot.Used && slot.Texture)
		{
			// No material's entry has this element any more, so no later frame's ray hit reads it: it may stay as it is
			m_Index.erase(slot.Texture.Raw());
			slot.Texture = Ref<Texture2D>();
			m_RetiredSlots.push_back({ index, ReuseAfter });
			// A write still waiting for this element would write an image that may be gone
			m_Writes.erase(std::remove_if(m_Writes.begin(), m_Writes.end(), [index](const Write& write) { return write.Slot == index; }), m_Writes.end());
		}
	}
}

std::vector<TextureTable::Write> TextureTable::TakeWrites()
{
	std::vector<Write> writes = std::move(m_Writes);
	m_Writes.clear();
	return writes;
}

void TextureTable::Clear()
{
	m_Slots.clear();
	m_FreeSlots.clear();
	m_RetiredSlots.clear();
	m_Index.clear();
	m_Writes.clear();
}

void TextureTable::WriteAgain()
{
	m_Writes.clear();
	for (uint32_t index = 0; index < (uint32_t)m_Slots.size(); index++)
	{
		if (Ref<Texture2D> texture = m_Slots[index].Texture)
		{
			m_Writes.push_back({ index, RHI::TextureHandle(texture->GetRHITexture()) });
		}
	}
}
