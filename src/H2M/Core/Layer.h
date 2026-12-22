/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Core/Base.h"
#include "H2M/Core/Timestep.h"
#include "H2M/Core/Events/Event.h"

#include <string>


namespace H2M
{

	class Layer
	{
	public:
		Layer(const std::string& name = "Layer");
		virtual ~Layer();

		virtual void OnAttach() = 0;
		virtual void OnDetach() = 0;
		virtual void OnUpdate(Timestep ts) = 0;
		virtual void OnEvent(Event& event) = 0;
		// virtual void OnRender() = 0; // should we remove the pure virtual method Layer::OnRender and why?
		virtual void OnImGuiRender() = 0;

		inline const std::string& GetName() const { return m_DebugName; }

	protected:
		std::string m_DebugName;
	};

}
