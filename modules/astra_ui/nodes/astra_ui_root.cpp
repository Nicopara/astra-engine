#include "astra_ui_root.h"

#include "../astra_ui_abi.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

void AstraUIRoot::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_root_id"), &AstraUIRoot::get_root_id);
	ClassDB::bind_method(D_METHOD("get_root_panel_id"), &AstraUIRoot::get_root_panel_id);
	ClassDB::bind_method(D_METHOD("set_stylesheet", "css"), &AstraUIRoot::set_stylesheet);
	ClassDB::bind_method(D_METHOD("load_stylesheet", "path"), &AstraUIRoot::load_stylesheet);
	ClassDB::bind_method(D_METHOD("set_hot_reload", "enabled"), &AstraUIRoot::set_hot_reload);
	ClassDB::bind_method(D_METHOD("is_hot_reload"), &AstraUIRoot::is_hot_reload);
	ClassDB::bind_method(D_METHOD("set_dedicated_hud_viewport", "enabled"), &AstraUIRoot::set_dedicated_hud_viewport);
	ClassDB::bind_method(D_METHOD("is_dedicated_hud_viewport"), &AstraUIRoot::is_dedicated_hud_viewport);
	ClassDB::bind_method(D_METHOD("get_hud_texture_rid"), &AstraUIRoot::get_hud_texture_rid);
	ClassDB::bind_method(D_METHOD("save_snapshot", "png_path"), &AstraUIRoot::save_snapshot);
	ClassDB::bind_method(D_METHOD("set_debug_overlay", "enabled"), &AstraUIRoot::set_debug_overlay);
	ClassDB::bind_method(D_METHOD("set_css_var", "name", "value"), &AstraUIRoot::set_css_var);
	ClassDB::bind_method(D_METHOD("clear_css_vars"), &AstraUIRoot::clear_css_vars);
	ClassDB::bind_method(D_METHOD("set_glass_material", "material_rid"), &AstraUIRoot::set_glass_material);
	ClassDB::bind_method(D_METHOD("set_content_warp_material", "material_rid"), &AstraUIRoot::set_content_warp_material);
	ClassDB::bind_method(D_METHOD("set_water_cursor_enabled", "enabled"), &AstraUIRoot::set_water_cursor_enabled);
	ClassDB::bind_method(D_METHOD("is_water_cursor_enabled"), &AstraUIRoot::is_water_cursor_enabled);
	ClassDB::bind_method(D_METHOD("set_water_cursor_quality", "quality"), &AstraUIRoot::set_water_cursor_quality);
	ClassDB::bind_method(D_METHOD("get_water_cursor_quality"), &AstraUIRoot::get_water_cursor_quality);
	ClassDB::bind_method(D_METHOD("get_hovered_panel_id"), &AstraUIRoot::get_hovered_panel_id);
	ClassDB::bind_method(D_METHOD("get_hovered_cursor"), &AstraUIRoot::get_hovered_cursor);
	ClassDB::bind_method(D_METHOD("get_hovered_prompt"), &AstraUIRoot::get_hovered_prompt);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "water_cursor_enabled"), "set_water_cursor_enabled", "is_water_cursor_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "water_cursor_quality", PROPERTY_HINT_RANGE, "0,3,1"), "set_water_cursor_quality", "get_water_cursor_quality");
}

AstraUIRoot::AstraUIRoot() {
	set_process(true);
	set_process_input(true);
}

AstraUIRoot::~AstraUIRoot() {
	if (root_id != 0) {
		astra_ui_destroy_root(root_id);
		root_id = 0;
	}
	_cleanup_hud_viewport();
}

void AstraUIRoot::_cleanup_hud_viewport() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	if (hud_canvas_item_rid.is_valid()) {
		rs->free_rid(hud_canvas_item_rid);
		hud_canvas_item_rid = RID();
	}
	if (hud_canvas_rid.is_valid()) {
		rs->free_rid(hud_canvas_rid);
		hud_canvas_rid = RID();
	}
	if (hud_viewport_rid.is_valid()) {
		rs->free_rid(hud_viewport_rid);
		hud_viewport_rid = RID();
	}
}

void AstraUIRoot::_ensure_hud_viewport(const Size2i &p_size) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	Size2i sz(MAX(1, p_size.x), MAX(1, p_size.y));
	if (!hud_viewport_rid.is_valid()) {
		hud_viewport_rid = rs->viewport_create();
		rs->viewport_set_disable_3d(hud_viewport_rid, true);
		rs->viewport_set_transparent_background(hud_viewport_rid, true);
		rs->viewport_set_frame_generation(hud_viewport_rid, false);
		rs->viewport_set_active(hud_viewport_rid, true);
		rs->viewport_set_update_mode(hud_viewport_rid, RSE::VIEWPORT_UPDATE_ALWAYS);

		hud_canvas_rid = rs->canvas_create();
		rs->viewport_attach_canvas(hud_viewport_rid, hud_canvas_rid);

		hud_canvas_item_rid = rs->canvas_item_create();
		rs->canvas_item_set_parent(hud_canvas_item_rid, hud_canvas_rid);
	}
	rs->viewport_set_size(hud_viewport_rid, sz.x, sz.y);
}

void AstraUIRoot::set_dedicated_hud_viewport(bool p_enabled) {
	if (dedicated_hud_viewport == p_enabled) {
		return;
	}
	dedicated_hud_viewport = p_enabled;
	if (!dedicated_hud_viewport) {
		_cleanup_hud_viewport();
	}
	if (root_id != 0) {
		astra_ui_destroy_root(root_id);
		root_id = 0;
	}
	if (is_inside_tree()) {
		Size2 sz(1280.0f, 720.0f);
		if (Viewport *vp = get_viewport()) {
			sz = vp->get_visible_rect().size;
		}
		if (dedicated_hud_viewport) {
			_ensure_hud_viewport(Size2i(static_cast<int>(sz.x), static_cast<int>(sz.y)));
			root_id = astra_ui_create_root(hud_canvas_item_rid.get_id());
		} else {
			root_id = astra_ui_create_root(get_canvas_item().get_id());
		}
		astra_ui_root_set_viewport_size(root_id, sz.x, sz.y);
		if (custom_glass_material_rid != 0) {
			astra_ui_root_set_glass_material(root_id, custom_glass_material_rid);
		}
		if (content_warp_material_rid != 0) {
			astra_ui_root_set_content_warp_material(root_id, content_warp_material_rid);
		}
	}
}

RID AstraUIRoot::get_hud_texture_rid() const {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !hud_viewport_rid.is_valid()) {
		return RID();
	}
	return rs->viewport_get_texture(hud_viewport_rid);
}

bool AstraUIRoot::save_snapshot(const String &p_png_path) const {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || p_png_path.is_empty()) {
		return false;
	}
	RID tex_rid;
	if (dedicated_hud_viewport && hud_viewport_rid.is_valid()) {
		tex_rid = rs->viewport_get_texture(hud_viewport_rid);
	} else if (Viewport *vp = get_viewport()) {
		tex_rid = rs->viewport_get_texture(vp->get_viewport_rid());
	}
	if (!tex_rid.is_valid()) {
		return false;
	}
	Ref<Image> img = rs->texture_2d_get(tex_rid);
	if (img.is_null() || img->is_empty()) {
		return false;
	}
	return img->save_png(p_png_path) == OK;
}

void AstraUIRoot::set_debug_overlay(bool p_enabled) {
	if (root_id != 0) {
		astra_ui_root_set_debug(root_id, p_enabled ? 1 : 0);
	}
}

void AstraUIRoot::set_css_var(const String &p_name, const String &p_value) {
	if (root_id != 0) {
		CharString n = p_name.utf8();
		CharString v = p_value.utf8();
		astra_ui_root_set_css_var(root_id, n.get_data(), v.get_data());
	}
}

void AstraUIRoot::clear_css_vars() {
	if (root_id != 0) {
		astra_ui_root_clear_css_vars(root_id);
	}
}

void AstraUIRoot::set_glass_material(const RID &p_material_rid) {
	custom_glass_material_rid = p_material_rid.is_valid() ? p_material_rid.get_id() : 0;
	if (root_id != 0) {
		astra_ui_root_set_glass_material(root_id, custom_glass_material_rid);
	}
}

void AstraUIRoot::set_content_warp_material(const RID &p_material_rid) {
	content_warp_material_rid = p_material_rid.is_valid() ? p_material_rid.get_id() : 0;
	if (root_id != 0) {
		astra_ui_root_set_content_warp_material(root_id, content_warp_material_rid);
	}
}

int64_t AstraUIRoot::get_root_panel_id() const {
	return root_id != 0 ? astra_ui_root_get_root_panel(root_id) : 0;
}

void AstraUIRoot::set_stylesheet(const String &p_css) {
	if (root_id != 0) {
		astra_ui_root_set_stylesheet(root_id, p_css.utf8().get_data());
	}
}

void AstraUIRoot::load_stylesheet(const String &p_path) {
	stylesheet_path = p_path;
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return;
	}
	stylesheet_mtime = FileAccess::get_modified_time(p_path);
	String css = FileAccess::get_file_as_string(p_path);
	set_stylesheet(css);
}

void AstraUIRoot::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			Size2 sz(1280.0f, 720.0f);
			if (Viewport *vp = get_viewport()) {
				sz = vp->get_visible_rect().size;
			}
			if (root_id == 0) {
				if (dedicated_hud_viewport) {
					_ensure_hud_viewport(Size2i(static_cast<int>(sz.x), static_cast<int>(sz.y)));
					root_id = astra_ui_create_root(hud_canvas_item_rid.get_id());
				} else {
					root_id = astra_ui_create_root(get_canvas_item().get_id());
				}
			}
			astra_ui_root_set_viewport_size(root_id, sz.x, sz.y);
			if (custom_glass_material_rid != 0) {
				astra_ui_root_set_glass_material(root_id, custom_glass_material_rid);
			}
			if (content_warp_material_rid != 0) {
				astra_ui_root_set_content_warp_material(root_id, content_warp_material_rid);
			}
			if (water_cursor_enabled) {
				astra_ui_root_set_water_cursor_enabled(root_id, 1);
				astra_ui_root_set_water_cursor_quality(root_id, water_cursor_quality);
				if (Input::get_singleton()) {
					Input::get_singleton()->set_mouse_mode(InputClassEnums::MOUSE_MODE_HIDDEN);
				}
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (water_cursor_enabled && Input::get_singleton()) {
				Input::get_singleton()->set_mouse_mode(InputClassEnums::MOUSE_MODE_VISIBLE);
			}
			if (root_id != 0) {
				astra_ui_destroy_root(root_id);
				root_id = 0;
			}
			_cleanup_hud_viewport();
		} break;
		case NOTIFICATION_PROCESS: {
			if (root_id != 0) {
				double dt = get_process_delta_time();
				if (hot_reload && !stylesheet_path.is_empty()) {
					hot_reload_accum += dt;
					if (hot_reload_accum >= 0.25) {
						hot_reload_accum = 0.0;
						uint64_t mtime = FileAccess::get_modified_time(stylesheet_path);
						if (mtime != 0 && mtime != stylesheet_mtime) {
							stylesheet_mtime = mtime;
							set_stylesheet(FileAccess::get_file_as_string(stylesheet_path));
						}
					}
				}
				if (Viewport *vp = get_viewport()) {
					Size2 sz = vp->get_visible_rect().size;
					if (dedicated_hud_viewport) {
						_ensure_hud_viewport(Size2i(static_cast<int>(sz.x), static_cast<int>(sz.y)));
					}
					astra_ui_root_set_viewport_size(root_id, sz.x, sz.y);
				}
				astra_ui_root_step_and_render(root_id, static_cast<float>(dt));
				if (dedicated_hud_viewport && hud_viewport_rid.is_valid()) {
					if (RenderingServer *rs = RenderingServer::get_singleton()) {
						RID tex = rs->viewport_get_texture(hud_viewport_rid);
						if (tex.is_valid()) {
							rs->canvas_item_clear(get_canvas_item());
							Size2 sz(1280.0f, 720.0f);
							if (Viewport *vp = get_viewport()) {
								sz = vp->get_visible_rect().size;
							}
							rs->canvas_item_add_texture_rect(get_canvas_item(), Rect2(Vector2(), sz), tex);
						}
					}
				}
			}
		} break;
	}
}

void AstraUIRoot::input(const Ref<InputEvent> &p_event) {
	if (root_id == 0 || p_event.is_null()) {
		return;
	}

	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		Vector2 pos = mm->get_position();
		astra_ui_root_feed_mouse_move(root_id, pos.x, pos.y, 0);
		return;
	}

	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		Vector2 pos = mb->get_position();
		MouseButton btn = mb->get_button_index();
		if (btn == MouseButton::WHEEL_UP) {
			astra_ui_root_feed_mouse_wheel(root_id, pos.x, pos.y, 0.0f, mb->get_factor(), 0);
		} else if (btn == MouseButton::WHEEL_DOWN) {
			astra_ui_root_feed_mouse_wheel(root_id, pos.x, pos.y, 0.0f, -mb->get_factor(), 0);
		} else if (btn == MouseButton::WHEEL_LEFT) {
			astra_ui_root_feed_mouse_wheel(root_id, pos.x, pos.y, mb->get_factor(), 0.0f, 0);
		} else if (btn == MouseButton::WHEEL_RIGHT) {
			astra_ui_root_feed_mouse_wheel(root_id, pos.x, pos.y, -mb->get_factor(), 0.0f, 0);
		} else {
			astra_ui_root_feed_mouse_button(root_id, pos.x, pos.y, static_cast<int32_t>(btn), mb->is_pressed() ? 1 : 0, 0);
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
		return;
	}

	Ref<InputEventJoypadButton> jb = p_event;
	if (jb.is_valid()) {
		int32_t mapped_key = 0;
		int32_t mods = 0;
		switch (jb->get_button_index()) {
			case JoyButton::DPAD_LEFT: mapped_key = static_cast<int32_t>(Key::LEFT); break;
			case JoyButton::DPAD_UP: mapped_key = static_cast<int32_t>(Key::UP); break;
			case JoyButton::DPAD_RIGHT: mapped_key = static_cast<int32_t>(Key::RIGHT); break;
			case JoyButton::DPAD_DOWN: mapped_key = static_cast<int32_t>(Key::DOWN); break;
			case JoyButton::A: mapped_key = static_cast<int32_t>(Key::ENTER); break;
			case JoyButton::B: mapped_key = static_cast<int32_t>(Key::ESCAPE); break;
			case JoyButton::LEFT_SHOULDER:
				mapped_key = static_cast<int32_t>(Key::TAB);
				mods = 1;
				break;
			case JoyButton::RIGHT_SHOULDER:
				mapped_key = static_cast<int32_t>(Key::TAB);
				break;
			default: break;
		}
		if (mapped_key != 0) {
			astra_ui_root_feed_key(root_id, mapped_key, 0, jb->is_pressed() ? 1 : 0, mods);
		}
		return;
	}

	Ref<InputEventJoypadMotion> jm = p_event;
	if (jm.is_valid()) {
		const float deadzone = 0.55f;
		if (jm->get_axis() == JoyAxis::LEFT_X) {
			float v = jm->get_axis_value();
			int8_t dir = (v > deadzone) ? 1 : ((v < -deadzone) ? -1 : 0);
			if (dir != joy_axis_dir_x) {
				joy_axis_dir_x = dir;
				if (dir != 0) {
					astra_ui_root_feed_key(root_id, static_cast<int32_t>(dir > 0 ? Key::RIGHT : Key::LEFT), 0, 1, 0);
				}
			}
		} else if (jm->get_axis() == JoyAxis::LEFT_Y) {
			float v = jm->get_axis_value();
			int8_t dir = (v > deadzone) ? 1 : ((v < -deadzone) ? -1 : 0);
			if (dir != joy_axis_dir_y) {
				joy_axis_dir_y = dir;
				if (dir != 0) {
					astra_ui_root_feed_key(root_id, static_cast<int32_t>(dir > 0 ? Key::DOWN : Key::UP), 0, 1, 0);
				}
			}
		}
	}
}

void AstraUIRoot::set_water_cursor_enabled(bool p_enabled) {
	water_cursor_enabled = p_enabled;
	if (root_id != 0) {
		astra_ui_root_set_water_cursor_enabled(root_id, p_enabled ? 1 : 0);
	}
	if (is_inside_tree() && Input::get_singleton()) {
		Input::get_singleton()->set_mouse_mode(p_enabled ? InputClassEnums::MOUSE_MODE_HIDDEN : InputClassEnums::MOUSE_MODE_VISIBLE);
	}
}

void AstraUIRoot::set_water_cursor_quality(int32_t p_quality) {
	water_cursor_quality = CLAMP(p_quality, 0, 3);
	if (root_id != 0) {
		astra_ui_root_set_water_cursor_quality(root_id, water_cursor_quality);
	}
}

int64_t AstraUIRoot::get_hovered_panel_id() const {
	return root_id != 0 ? astra_ui_root_get_hovered_panel(root_id) : 0;
}

String AstraUIRoot::get_hovered_cursor() const {
	if (root_id == 0) {
		return "default";
	}
	char buf[64] = {};
	astra_ui_root_get_hovered_cursor(root_id, buf, sizeof(buf));
	return String::utf8(buf);
}

String AstraUIRoot::get_hovered_prompt() const {
	if (root_id == 0) {
		return String();
	}
	char buf[256] = {};
	astra_ui_root_get_hovered_prompt(root_id, buf, sizeof(buf));
	return String::utf8(buf);
}
