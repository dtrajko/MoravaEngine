#pragma once

#include <unordered_map>


namespace H2M
{

	struct PanelData
	{
		const char* ID = "";
		const char* Name = "";
		// Ref<EditorPanel> Panel = nullptr;
		bool IsOpen = false;
	};

	class PanelManager
	{
	public:
		PanelManager() = default;
		~PanelManager()
		{
			m_Panels.clear();
		}

	private:
		std::unordered_map<uint32_t, PanelData> m_Panels;

	};

}
