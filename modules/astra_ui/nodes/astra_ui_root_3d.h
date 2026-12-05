#pragma once

#include "scene/3d/node_3d.h"

class AstraUIRoot3D : public Node3D {
	GDCLASS(AstraUIRoot3D, Node3D);

private:
	int64_t root_id = 0;
	Size2i pixel_size = Size2i(1280, 720);
	Vector2 quad_size = Vector2(2.0f, 1.125f);
	float emission_strength = 0.35f;
	String stylesheet_path;

	RID viewport_rid;
	RID canvas_rid;
	RID canvas_item_rid;
	RID mesh_rid;
	RID shader_rid;
	RID material_rid;
	RID instance_rid;

	void _cleanup();
	void _ensure_resources();
	void _update_mesh_vertices();
	bool _ray_to_ui(const Vector3 &p_world_orig, const Vector3 &p_world_dir, Vector2 &r_ui_pos) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	AstraUIRoot3D();
	~AstraUIRoot3D();

	int64_t get_root_id() const { return root_id; }
	int64_t get_root_panel_id() const;

	void set_pixel_size(const Size2i &p_size);
	Size2i get_pixel_size() const { return pixel_size; }

	void set_quad_size(const Vector2 &p_size);
	Vector2 get_quad_size() const { return quad_size; }

	void set_emission_strength(float p_strength);
	float get_emission_strength() const { return emission_strength; }

	void set_stylesheet(const String &p_css);
	void load_stylesheet(const String &p_path);
	void set_css_var(const String &p_name, const String &p_value);
	void set_debug_overlay(bool p_enabled);

	bool feed_ray_move(const Vector3 &p_world_orig, const Vector3 &p_world_dir);
	bool feed_ray_button(const Vector3 &p_world_orig, const Vector3 &p_world_dir, int32_t p_button, bool p_pressed);

	virtual void input(const Ref<InputEvent> &p_event) override;
};
