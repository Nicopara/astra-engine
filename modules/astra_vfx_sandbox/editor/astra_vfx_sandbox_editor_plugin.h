#pragma once

#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/text_edit.h"

class AstraVfxSandboxPanel : public VBoxContainer {
	GDCLASS(AstraVfxSandboxPanel, VBoxContainer);

private:
	LineEdit *bundle_path_edit = nullptr;
	LineEdit *cpp_source_edit = nullptr;
	LineEdit *output_dir_edit = nullptr;
	Button *compile_run_btn = nullptr;
	Button *reload_btn = nullptr;
	Button *bake_png_btn = nullptr;
	Button *bake_spirv_btn = nullptr;
	Button *refresh_btn = nullptr;
	Button *copy_mcp_btn = nullptr;
	Label *telemetry_label = nullptr;
	TextEdit *diagnostics_log = nullptr;

	void _on_compile_run_pressed();
	void _on_reload_pressed();
	void _on_bake_png_pressed();
	void _on_bake_spirv_pressed();
	void _on_refresh_pressed();
	void _on_copy_mcp_pressed();

protected:
	void _notification(int p_what);

public:
	AstraVfxSandboxPanel();
	void refresh_status();
};

class AstraVfxSandboxEditorPlugin : public EditorPlugin {
	GDCLASS(AstraVfxSandboxEditorPlugin, EditorPlugin);

private:
	AstraVfxSandboxPanel *panel = nullptr;

public:
	AstraVfxSandboxEditorPlugin();
	~AstraVfxSandboxEditorPlugin() override;

	String get_plugin_name() const override { return "VfxSandbox"; }
	bool has_main_screen() const override { return true; }
	void make_visible(bool p_visible) override;
};
