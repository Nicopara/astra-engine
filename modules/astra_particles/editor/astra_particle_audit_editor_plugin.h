#pragma once

#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"

class AstraParticleAuditPanel : public VBoxContainer {
	GDCLASS(AstraParticleAuditPanel, VBoxContainer);

private:
	LineEdit *search_box = nullptr;
	OptionButton *quality_filter = nullptr;
	OptionButton *behavior_filter = nullptr;
	Button *refresh_btn = nullptr;
	Button *step_btn = nullptr;
	Button *copy_mcp_btn = nullptr;
	Label *summary_label = nullptr;
	Label *fire_summary_label = nullptr;
	Button *fire_ignite_btn = nullptr;
	Button *fire_extinguish_btn = nullptr;
	ScrollContainer *scroll = nullptr;
	GridContainer *card_grid = nullptr;
	Label *mcp_status_label = nullptr;

	void _on_refresh_pressed();
	void _on_step_pressed();
	void _on_quality_selected(int p_index);
	void _on_filter_changed(const String &p_text);
	void _on_behavior_selected(int p_index);
	void _on_copy_mcp_pipeline();
	void _on_fire_ignite();
	void _on_fire_extinguish();
	void _on_toggle_emitter_flag(uint32_t p_emitter_id, int p_action);
	void _add_audit_card(const Dictionary &p_audit);

protected:
	void _notification(int p_what);

public:
	AstraParticleAuditPanel();
	void refresh_audit();
};

class AstraParticleAuditEditorPlugin : public EditorPlugin {
	GDCLASS(AstraParticleAuditEditorPlugin, EditorPlugin);

private:
	AstraParticleAuditPanel *audit_panel = nullptr;

public:
	AstraParticleAuditEditorPlugin();
	~AstraParticleAuditEditorPlugin() override;

	String get_plugin_name() const override { return "ParticleAudit"; }
	bool has_main_screen() const override { return true; }
	void make_visible(bool p_visible) override;
};
