/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Core/AppLifecycle.h"
#include "Core/Base.h"
#include "Core/Timestep.h"
#include "Core/Events/Event.h"

#include <string>


class Layer
{
public:
	Layer(const std::string& name = "Layer");
	virtual ~Layer();

	virtual void OnAttach() = 0;
	virtual void OnDetach() = 0;
	virtual void OnUpdate(Timestep ts) = 0;
	virtual void OnEvent(Event& event) = 0;
	virtual void OnLifecycle(AppLifecycle event) {} // the application was paused, goes on, ... (Application::OnLifecycle)
	// virtual void OnRender() = 0; // should we remove the pure virtual method Layer::OnRender and why?
	virtual void OnImGuiRender() = 0;

	inline const std::string& GetName() const { return m_DebugName; }

protected:
	std::string m_DebugName;
};
