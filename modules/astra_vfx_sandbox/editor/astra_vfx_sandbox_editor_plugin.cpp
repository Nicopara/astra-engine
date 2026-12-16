#include "astra_vfx_sandbox_editor_plugin.h"

#include "../astra_vfx_baker.h"
#include "../astra_vfx_bundle.h"
#include "../astra_vfx_sandbox_server.h"

#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/editor_main_screen.h"
#include "editor/editor_node.h"
#include "scene/gui/separator.h"
#include "servers/display/display_server.h"

AstraVfxSandboxPanel::AstraVfxSandboxPanel() {
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_h_size_flags(SIZE_EXPAND_FILL);

	HBoxContainer *path_row = memnew(HBoxContainer);
	path_row->set_h_size_flags(SIZE_EXPAND_FILL);
	add_child(path_row);

	bundle_path_edit = memnew(LineEdit);
	bundle_path_edit->set_placeholder("Bundle path (.astravfx.json)...");
	bundle_path_edit->set_text("res://modules/astra_vfx_sandbox/sdk/examples/arc_slash/effect.astravfx.json");
	bundle_path_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	path_row->add_child(bundle_path_edit);

	cpp_source_edit = memnew(LineEdit);
	cpp_source_edit->set_placeholder("C++ sandbox dir (with main.cpp)...");
	cpp_source_edit->set_text("res://modules/astra_vfx_sandbox/sdk/examples/arc_slash");
	cpp_source_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	path_row->add_child(cpp_source_edit);

	output_dir_edit = memnew(LineEdit);
	output_dir_edit->set_placeholder("Output dir (user://vfx_bake)...");
	output_dir_edit->set_text("user://vfx_sandbox_out");
	output_dir_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	path_row->add_child(output_dir_edit);

	HBoxContainer *actions = memnew(HBoxContainer);
	actions->set_h_size_flags(SIZE_EXPAND_FILL);
	add_child(actions);

	compile_run_btn = memnew(Button);
	compile_run_btn->set_text("Compile & Run Headless C++");
	compile_run_btn->connect("pressed", callable_mp(this, &AstraVfxSandboxPanel::_on_compile_run_pressed));
	actions->add_child(compile_run_btn);

	reload_btn = memnew(Button);
	reload_btn->set_text("Hot-Reload Live Bundle");
	reload_btn->connect("pressed", callable_mp(this, &AstraVfxSandboxPanel::_on_reload_pressed));
	actions->add_child(reload_btn);

	bake_png_btn = memnew(Button);
	bake_png_btn->set_text("Bake Flipbook (PNG)");
	bake_png_btn->connect("pressed", callable_mp(this, &AstraVfxSandboxPanel::_on_bake_png_pressed));
	actions->add_child(bake_png_btn);

	bake_spirv_btn = memnew(Button);
	bake_spirv_btn->set_text("Bake SPIR-V Cache");
	bake_spirv_btn->connect("pressed", callable_mp(this, &AstraVfxSandboxPanel::_on_bake_spirv_pressed));
	actions->add_child(bake_spirv_btn);

	refresh_btn = memnew(Button);
	refresh_btn->set_text("Refresh Telemetry");
	refresh_btn->connect("pressed", callable_mp(this, &AstraVfxSandboxPanel::_on_refresh_pressed));
	actions->add_child(refresh_btn);

	copy_mcp_btn = memnew(Button);
	copy_mcp_btn->set_text("Copy MCP Pipeline JSON");
	copy_mcp_btn->connect("pressed", callable_mp(this, &AstraVfxSandboxPanel::_on_copy_mcp_pressed));
	actions->add_child(copy_mcp_btn);

	telemetry_label = memnew(Label);
	telemetry_label->set_text("AstraVfxSandbox: ready.");
	add_child(telemetry_label);

	add_child(memnew(HSeparator));

	diagnostics_log = memnew(TextEdit);
	diagnostics_log->set_editable(false);
	diagnostics_log->set_v_size_flags(SIZE_EXPAND_FILL);
	diagnostics_log->set_h_size_flags(SIZE_EXPAND_FILL);
	diagnostics_log->set_text("Headless C++ compiler & RenderingDevice shader diagnostics will appear here.\n");
	add_child(diagnostics_log);
}

void AstraVfxSandboxPanel::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		refresh_status();
	}
}

void AstraVfxSandboxPanel::_on_compile_run_pressed() {
	Dictionary cfg;
	cfg["frame_count"] = 16;
	cfg["width"] = 256;
	cfg["height"] = 256;
	cfg["cols"] = 4;
	cfg["rows"] = 4;
	const Dictionary res = AstraVfxBaker::compile_and_run_cpp_sandbox(cpp_source_edit->get_text(), output_dir_edit->get_text(), cfg);
	diagnostics_log->set_text(JSON::stringify(res, "  ", false, true));
	refresh_status();
}

void AstraVfxSandboxPanel::_on_reload_pressed() {
	AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton();
	if (!srv) {
		diagnostics_log->set_text("AstraVfxSandboxServer singleton unavailable.");
		return;
	}
	const Error err = srv->reload_bundle(bundle_path_edit->get_text());
	diagnostics_log->set_text(vformat("Reload '%s' -> err=%d (%s)", bundle_path_edit->get_text(), int(err), err == OK ? "OK" : "FAILED"));
	refresh_status();
}

void AstraVfxSandboxPanel::_on_bake_png_pressed() {
	const String bundle_path = bundle_path_edit->get_text();
	Ref<AstraVfxBundle> bundle = ResourceLoader::load(bundle_path, "AstraVfxBundle");
	if (bundle.is_null()) {
		bundle.instantiate();
		if (bundle->load_from_json_file(bundle_path) != OK) {
			diagnostics_log->set_text(vformat("Failed to load bundle '%s'.", bundle_path));
			return;
		}
	}
	const String out_png = output_dir_edit->get_text().path_join(bundle->get_effect_name() + "_flipbook.png");
	const Dictionary res = AstraVfxBaker::bake_bundle_flipbook(bundle, out_png);
	diagnostics_log->set_text(JSON::stringify(res, "  ", false, true));
	refresh_status();
}

void AstraVfxSandboxPanel::_on_bake_spirv_pressed() {
	const String bundle_path = bundle_path_edit->get_text();
	Ref<AstraVfxBundle> bundle = ResourceLoader::load(bundle_path, "AstraVfxBundle");
	if (bundle.is_null()) {
		bundle.instantiate();
		if (bundle->load_from_json_file(bundle_path) != OK) {
			diagnostics_log->set_text(vformat("Failed to load bundle '%s'.", bundle_path));
			return;
		}
	}
	const Dictionary res = AstraVfxBaker::bake_bundle_spirv_cache(bundle, bundle_path);
	diagnostics_log->set_text(JSON::stringify(res, "  ", false, true));
	refresh_status();
}

void AstraVfxSandboxPanel::_on_refresh_pressed() {
	refresh_status();
}

void AstraVfxSandboxPanel::_on_copy_mcp_pressed() {
	const String pipeline =
			"{\"tool\":\"arch_execute\",\"arguments\":{\"steps\":["
			"{\"id\":\"cpp\",\"op\":\"vfx_sandbox_run_cpp\",\"args\":{\"sourceDir\":\"res://modules/astra_vfx_sandbox/sdk/examples/arc_slash\",\"outputDir\":\"user://vfx_sandbox_out\"}},"
			"{\"id\":\"reload\",\"op\":\"vfx_sandbox_reload_bundle\",\"args\":{\"path\":\"res://modules/astra_vfx_sandbox/sdk/examples/arc_slash/effect.astravfx.json\"}},"
			"{\"id\":\"telem\",\"op\":\"vfx_sandbox_get_telemetry\"}"
			"]}}";
	if (DisplayServer::get_singleton()) {
		DisplayServer::get_singleton()->clipboard_set(pipeline);
	}
	diagnostics_log->set_text("Copied MCP 2.0 VFX Sandbox pipeline JSON to clipboard.\n" + pipeline);
}

void AstraVfxSandboxPanel::refresh_status() {
	AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton();
	if (!srv) {
		telemetry_label->set_text("AstraVfxSandboxServer unavailable.");
		return;
	}
	const Dictionary t = srv->get_telemetry();
	telemetry_label->set_text(vformat(
			"Instances: %d | Fallback: %d | Compiled Bundles: %d | Dispatches: %d | Reloads: %d | Bakes: %d | Render: %.1f us | Last Compile: %.1f ms | VRAM: %.1f KB",
			int(t["active_instances"]),
			int(t["fallback_instances"]),
			int(t["compiled_bundles"]),
			int(t["gpu_dispatch_count"]),
			int(t["reload_count"]),
			int(t["bake_count"]),
			double(t["render_cpu_us"]),
			double(t["last_compile_ms"]),
			double(int64_t(t["vram_bytes"])) / 1024.0));
}

AstraVfxSandboxEditorPlugin::AstraVfxSandboxEditorPlugin() {
	panel = memnew(AstraVfxSandboxPanel);
	EditorNode::get_singleton()->get_editor_main_screen()->get_control()->add_child(panel);
	panel->hide();
}

AstraVfxSandboxEditorPlugin::~AstraVfxSandboxEditorPlugin() {
}

void AstraVfxSandboxEditorPlugin::make_visible(bool p_visible) {
	if (panel) {
		panel->set_visible(p_visible);
		if (p_visible) {
			panel->refresh_status();
		}
	}
}
