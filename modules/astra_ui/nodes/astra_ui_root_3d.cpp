#include "astra_ui_root_3d.h"

#include "../astra_ui_abi.h"

#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "scene/3d/camera_3d.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/rendering/rendering_server.h"

void AstraUIRoot3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_root_id"), &AstraUIRoot3D::get_root_id);
	ClassDB::bind_method(D_METHOD("get_root_panel_id"), &AstraUIRoot3D::get_root_panel_id);
	ClassDB::bind_method(D_METHOD("set_pixel_size", "size"), &AstraUIRoot3D::set_pixel_size);
	ClassDB::bind_method(D_METHOD("get_pixel_size"), &AstraUIRoot3D::get_pixel_size);
	ClassDB::bind_method(D_METHOD("set_quad_size", "size"), &AstraUIRoot3D::set_quad_size);
	ClassDB::bind_method(D_METHOD("get_quad_size"), &AstraUIRoot3D::get_quad_size);
	ClassDB::bind_method(D_METHOD("set_emission_strength", "strength"), &AstraUIRoot3D::set_emission_strength);
	ClassDB::bind_method(D_METHOD("get_emission_strength"), &AstraUIRoot3D::get_emission_strength);
	ClassDB::bind_method(D_METHOD("set_stylesheet", "css"), &AstraUIRoot3D::set_stylesheet);
	ClassDB::bind_method(D_METHOD("load_stylesheet", "path"), &AstraUIRoot3D::load_stylesheet);
	ClassDB::bind_method(D_METHOD("set_css_var", "name", "value"), &AstraUIRoot3D::set_css_var);
	ClassDB::bind_method(D_METHOD("set_debug_overlay", "enabled"), &AstraUIRoot3D::set_debug_overlay);
	ClassDB::bind_method(D_METHOD("feed_ray_move", "world_origin", "world_dir"), &AstraUIRoot3D::feed_ray_move);
	ClassDB::bind_method(D_METHOD("feed_ray_button", "world_origin", "world_dir", "button", "pressed"), &AstraUIRoot3D::feed_ray_button);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "pixel_size"), "set_pixel_size", "get_pixel_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "quad_size"), "set_quad_size", "get_quad_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_strength"), "set_emission_strength", "get_emission_strength");
}

AstraUIRoot3D::AstraUIRoot3D() {
	set_process(true);
	set_process_input(true);
	set_notify_transform(true);
}

AstraUIRoot3D::~AstraUIRoot3D() {
	_cleanup();
}

void AstraUIRoot3D::_cleanup() {
	if (root_id != 0) {
		astra_ui_destroy_root(root_id);
		root_id = 0;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs) {
		if (instance_rid.is_valid()) rs->free_rid(instance_rid);
		if (material_rid.is_valid()) rs->free_rid(material_rid);
		if (shader_rid.is_valid()) rs->free_rid(shader_rid);
		if (mesh_rid.is_valid()) rs->free_rid(mesh_rid);
		if (canvas_item_rid.is_valid()) rs->free_rid(canvas_item_rid);
		if (canvas_rid.is_valid()) rs->free_rid(canvas_rid);
		if (viewport_rid.is_valid()) rs->free_rid(viewport_rid);
	}
	instance_rid = RID();
	material_rid = RID();
	shader_rid = RID();
	mesh_rid = RID();
	canvas_item_rid = RID();
	canvas_rid = RID();
	viewport_rid = RID();
}

void AstraUIRoot3D::_update_mesh_vertices() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !mesh_rid.is_valid()) {
		return;
	}
	rs->mesh_clear(mesh_rid);
	float hw = quad_size.x * 0.5f;
	float hh = quad_size.y * 0.5f;

	Vector<Vector3> verts = {
		Vector3(-hw, -hh, 0.0f),
		Vector3(hw, -hh, 0.0f),
		Vector3(hw, hh, 0.0f),
		Vector3(-hw, hh, 0.0f),
	};
	Vector<Vector3> normals = {
		Vector3(0.0f, 0.0f, 1.0f),
		Vector3(0.0f, 0.0f, 1.0f),
		Vector3(0.0f, 0.0f, 1.0f),
		Vector3(0.0f, 0.0f, 1.0f),
	};
	Vector<Vector2> uvs = {
		Vector2(0.0f, 1.0f),
		Vector2(1.0f, 1.0f),
		Vector2(1.0f, 0.0f),
		Vector2(0.0f, 0.0f),
	};
	Vector<int32_t> indices = { 0, 1, 2, 0, 2, 3 };

	Array arrays;
	arrays.resize(RSE::ARRAY_MAX);
	arrays[RSE::ARRAY_VERTEX] = verts;
	arrays[RSE::ARRAY_NORMAL] = normals;
	arrays[RSE::ARRAY_TEX_UV] = uvs;
	arrays[RSE::ARRAY_INDEX] = indices;

	rs->mesh_add_surface_from_arrays(mesh_rid, RSE::PRIMITIVE_TRIANGLES, arrays);
	if (material_rid.is_valid()) {
		rs->mesh_surface_set_material(mesh_rid, 0, material_rid);
	}
}

void AstraUIRoot3D::_ensure_resources() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !is_inside_tree()) {
		return;
	}
	if (!viewport_rid.is_valid()) {
		viewport_rid = rs->viewport_create();
		rs->viewport_set_size(viewport_rid, MAX(1, pixel_size.x), MAX(1, pixel_size.y));
		rs->viewport_set_active(viewport_rid, true);
		rs->viewport_set_transparent_background(viewport_rid, true);
		rs->viewport_set_update_mode(viewport_rid, RSE::VIEWPORT_UPDATE_ALWAYS);
		rs->viewport_set_disable_3d(viewport_rid, true);

		canvas_rid = rs->canvas_create();
		rs->viewport_attach_canvas(viewport_rid, canvas_rid);

		canvas_item_rid = rs->canvas_item_create();
		rs->canvas_item_set_parent(canvas_item_rid, canvas_rid);

		root_id = astra_ui_create_root(canvas_item_rid.get_id());
		astra_ui_root_set_viewport_size(root_id, static_cast<float>(pixel_size.x), static_cast<float>(pixel_size.y));
	}
	if (!shader_rid.is_valid()) {
		shader_rid = rs->shader_create();
		rs->shader_set_code(shader_rid, R"(
shader_type spatial;
render_mode unshaded, cull_disabled, depth_draw_opaque;
uniform sampler2D ui_tex : source_color, filter_linear;
uniform float emission_strength = 0.35;
void fragment() {
	vec4 c = texture(ui_tex, UV);
	ALBEDO = c.rgb * (1.0 + emission_strength);
	ALPHA = c.a;
}
)");
		material_rid = rs->material_create();
		rs->material_set_shader(material_rid, shader_rid);
		rs->material_set_param(material_rid, "ui_tex", rs->viewport_get_texture(viewport_rid));
		rs->material_set_param(material_rid, "emission_strength", emission_strength);
	}
	if (!mesh_rid.is_valid()) {
		mesh_rid = rs->mesh_create();
		_update_mesh_vertices();
	}
	if (!instance_rid.is_valid() && get_world_3d().is_valid()) {
		instance_rid = rs->instance_create2(mesh_rid, get_world_3d()->get_scenario());
		rs->instance_set_transform(instance_rid, get_global_transform());
	}
}

void AstraUIRoot3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_ensure_resources();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_cleanup();
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			if (instance_rid.is_valid()) {
				if (RenderingServer *rs = RenderingServer::get_singleton()) {
					rs->instance_set_transform(instance_rid, get_global_transform());
				}
			}
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (instance_rid.is_valid()) {
				if (RenderingServer *rs = RenderingServer::get_singleton()) {
					rs->instance_set_visible(instance_rid, is_visible_in_tree());
				}
			}
		} break;
		case NOTIFICATION_PROCESS: {
			if (root_id != 0) {
				double dt = get_process_delta_time();
				astra_ui_root_step_and_render(root_id, static_cast<float>(dt));
			}
		} break;
	}
}

int64_t AstraUIRoot3D::get_root_panel_id() const {
	return root_id != 0 ? astra_ui_root_get_root_panel(root_id) : 0;
}

void AstraUIRoot3D::set_pixel_size(const Size2i &p_size) {
	pixel_size = Size2i(MAX(1, p_size.x), MAX(1, p_size.y));
	if (viewport_rid.is_valid()) {
		if (RenderingServer *rs = RenderingServer::get_singleton()) {
			rs->viewport_set_size(viewport_rid, pixel_size.x, pixel_size.y);
		}
	}
	if (root_id != 0) {
		astra_ui_root_set_viewport_size(root_id, static_cast<float>(pixel_size.x), static_cast<float>(pixel_size.y));
	}
}

void AstraUIRoot3D::set_quad_size(const Vector2 &p_size) {
	quad_size = Vector2(MAX(0.01f, p_size.x), MAX(0.01f, p_size.y));
	_update_mesh_vertices();
}

void AstraUIRoot3D::set_emission_strength(float p_strength) {
	emission_strength = p_strength;
	if (material_rid.is_valid()) {
		if (RenderingServer *rs = RenderingServer::get_singleton()) {
			rs->material_set_param(material_rid, "emission_strength", emission_strength);
		}
	}
}

void AstraUIRoot3D::set_stylesheet(const String &p_css) {
	if (root_id != 0) {
		CharString utf8 = p_css.utf8();
		astra_ui_root_set_stylesheet(root_id, utf8.get_data());
	}
}

void AstraUIRoot3D::load_stylesheet(const String &p_path) {
	stylesheet_path = p_path;
	if (FileAccess::exists(p_path)) {
		String css = FileAccess::get_file_as_string(p_path);
		set_stylesheet(css);
	}
}

void AstraUIRoot3D::set_css_var(const String &p_name, const String &p_value) {
	if (root_id != 0) {
		CharString n = p_name.utf8();
		CharString v = p_value.utf8();
		astra_ui_root_set_css_var(root_id, n.get_data(), v.get_data());
	}
}

void AstraUIRoot3D::set_debug_overlay(bool p_enabled) {
	if (root_id != 0) {
		astra_ui_root_set_debug(root_id, p_enabled ? 1 : 0);
	}
}

bool AstraUIRoot3D::_ray_to_ui(const Vector3 &p_world_orig, const Vector3 &p_world_dir, Vector2 &r_ui_pos) const {
	if (!is_inside_tree()) {
		return false;
	}
	Transform3D inv = get_global_transform().affine_inverse();
	Vector3 local_orig = inv.xform(p_world_orig);
	Vector3 local_dir = inv.basis.xform(p_world_dir);
	if (Math::abs(local_dir.z) < 1e-5f) {
		return false;
	}
	float t = -local_orig.z / local_dir.z;
	if (t <= 0.0f) {
		return false;
	}
	Vector3 hit = local_orig + local_dir * t;
	float hw = quad_size.x * 0.5f;
	float hh = quad_size.y * 0.5f;
	if (hit.x < -hw || hit.x > hw || hit.y < -hh || hit.y > hh) {
		return false;
	}
	float u = (hit.x / quad_size.x) + 0.5f;
	float v = 0.5f - (hit.y / quad_size.y);
	r_ui_pos = Vector2(u * static_cast<float>(pixel_size.x), v * static_cast<float>(pixel_size.y));
	return true;
}

bool AstraUIRoot3D::feed_ray_move(const Vector3 &p_world_orig, const Vector3 &p_world_dir) {
	Vector2 ui_pos;
	if (root_id != 0 && _ray_to_ui(p_world_orig, p_world_dir, ui_pos)) {
		astra_ui_root_feed_mouse_move(root_id, ui_pos.x, ui_pos.y, 0);
		return true;
	}
	return false;
}

bool AstraUIRoot3D::feed_ray_button(const Vector3 &p_world_orig, const Vector3 &p_world_dir, int32_t p_button, bool p_pressed) {
	Vector2 ui_pos;
	if (root_id != 0 && _ray_to_ui(p_world_orig, p_world_dir, ui_pos)) {
		astra_ui_root_feed_mouse_button(root_id, ui_pos.x, ui_pos.y, p_button, p_pressed ? 1 : 0, 0);
		return true;
	}
	return false;
}

void AstraUIRoot3D::input(const Ref<InputEvent> &p_event) {
	if (root_id == 0 || p_event.is_null() || !is_visible_in_tree()) {
		return;
	}
	Viewport *vp = get_viewport();
	Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
	if (!cam) {
		return;
	}

	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		Vector2 sp = mm->get_position();
		feed_ray_move(cam->project_ray_origin(sp), cam->project_ray_normal(sp));
		return;
	}

	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		Vector2 sp = mb->get_position();
		Vector2 ui_pos;
		if (_ray_to_ui(cam->project_ray_origin(sp), cam->project_ray_normal(sp), ui_pos)) {
			MouseButton btn = mb->get_button_index();
			if (btn == MouseButton::WHEEL_UP) {
				astra_ui_root_feed_mouse_wheel(root_id, ui_pos.x, ui_pos.y, 0.0f, mb->get_factor(), 0);
			} else if (btn == MouseButton::WHEEL_DOWN) {
				astra_ui_root_feed_mouse_wheel(root_id, ui_pos.x, ui_pos.y, 0.0f, -mb->get_factor(), 0);
			} else {
				astra_ui_root_feed_mouse_button(root_id, ui_pos.x, ui_pos.y, static_cast<int32_t>(btn), mb->is_pressed() ? 1 : 0, 0);
			}
		}
		return;
	}

	Ref<InputEventKey> key = p_event;
	if (key.is_valid()) {
		int32_t mods = 0;
		if (key->is_shift_pressed()) mods |= 1;
		if (key->is_ctrl_pressed() || key->is_command_or_control_autoremap()) mods |= 2;
		if (key->is_alt_pressed()) mods |= 4;
		if (key->is_meta_pressed()) mods |= 8;
		astra_ui_root_feed_key(root_id, static_cast<int32_t>(key->get_keycode()), static_cast<uint32_t>(key->get_unicode()), key->is_pressed() ? 1 : 0, mods);
	}
}
