#pragma once

#include "scene/2d/node_2d.h"

class AstraUIRoot : public Node2D {
	GDCLASS(AstraUIRoot, Node2D);

private:
	int64_t root_id = 0;
	String stylesheet_path;
	uint64_t stylesheet_mtime = 0;
	bool hot_reload = false;
	double hot_reload_accum = 0.0;
	bool dedicated_hud_viewport = false;
	RID hud_viewport_rid;
	RID hud_canvas_rid;
	RID hud_canvas_item_rid;
	int8_t joy_axis_dir_x = 0;
	int8_t joy_axis_dir_y = 0;
	uint64_t custom_glass_material_rid = 0;
	uint64_t content_warp_material_rid = 0;
	bool water_cursor_enabled = false;
	int32_t water_cursor_quality = 2;

	void _cleanup_hud_viewport();
	void _ensure_hud_viewport(const Size2i &p_size);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	AstraUIRoot();
	~AstraUIRoot();

	int64_t get_root_id() const { return root_id; }
	int64_t get_root_panel_id() const;
	void set_stylesheet(const String &p_css);
	void load_stylesheet(const String &p_path);
	void set_hot_reload(bool p_enabled) { hot_reload = p_enabled; }
	bool is_hot_reload() const { return hot_reload; }
	void set_dedicated_hud_viewport(bool p_enabled);
	bool is_dedicated_hud_viewport() const { return dedicated_hud_viewport; }
	RID get_hud_texture_rid() const;
	bool save_snapshot(const String &p_png_path) const;
	void set_debug_overlay(bool p_enabled);
	void set_css_var(const String &p_name, const String &p_value);
	void clear_css_vars();
	void set_glass_material(const RID &p_material_rid);
	void set_content_warp_material(const RID &p_material_rid);
	void set_water_cursor_enabled(bool p_enabled);
	bool is_water_cursor_enabled() const { return water_cursor_enabled; }
	void set_water_cursor_quality(int32_t p_quality);
	int32_t get_water_cursor_quality() const { return water_cursor_quality; }
	int64_t get_hovered_panel_id() const;
	String get_hovered_cursor() const;
	String get_hovered_prompt() const;

	virtual void input(const Ref<InputEvent> &p_event) override;
};
