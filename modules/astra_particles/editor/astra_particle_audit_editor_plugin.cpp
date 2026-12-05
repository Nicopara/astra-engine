#include "astra_particle_audit_editor_plugin.h"

#include "../astra_particles_server.h"
#include "../astra_particles_types.h"

#include "core/object/callable_mp.h"
#include "editor/editor_main_screen.h"
#include "editor/editor_node.h"
#include "modules/modules_enabled.gen.h"
#ifdef MODULE_ASTRA_FIRE_ENABLED
#include "modules/astra_fire/astra_fire_server.h"
#endif
#include "editor/themes/editor_scale.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/separator.h"
#include "servers/display/display_server.h"

AstraParticleAuditPanel::AstraParticleAuditPanel() {
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_h_size_flags(SIZE_EXPAND_FILL);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->set_h_size_flags(SIZE_EXPAND_FILL);
	add_child(toolbar);

	search_box = memnew(LineEdit);
	search_box->set_placeholder("Filter emitters or behaviors...");
	search_box->set_h_size_flags(SIZE_EXPAND_FILL);
	search_box->connect("text_changed", callable_mp(this, &AstraParticleAuditPanel::_on_filter_changed));
	toolbar->add_child(search_box);

	behavior_filter = memnew(OptionButton);
	behavior_filter->add_item("All Behaviors", 0);
	behavior_filter->add_item("Wind Coupled", int(ASTRA_BEHAVIOR_FORCE_WIND));
	behavior_filter->add_item("Turbulence", int(ASTRA_BEHAVIOR_FORCE_TURBULENCE));
	behavior_filter->add_item("Collision", int(ASTRA_BEHAVIOR_COLLIDE_PLANE | ASTRA_BEHAVIOR_COLLIDE_PHYSX));
	behavior_filter->add_item("Sub-Emitters", int(ASTRA_BEHAVIOR_SUBEMITTER_DEATH | ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE));
	behavior_filter->add_item("GPU Compute", int(ASTRA_BEHAVIOR_GPU_COMPUTE));
	behavior_filter->connect("item_selected", callable_mp(this, &AstraParticleAuditPanel::_on_behavior_selected));
	toolbar->add_child(behavior_filter);

	quality_filter = memnew(OptionButton);
	quality_filter->add_item("Tier: Low", ASTRA_PARTICLE_QUALITY_LOW);
	quality_filter->add_item("Tier: Medium", ASTRA_PARTICLE_QUALITY_MEDIUM);
	quality_filter->add_item("Tier: High", ASTRA_PARTICLE_QUALITY_HIGH);
	quality_filter->add_item("Tier: Epic", ASTRA_PARTICLE_QUALITY_EPIC);
	quality_filter->select(ASTRA_PARTICLE_QUALITY_HIGH);
	quality_filter->connect("item_selected", callable_mp(this, &AstraParticleAuditPanel::_on_quality_selected));
	toolbar->add_child(quality_filter);

	step_btn = memnew(Button);
	step_btn->set_text("Step 16ms");
	step_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_step_pressed));
	toolbar->add_child(step_btn);

	refresh_btn = memnew(Button);
	refresh_btn->set_text("Refresh Audit");
	refresh_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_refresh_pressed));
	toolbar->add_child(refresh_btn);

	copy_mcp_btn = memnew(Button);
	copy_mcp_btn->set_text("Copy MCP 2.0 Audit Pipeline");
	copy_mcp_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_copy_mcp_pipeline));
	toolbar->add_child(copy_mcp_btn);

	summary_label = memnew(Label);
	summary_label->set_text("AstraParticles ECS Audit: waiting for telemetry...");
	add_child(summary_label);

	HBoxContainer *fire_bar = memnew(HBoxContainer);
	add_child(fire_bar);

	fire_summary_label = memnew(Label);
	fire_summary_label->set_text("AstraFire: waiting for telemetry...");
	fire_summary_label->set_h_size_flags(SIZE_EXPAND_FILL);
	fire_bar->add_child(fire_summary_label);

	fire_ignite_btn = memnew(Button);
	fire_ignite_btn->set_text("Ignite Origin (R=4)");
	fire_ignite_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_fire_ignite));
	fire_bar->add_child(fire_ignite_btn);

	fire_extinguish_btn = memnew(Button);
	fire_extinguish_btn->set_text("Extinguish Origin (R=4)");
	fire_extinguish_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_fire_extinguish));
	fire_bar->add_child(fire_extinguish_btn);

	mcp_status_label = memnew(Label);
	mcp_status_label->set_text("MCP 2.0 Resource: astra://particles/telemetry | Code Mode: particles_list_emitters -> filter -> particles_set_behavior_param");
	add_child(mcp_status_label);

	add_child(memnew(HSeparator));

	scroll = memnew(ScrollContainer);
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	add_child(scroll);

	card_grid = memnew(GridContainer);
	card_grid->set_columns(3);
	card_grid->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(card_grid);
}

void AstraParticleAuditPanel::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		refresh_audit();
	}
}

void AstraParticleAuditPanel::_on_refresh_pressed() {
	refresh_audit();
}

void AstraParticleAuditPanel::_on_step_pressed() {
	if (AstraParticlesServer::get_singleton()) {
		AstraParticlesServer::get_singleton()->step_simulation(1.0 / 60.0);
	}
	refresh_audit();
}

void AstraParticleAuditPanel::_on_quality_selected(int p_index) {
	if (AstraParticlesServer::get_singleton()) {
		AstraParticlesServer::get_singleton()->set_global_quality_tier(quality_filter->get_item_id(p_index));
	}
	refresh_audit();
}

void AstraParticleAuditPanel::_on_filter_changed(const String &p_text) {
	refresh_audit();
}

void AstraParticleAuditPanel::_on_behavior_selected(int p_index) {
	refresh_audit();
}

void AstraParticleAuditPanel::_on_copy_mcp_pipeline() {
	const String pipeline =
			"{\"tool\":\"arch_execute\",\"arguments\":{\"steps\":["
			"{\"id\":\"emitters\",\"op\":\"particles_list_emitters\"},"
			"{\"id\":\"heavy\",\"filter\":{\"from\":\"$emitters.items\",\"where\":{\"field\":\"total_us\",\"gt\":250}}},"
			"{\"id\":\"telem\",\"op\":\"particles_profile_frame\"}"
			"]}}";
	if (DisplayServer::get_singleton()) {
		DisplayServer::get_singleton()->clipboard_set(pipeline);
	}
	mcp_status_label->set_text("Copied Code Mode 2.0 audit pipeline JSON to clipboard.");
}

void AstraParticleAuditPanel::_on_fire_ignite() {
#ifdef MODULE_ASTRA_FIRE_ENABLED
	if (AstraFireServer::get_singleton()) {
		AstraFireServer::get_singleton()->ignite_radius(Vector3(), 4.0f, 350.0f);
		AstraFireServer::get_singleton()->step_immediate(0.05);
	}
#endif
	refresh_audit();
}

void AstraParticleAuditPanel::_on_fire_extinguish() {
#ifdef MODULE_ASTRA_FIRE_ENABLED
	if (AstraFireServer::get_singleton()) {
		AstraFireServer::get_singleton()->extinguish_radius(Vector3(), 4.0f, 400.0f, 0.6f);
		AstraFireServer::get_singleton()->step_immediate(0.05);
	}
#endif
	refresh_audit();
}

void AstraParticleAuditPanel::_on_toggle_emitter_flag(uint32_t p_emitter_id, int p_action) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (!srv) {
		return;
	}
	Dictionary audit = srv->get_emitter_audit(p_emitter_id);
	if (audit.is_empty()) {
		return;
	}
	if (p_action == 0) {
		srv->set_emitter_solo(p_emitter_id, !bool(audit["solo"]));
	} else if (p_action == 1) {
		srv->set_emitter_muted(p_emitter_id, !bool(audit["muted"]));
	} else if (p_action == 2) {
		srv->set_emitter_paused(p_emitter_id, !bool(audit["paused"]));
	} else if (p_action == 3) {
		srv->emit_burst(p_emitter_id, 64);
	}
	refresh_audit();
}

void AstraParticleAuditPanel::_add_audit_card(const Dictionary &p_audit) {
	PanelContainer *card = memnew(PanelContainer);
	card->set_h_size_flags(SIZE_EXPAND_FILL);
	card_grid->add_child(card);

	MarginContainer *margin = memnew(MarginContainer);
	margin->add_theme_constant_override("margin_left", int(8 * EDSCALE));
	margin->add_theme_constant_override("margin_right", int(8 * EDSCALE));
	margin->add_theme_constant_override("margin_top", int(8 * EDSCALE));
	margin->add_theme_constant_override("margin_bottom", int(8 * EDSCALE));
	card->add_child(margin);

	VBoxContainer *vb = memnew(VBoxContainer);
	margin->add_child(vb);

	const uint32_t eid = uint32_t(int(p_audit["emitter_id"]));
	const String name = String(p_audit["name"]);
	const uint32_t active_p = uint32_t(int(p_audit["active_particles"]));
	const uint32_t max_p = uint32_t(int(p_audit["max_particles"]));
	const double total_us = double(p_audit["total_us"]);
	const double spawn_us = double(p_audit["spawn_us"]);
	const double force_us = double(p_audit["force_us"]);
	const double collide_us = double(p_audit["collide_us"]);
	const uint64_t mem_bytes = uint64_t(int64_t(p_audit["memory_bytes"]));

	Label *title = memnew(Label);
	title->set_text(vformat("#%d %s (%s)", eid, name, bool(p_audit["gpu_active"]) ? "GPU" : "CPU-ECS"));
	vb->add_child(title);

	Label *stats = memnew(Label);
	stats->set_text(vformat("Particles: %d / %d | Mem: %.1f KB\nSim: %.1f us (Spawn %.1f | Force %.1f | Collide %.1f)",
			active_p, max_p, double(mem_bytes) / 1024.0, total_us, spawn_us, force_us, collide_us));
	vb->add_child(stats);

	HBoxContainer *actions = memnew(HBoxContainer);
	vb->add_child(actions);

	Button *solo_btn = memnew(Button);
	solo_btn->set_text(bool(p_audit["solo"]) ? "[Solo]" : "Solo");
	solo_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_toggle_emitter_flag).bind(eid, 0));
	actions->add_child(solo_btn);

	Button *mute_btn = memnew(Button);
	mute_btn->set_text(bool(p_audit["muted"]) ? "[Muted]" : "Mute");
	mute_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_toggle_emitter_flag).bind(eid, 1));
	actions->add_child(mute_btn);

	Button *pause_btn = memnew(Button);
	pause_btn->set_text(bool(p_audit["paused"]) ? "[Paused]" : "Pause");
	pause_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_toggle_emitter_flag).bind(eid, 2));
	actions->add_child(pause_btn);

	Button *burst_btn = memnew(Button);
	burst_btn->set_text("Burst +64");
	burst_btn->connect("pressed", callable_mp(this, &AstraParticleAuditPanel::_on_toggle_emitter_flag).bind(eid, 3));
	actions->add_child(burst_btn);
}

void AstraParticleAuditPanel::refresh_audit() {
	while (card_grid->get_child_count() > 0) {
		Node *child = card_grid->get_child(0);
		card_grid->remove_child(child);
		memdelete(child);
	}

	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (!srv) {
		summary_label->set_text("AstraParticlesServer unavailable.");
		return;
	}

	const Dictionary telem = srv->get_telemetry();
	summary_label->set_text(vformat(
			"Active Emitters: %d | Particles: %d / %d | CPU Sim: %.1f us | Collisions: %d | Sub-Spawns: %d | Mem: %.1f KB",
			int(telem["active_emitters"]),
			int(telem["active_particles"]),
			int(telem["total_capacity"]),
			double(telem["cpu_sim_us"]),
			int(telem["collision_events"]),
			int(telem["sub_emitter_spawns"]),
			double(int64_t(telem["memory_bytes"])) / 1024.0));

#ifdef MODULE_ASTRA_FIRE_ENABLED
	if (AstraFireServer *fs = AstraFireServer::get_singleton()) {
		const AstraFireTelemetry ft = fs->get_telemetry_pod();
		fire_summary_label->set_text(vformat(
				"AstraFire: Cells %d | Burning %d | Heating %d | Ext %d | FluidHits %d | Embers %d (%.1f us)",
				ft.total_cells, ft.burning_cells, ft.heating_cells, ft.extinguished_cells,
				ft.fluid_extinguish_hits + ft.fluid_fuel_ignitions, ft.ember_ignitions, ft.step_us));
	}
#endif

	const String query = search_box->get_text().strip_edges().to_lower();
	const uint32_t req_mask = uint32_t(behavior_filter->get_selected_id());
	const TypedArray<Dictionary> audits = srv->get_all_emitter_audits();
	for (int i = 0; i < audits.size(); ++i) {
		Dictionary a = audits[i];
		const String name = String(a["name"]).to_lower();
		if (!query.is_empty() && !name.contains(query)) {
			continue;
		}
		if (req_mask != 0 && (uint32_t(int64_t(a["behavior_mask"])) & req_mask) == 0) {
			continue;
		}
		_add_audit_card(a);
	}
}

AstraParticleAuditEditorPlugin::AstraParticleAuditEditorPlugin() {
	audit_panel = memnew(AstraParticleAuditPanel);
	EditorNode::get_singleton()->get_editor_main_screen()->get_control()->add_child(audit_panel);
	audit_panel->hide();
}

AstraParticleAuditEditorPlugin::~AstraParticleAuditEditorPlugin() {
}

void AstraParticleAuditEditorPlugin::make_visible(bool p_visible) {
	if (audit_panel) {
		audit_panel->set_visible(p_visible);
		if (p_visible) {
			audit_panel->refresh_audit();
		}
	}
}
