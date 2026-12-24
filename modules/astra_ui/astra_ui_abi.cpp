#include "astra_ui_abi.h"

#include "core/astra_ui_panel.h"
#include "render/astra_ui_renderer.h"
#ifdef TESTS_ENABLED
#include "tests/astra_ui_frame_probe.h"
#endif

#include "core/templates/hash_map.h"
#include "scene/resources/font.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"
#include "servers/display/display_server.h"

#include <algorithm>
#include <cstring>

namespace {

HashMap<int64_t, AstraUIRootState *> g_roots;
int64_t g_next_root_id = 1;

AstraUIRootState *find_root(int64_t p_root_id) {
	HashMap<int64_t, AstraUIRootState *>::Iterator it = g_roots.find(p_root_id);
	return it ? it->value : nullptr;
}

// Roots can share a canvas, so a text group in one affects what glass in another has to do.
bool others_show_text_groups(const AstraUIRootState *p_state) {
	for (const KeyValue<int64_t, AstraUIRootState *> &kv : g_roots) {
		if (kv.value != p_state && kv.value->shows_text_groups) {
			return true;
		}
	}
	return false;
}

void repaint_others(const AstraUIRootState *p_state) {
	for (KeyValue<int64_t, AstraUIRootState *> &kv : g_roots) {
		if (kv.value != p_state) {
			kv.value->paint_dirty = true;
		}
	}
}

} // namespace

int32_t ASTRA_UI_CALL astra_ui_abi_version(void) {
	return ASTRA_UI_ABI_VERSION;
}

void ASTRA_UI_CALL astra_ui_style_default(AstraUIStyle *out_style) {
	if (!out_style) {
		return;
	}
	std::memset(out_style, 0, sizeof(AstraUIStyle));
	out_style->display = ASTRA_UI_DISPLAY_FLEX;
	out_style->position_type = ASTRA_UI_POSITION_RELATIVE;
	out_style->flex_direction = ASTRA_UI_FLEX_COLUMN;
	out_style->flex_wrap = ASTRA_UI_WRAP_NONE;
	out_style->justify_content = ASTRA_UI_JUSTIFY_FLEX_START;
	out_style->align_items = ASTRA_UI_ALIGN_STRETCH;
	out_style->align_self = ASTRA_UI_ALIGN_AUTO;
	out_style->align_content = ASTRA_UI_ALIGN_FLEX_START;

	out_style->flex_grow = 0.0f;
	out_style->flex_shrink = 1.0f;
	out_style->flex_basis = { 0.0f, ASTRA_UI_UNIT_AUTO };

	out_style->width = { 0.0f, ASTRA_UI_UNIT_AUTO };
	out_style->height = { 0.0f, ASTRA_UI_UNIT_AUTO };
	out_style->min_width = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };
	out_style->min_height = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };
	out_style->max_width = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };
	out_style->max_height = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };

	out_style->left = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };
	out_style->top = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };
	out_style->right = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };
	out_style->bottom = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };

	for (int i = 0; i < 4; ++i) {
		out_style->margin[i] = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };
		out_style->padding[i] = { 0.0f, ASTRA_UI_UNIT_UNDEFINED };
	}

	out_style->opacity = 1.0f;
	out_style->overflow = ASTRA_UI_OVERFLOW_VISIBLE;
	out_style->pointer_events = ASTRA_UI_POINTER_AUTO;
	out_style->text_color = { 1.0f, 1.0f, 1.0f, 1.0f };
	out_style->font_size = 16.0f;
	out_style->text_align = ASTRA_UI_TEXT_LEFT;
	out_style->transform_scale = 1.0f;
	out_style->font_weight = 400;
}

int64_t ASTRA_UI_CALL astra_ui_create_root(uint64_t canvas_item_rid_id) {
	int64_t id = g_next_root_id++;
	AstraUIRootState *state = memnew(AstraUIRootState(canvas_item_rid_id));
	g_roots.insert(id, state);
	return id;
}

void ASTRA_UI_CALL astra_ui_destroy_root(int64_t root_id) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return;
	}
	if (state->shows_text_groups) {
		repaint_others(state);
	}
	g_roots.erase(root_id);
	memdelete(state);
}

void ASTRA_UI_CALL astra_ui_root_set_viewport_size(int64_t root_id, float width, float height) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return;
	}
	if (state->viewport_width == width && state->viewport_height == height) {
		return;
	}
	state->viewport_width = std::max(1.0f, width);
	state->viewport_height = std::max(1.0f, height);
	for (KeyValue<int64_t, AstraUIPanel *> &kv : state->panels) {
		if (kv.value && kv.key != state->root_panel_id) {
			if (!kv.value->has_inline_style) kv.value->dirty_style = true;
			else state->set_style(kv.key, kv.value->style);
		}
	}
	state->layout_dirty = true;
	state->paint_dirty = true;
	if (AstraUIPanel *root_panel = state->get_panel(state->root_panel_id)) {
		AstraUIStyle s = root_panel->style;
		s.width = { state->viewport_width, ASTRA_UI_UNIT_PX };
		s.height = { state->viewport_height, ASTRA_UI_UNIT_PX };
		state->set_style(state->root_panel_id, s);
	}
}

int64_t ASTRA_UI_CALL astra_ui_root_get_root_panel(int64_t root_id) {
	AstraUIRootState *state = find_root(root_id);
	return state ? state->root_panel_id : 0;
}

int64_t ASTRA_UI_CALL astra_ui_create_panel(int64_t root_id) {
	AstraUIRootState *state = find_root(root_id);
	return state ? state->create_panel() : 0;
}

void ASTRA_UI_CALL astra_ui_destroy_panel(int64_t root_id, int64_t panel_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->destroy_panel(panel_id);
	}
}

void ASTRA_UI_CALL astra_ui_panel_append_child(int64_t root_id, int64_t parent_id, int64_t child_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->append_child(parent_id, child_id);
	}
}

void ASTRA_UI_CALL astra_ui_panel_insert_child(int64_t root_id, int64_t parent_id, int64_t child_id, int32_t index) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->insert_child(parent_id, child_id, index);
	}
}

void ASTRA_UI_CALL astra_ui_panel_remove_child(int64_t root_id, int64_t parent_id, int64_t child_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->remove_child(parent_id, child_id);
	}
}

void ASTRA_UI_CALL astra_ui_root_set_stylesheet(int64_t root_id, const char *utf8_css) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_stylesheet(utf8_css ? String::utf8(utf8_css) : String());
	}
}

void ASTRA_UI_CALL astra_ui_root_set_debug(int64_t root_id, int32_t enabled) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->debug_overlay = (enabled != 0);
		state->paint_dirty = true;
	}
}

void ASTRA_UI_CALL astra_ui_root_set_css_var(int64_t root_id, const char *utf8_name, const char *utf8_value) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_css_var(utf8_name ? String::utf8(utf8_name) : String(), utf8_value ? String::utf8(utf8_value) : String());
	}
}

void ASTRA_UI_CALL astra_ui_root_clear_css_vars(int64_t root_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->clear_css_vars();
	}
}

void ASTRA_UI_CALL astra_ui_root_set_glass_material(int64_t root_id, uint64_t material_rid_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_glass_material(material_rid_id);
	}
}

void ASTRA_UI_CALL astra_ui_root_set_content_warp_material(int64_t root_id, uint64_t material_rid_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_content_warp_material(material_rid_id);
	}
}

void ASTRA_UI_CALL astra_ui_root_focus_panel(int64_t root_id, int64_t panel_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_focused_panel(panel_id);
	}
}

void ASTRA_UI_CALL astra_ui_root_set_a11y_tts(int64_t root_id, int32_t enabled) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->tts_on_focus = (enabled != 0);
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_a11y(int64_t root_id, int64_t panel_id, const char *utf8_role, const char *utf8_label) {
	if (AstraUIRootState *state = find_root(root_id)) {
		if (AstraUIPanel *p = state->get_panel(panel_id)) {
			p->role = utf8_role ? String::utf8(utf8_role) : String();
			p->aria_label = utf8_label ? String::utf8(utf8_label) : String();
		}
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_meta(int64_t root_id, int64_t panel_id, const char *tag, const char *id_attr, const char *classes_space_sep) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_panel_meta(
				panel_id,
				tag ? String::utf8(tag) : String(),
				id_attr ? String::utf8(id_attr) : String(),
				classes_space_sep ? String::utf8(classes_space_sep) : String());
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_inline_css(int64_t root_id, int64_t panel_id, const char *utf8_css) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_inline_css(panel_id, utf8_css ? String::utf8(utf8_css) : String());
	}
}

void ASTRA_UI_CALL astra_ui_panel_clear_inline_style(int64_t root_id, int64_t panel_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->clear_inline_style(panel_id);
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_style(int64_t root_id, int64_t panel_id, const AstraUIStyle *style) {
	if (!style) {
		return;
	}
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_style(panel_id, *style);
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_text(int64_t root_id, int64_t panel_id, const char *utf8_text) {
	if (AstraUIRootState *state = find_root(root_id)) {
		String s = utf8_text ? String::utf8(utf8_text) : String();
		state->set_text(panel_id, s);
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_texture(int64_t root_id, int64_t panel_id, uint64_t texture_rid_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_texture(panel_id, texture_rid_id);
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_texture_path(int64_t root_id, int64_t panel_id, const char *utf8_res_path) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_texture_path(panel_id, utf8_res_path ? String::utf8(utf8_res_path) : String());
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_font_path(int64_t root_id, int64_t panel_id, const char *utf8_res_path) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_font_path(panel_id, utf8_res_path ? String::utf8(utf8_res_path) : String());
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_material(int64_t root_id, int64_t panel_id, uint64_t material_rid_id) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_material(panel_id, material_rid_id);
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_scroll(int64_t root_id, int64_t panel_id, float scroll_x, float scroll_y) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_scroll(panel_id, scroll_x, scroll_y);
	}
}

void ASTRA_UI_CALL astra_ui_panel_set_caret(int64_t root_id, int64_t panel_id, int32_t caret_pos, int32_t sel_start) {
	if (AstraUIRootState *state = find_root(root_id)) {
		if (AstraUIPanel *p = state->get_panel(panel_id)) {
			if (p->caret_pos != caret_pos || p->sel_start != sel_start) {
				p->caret_pos = caret_pos;
				p->sel_start = sel_start;
				p->dirty_paint = true;
				state->paint_dirty = true;
			}
		}
	}
}

int32_t ASTRA_UI_CALL astra_ui_panel_hit_test_char(int64_t root_id, int64_t panel_id, float local_x, float local_y) {
	AstraUIRootState *state = find_root(root_id);
	AstraUIPanel *p = state ? state->get_panel(panel_id) : nullptr;
	if (!p || p->text.is_empty()) {
		return 0;
	}
	Ref<Font> font = p->font_ref;
	if (font.is_null() && ThemeDB::get_singleton() && ThemeDB::get_singleton()->get_default_theme().is_valid()) {
		font = ThemeDB::get_singleton()->get_default_theme()->get_default_font();
	}
	int font_size = static_cast<int>(p->style.font_size > 1.0f ? p->style.font_size : 16.0f);
	float pad_l = p->style.padding[0].unit == ASTRA_UI_UNIT_PX ? p->style.padding[0].value : 0.0f;
	float pad_t = p->style.padding[1].unit == ASTRA_UI_UNIT_PX ? p->style.padding[1].value : 0.0f;
	float tx = MAX(0.0f, local_x - pad_l);
	float ty = MAX(0.0f, local_y - pad_t);
	float line_h = font.is_valid() ? font->get_height(font_size) : (static_cast<float>(font_size) * 1.25f);
	int target_line = MAX(0, static_cast<int>(ty / MAX(1.0f, line_h)));

	Vector<String> lines = p->text.split("\n", true);
	if (target_line >= lines.size()) {
		target_line = lines.size() - 1;
	}
	int char_offset = 0;
	for (int i = 0; i < target_line; ++i) {
		char_offset += lines[i].length() + 1;
	}
	const String &line = lines[target_line];
	if (font.is_null()) {
		return char_offset + line.length();
	}
	float prev_w = 0.0f;
	for (int i = 1; i <= line.length(); ++i) {
		float w = font->get_string_size(line.substr(0, i), HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size).x;
		if (tx < (prev_w + w) * 0.5f) {
			return char_offset + (i - 1);
		}
		prev_w = w;
	}
	return char_offset + line.length();
}

void ASTRA_UI_CALL astra_ui_clipboard_set(const char *utf8_text) {
	if (DisplayServer *ds = DisplayServer::get_singleton()) {
		ds->clipboard_set(utf8_text ? String::utf8(utf8_text) : String());
	}
}

int32_t ASTRA_UI_CALL astra_ui_clipboard_get(char *out_utf8, int32_t max_bytes) {
	if (!out_utf8 || max_bytes <= 0) {
		return 0;
	}
	DisplayServer *ds = DisplayServer::get_singleton();
	if (!ds) {
		out_utf8[0] = '\0';
		return 0;
	}
	CharString cs = ds->clipboard_get().utf8();
	int32_t len = MIN(cs.length(), max_bytes - 1);
	if (len > 0) {
		std::memcpy(out_utf8, cs.get_data(), static_cast<size_t>(len));
	}
	out_utf8[len] = '\0';
	return len;
}

int32_t ASTRA_UI_CALL astra_ui_panel_get_layout_rect(int64_t root_id, int64_t panel_id, AstraUILayoutRect *out_rect) {
	if (!out_rect) {
		return 0;
	}
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return 0;
	}
	state->step_layout();
	const AstraUIPanel *p = state->get_panel(panel_id);
	if (!p) {
		return 0;
	}
	out_rect->x = p->abs_x;
	out_rect->y = p->abs_y;
	out_rect->width = p->width;
	out_rect->height = p->height;
	out_rect->content_width = p->content_width;
	out_rect->content_height = p->content_height;
	out_rect->scroll_x = p->scroll_x;
	out_rect->scroll_y = p->scroll_y;
	return 1;
}

uint32_t ASTRA_UI_CALL astra_ui_panel_get_state_flags(int64_t root_id, int64_t panel_id) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return 0;
	}
	const AstraUIPanel *p = state->get_panel(panel_id);
	return p ? p->state_flags : 0;
}

int32_t ASTRA_UI_CALL astra_ui_panel_get_computed_style(int64_t root_id, int64_t panel_id, AstraUIStyle *out_style) {
	AstraUIRootState *state = find_root(root_id);
	const AstraUIPanel *p = state ? state->get_panel(panel_id) : nullptr;
	if (!p || !out_style) {
		return 0;
	}
	*out_style = p->style;
	return 1;
}

void ASTRA_UI_CALL astra_ui_root_step_and_render(int64_t root_id, float dt) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return;
	}
	state->step_transitions(dt);
	bool did_layout = state->layout_dirty;
	state->step_layout();
	if (did_layout || state->paint_dirty) {
		const bool showed_text_groups = state->shows_text_groups;
		AstraUIRenderer::render(state, others_show_text_groups(state));
		if (state->shows_text_groups != showed_text_groups) {
			repaint_others(state);
		}
	} else if (state->water_cursor_enabled) {
		AstraUIRenderer::render_cursor(state);
	}
}

#ifdef TESTS_ENABLED
AstraUIFrameProbe astra_ui_test_step(int64_t p_root_id, int64_t p_panel_id, float p_dt) {
	AstraUIFrameProbe probe;
	AstraUIRootState *state = find_root(p_root_id);
	const AstraUIPanel *panel = state ? state->get_panel(p_panel_id) : nullptr;
	if (panel) {
		state->step_transitions(p_dt);
		probe.layout_dirty = state->layout_dirty;
		probe.paint_dirty = state->paint_dirty;
		probe.panel_dirty = panel->dirty_paint;
		probe.copies_screen = panel->copies_screen;
		probe.cursor_copies_screen = state->cursor_copies_screen;
		probe.painted_width = panel->last_paint_w;
		probe.painted_opacity = panel->last_paint_opacity;
		probe.panel_animates = panel->animation != nullptr;
	}
	return probe;
}
#endif

int32_t ASTRA_UI_CALL astra_ui_root_feed_mouse_move(int64_t root_id, float x, float y, int32_t modifiers) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return 0;
	}
	state->feed_mouse_move(x, y, modifiers);
	return static_cast<int32_t>(state->event_queue.size());
}

int32_t ASTRA_UI_CALL astra_ui_root_feed_mouse_button(int64_t root_id, float x, float y, int32_t button, int32_t pressed, int32_t modifiers) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return 0;
	}
	state->feed_mouse_button(x, y, button, pressed != 0, modifiers);
	return static_cast<int32_t>(state->event_queue.size());
}

int32_t ASTRA_UI_CALL astra_ui_root_feed_mouse_wheel(int64_t root_id, float x, float y, float delta_x, float delta_y, int32_t modifiers) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return 0;
	}
	state->feed_mouse_wheel(x, y, delta_x, delta_y, modifiers);
	return static_cast<int32_t>(state->event_queue.size());
}

int32_t ASTRA_UI_CALL astra_ui_root_feed_key(int64_t root_id, int32_t keycode, uint32_t unicode, int32_t pressed, int32_t modifiers) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return 0;
	}
	state->feed_key(keycode, unicode, pressed != 0, modifiers);
	return static_cast<int32_t>(state->event_queue.size());
}

int32_t ASTRA_UI_CALL astra_ui_root_poll_events(int64_t root_id, AstraUIEvent *out_events, int32_t max_events) {
	AstraUIRootState *state = find_root(root_id);
	if (!state || !out_events || max_events <= 0) {
		return 0;
	}
	int32_t count = std::min(max_events, static_cast<int32_t>(state->event_queue.size()));
	for (int32_t i = 0; i < count; ++i) {
		out_events[i] = state->event_queue[i];
	}
	if (count > 0) {
		if (count == static_cast<int32_t>(state->event_queue.size())) {
			state->event_queue.clear();
		} else {
			for (int32_t i = count; i < static_cast<int32_t>(state->event_queue.size()); ++i) {
				state->event_queue.write[i - count] = state->event_queue[i];
			}
			state->event_queue.resize(state->event_queue.size() - count);
		}
	}
	return count;
}

static int32_t copy_utf8_out(const String &p_str, char *p_out_utf8, int32_t p_max_bytes) {
	CharString utf8 = p_str.utf8();
	int32_t len = utf8.length();
	if (p_out_utf8 && p_max_bytes > 0) {
		int32_t copy_len = std::min(len, p_max_bytes - 1);
		if (copy_len > 0) {
			std::memcpy(p_out_utf8, utf8.get_data(), copy_len);
		}
		p_out_utf8[copy_len] = '\0';
	}
	return len;
}

void ASTRA_UI_CALL astra_ui_panel_set_cursor_prompt(int64_t root_id, int64_t panel_id, const char *utf8_prompt) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_cursor_prompt(panel_id, utf8_prompt ? String::utf8(utf8_prompt) : String());
	}
}

void ASTRA_UI_CALL astra_ui_root_set_water_cursor_enabled(int64_t root_id, int32_t enabled) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_water_cursor_enabled(enabled != 0);
	}
}

void ASTRA_UI_CALL astra_ui_root_set_water_cursor_quality(int64_t root_id, int32_t quality) {
	if (AstraUIRootState *state = find_root(root_id)) {
		state->set_water_cursor_quality(quality);
	}
}

int64_t ASTRA_UI_CALL astra_ui_root_get_hovered_panel(int64_t root_id) {
	AstraUIRootState *state = find_root(root_id);
	return state ? state->hovered_panel_id : 0;
}

int32_t ASTRA_UI_CALL astra_ui_root_get_hovered_cursor(int64_t root_id, char *out_utf8, int32_t max_bytes) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return copy_utf8_out("default", out_utf8, max_bytes);
	}
	return copy_utf8_out(state->get_hovered_cursor(), out_utf8, max_bytes);
}

int32_t ASTRA_UI_CALL astra_ui_root_get_hovered_prompt(int64_t root_id, char *out_utf8, int32_t max_bytes) {
	AstraUIRootState *state = find_root(root_id);
	if (!state) {
		return copy_utf8_out(String(), out_utf8, max_bytes);
	}
	return copy_utf8_out(state->get_hovered_prompt(), out_utf8, max_bytes);
}
