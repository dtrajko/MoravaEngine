#pragma once

#include "Core/Events/Event.h"
#include "Core/Layer.h"
#include "Core/Timestep.h"


/**
 * The editor's layer: hosts the editor (src/Editor) in the application. It starts and stops the editor, updates it before
 * each frame, and has the renderer record the editor's windows (ImGui) over the scene. The editor handles its own input,
 * menus and scene operations.
 */
class EditorLayer : public H2M::Layer
{
public:
	EditorLayer() = default;
	virtual ~EditorLayer() override = default;

	virtual void OnAttach() override;
	virtual void OnDetach() override;
	virtual void OnUpdate(H2M::Timestep ts) override;
	virtual void OnImGuiRender() override {}
	virtual void OnEvent(H2M::Event& e) override {}
};
