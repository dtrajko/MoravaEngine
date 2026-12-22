#pragma once

#include "H2M/Core/Events/EventH2M.h"
#include "H2M/Core/LayerH2M.h"
#include "H2M/Core/TimestepH2M.h"


/**
 * The editor's layer: hosts the editor (src/Editor) in the application. It starts and stops the editor, updates it before
 * each frame, and has the renderer record the editor's windows (ImGui) over the scene. The editor handles its own input,
 * menus and scene operations.
 */
class EnvMapVulkanEditorLayer : public H2M::LayerH2M
{
public:
	EnvMapVulkanEditorLayer() = default;
	virtual ~EnvMapVulkanEditorLayer() override = default;

	virtual void OnAttach() override;
	virtual void OnDetach() override;
	virtual void OnUpdate(H2M::TimestepH2M ts) override;
	virtual void OnImGuiRender() override {}
	virtual void OnEvent(H2M::EventH2M& e) override {}
};
