#pragma once

#include "../astra_ui_abi.h"
#include "../style/astra_ui_css.h"

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "scene/resources/font.h"
#include "scene/resources/texture.h"

#include <yoga/Yoga.h>

#include <cmath>

// Text properties a panel takes from its parent unless its own rules, inline style or API calls set them.
enum AstraUIInheritedProp : uint32_t {
	ASTRA_UI_INHERIT_COLOR = 1 << 0,
	ASTRA_UI_INHERIT_FONT_SIZE = 1 << 1,
	ASTRA_UI_INHERIT_FONT_FAMILY = 1 << 2,
	ASTRA_UI_INHERIT_FONT_WEIGHT = 1 << 3,
	ASTRA_UI_INHERIT_TEXT_SHADOW = 1 << 4,
	ASTRA_UI_INHERIT_ALL = (1 << 5) - 1,
};

// The running or finished animation of a panel. Panels without one have none of this.
struct AstraUIAnimation {
	struct Frame {
		float offset = 0.0f;
		uint32_t props = 0; // Which AstraUIAnimatedProp the keyframe sets in style.
		uint32_t current_color = 0; // Which of them are the text color, or for the text color itself, the parent's.
		AstraUIStyle style{};
	};

	AstraCSSAnimation css;
	Vector<Frame> frames;
	uint32_t props = 0; // Of all frames.
	double time = 0.0;
	bool started = false;
	uint32_t applied = 0; // The props that have animated values in the panel's style; base has its own.
	AstraUIStyle base{};
	AstraUIStyle shown{}; // The panel's style in the previous frame.
};

// Notes that a font changed. It is an object of its own because a signal needs one to call.
class AstraUIFontWatcher : public RefCounted {
	GDSOFTCLASS(AstraUIFontWatcher, RefCounted);

public:
	bool changed = false;
	void on_changed() { changed = true; }
};

// A bold stand-in for a font that has no bold face.
struct AstraUIEmboldenedFont {
	Ref<Font> source;
	Ref<FontVariation> font;
	Ref<AstraUIFontWatcher> watcher; // Set when font is a copy of source, which later changes to source don't reach.
};

struct AstraUIPanel {
	int64_t id = 0;
	int64_t parent_id = 0;
	YGNodeRef yg_node = nullptr;

	AstraUIStyle style{};
	AstraUIStyle target_style{};
	AstraGridDef grid;
	String text;
	String font_path; // In effect: from CSS, from the API or inherited.
	String api_font_path; // Set with set_font_path(); used when no rule sets a font.
	Ref<Font> font_ref; // font_path at the panel's weight. Null means the theme's default font at normal weight.
	uint32_t inherited_props = ASTRA_UI_INHERIT_ALL;
	AstraCSSFontSize font_size; // How an inherited font size follows from the parent's or the viewport.
	uint32_t current_color = 0; // AstraCSSCurrentColor
	String tag;
	String id_attr;
	String role;
	String aria_label;
	String css_cursor;
	String cursor_prompt;
	String inline_css;
	Vector<String> classes;
	bool has_inline_style = false;
	bool dirty_style = false;
	AstraUIAnimation *animation = nullptr;

	Vector<int64_t> children;
	uint64_t own_ci_rid = 0;
	uint64_t glass_ci_rid = 0;
	uint64_t sdf_ci_rid = 0;
	uint64_t content_ci_rid = 0;
	// Half-transparent text with shadows: a canvas group and the text in it.
	uint64_t text_group_ci_rid = 0;
	uint64_t text_ci_rid = 0;
	bool text_group_visible = false;
	uint64_t screen_copy_ci_rid = 0; // Under glass, see update_screen_copy().
	bool copies_screen = false;
	float backdrop_blur = 0.0f;
	uint64_t texture_rid_id = 0;
	bool has_css_texture = false; // texture_rid_id is from background-image.
	uint64_t own_texture_rid_id = 0; // With has_css_texture: the texture set by code, which comes back without the rule.
	uint64_t material_rid_id = 0;
	float last_paint_x = -1.0f;
	float last_paint_y = -1.0f;
	float last_paint_w = -1.0f;
	float last_paint_h = -1.0f;
	float last_paint_opacity = -1.0f; // With the opacity of its parents.

	// Computed layout in root space
	float abs_x = 0.0f;
	float abs_y = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
	float content_width = 0.0f;
	float content_height = 0.0f;
	float scroll_x = 0.0f;
	float scroll_y = 0.0f;
	float scroll_vel_x = 0.0f;
	float scroll_vel_y = 0.0f;

	uint32_t state_flags = 0;
	int32_t caret_pos = 0;
	int32_t sel_start = -1;
	bool dirty_paint = true;

	AstraUIPanel() = default;
	AstraUIPanel(const AstraUIPanel &) = delete;
	AstraUIPanel &operator=(const AstraUIPanel &) = delete;
	~AstraUIPanel() { clear_animation(); }
	// At scale 0 nothing is drawn, including children, and nothing takes the pointer.
	bool is_scaled_away() const { return std::abs(style.transform_scale) < 0.0001f; }

	void clear_animation() {
		if (animation) {
			memdelete(animation);
			animation = nullptr;
		}
	}
};

class AstraUIRootState {
public:
	uint64_t canvas_item_rid_id = 0;
	YGConfigRef yg_config = nullptr;
	int64_t root_panel_id = 0;
	int64_t next_panel_id = 1;

	float viewport_width = 1280.0f;
	float viewport_height = 720.0f;

	bool layout_dirty = true;
	bool paint_dirty = true;
	bool debug_overlay = false;
	bool tts_on_focus = false;
	uint64_t debug_ci_rid = 0;
	uint64_t glass_shader_rid = 0;
	uint64_t glass_material_rid = 0;
	uint64_t custom_glass_material_rid = 0;
	uint64_t content_warp_material_rid = 0;
	uint64_t sdf_shader_rid = 0;
	uint64_t sdf_material_rid = 0;
	bool water_cursor_enabled = false;
	int32_t water_cursor_quality = 2;
	uint64_t cursor_ci_rid = 0;
	uint64_t cursor_screen_copy_ci_rid = 0;
	bool cursor_copies_screen = false;
	bool cursor_after_text_group = false;
	bool shows_text_groups = false; // As of the last render.
	uint64_t cursor_prompt_ci_rid = 0;
	uint64_t cursor_shader_rid = 0;
	uint64_t cursor_material_rid = 0;
	float pointer_x = -1000.0f;
	float pointer_y = -1000.0f;
	float pointer_vx = 0.0f;
	float pointer_vy = 0.0f;
	float cursor_time = 0.0f;
	float click_pulse = 0.0f;
	float hover_blend = 0.0f;
	bool pointer_pressed = false;
	bool has_pointer = false;

	int64_t hovered_panel_id = 0;
	int64_t active_panel_id = 0;
	int64_t focused_panel_id = 0;
	// The hovered and the pressed panel followed by their ancestors: all of them match :hover and :active.
	Vector<int64_t> hovered_chain;
	Vector<int64_t> active_chain;
	int64_t dragging_scroll_panel_id = 0;
	float drag_scroll_start_y = 0.0f;
	float drag_scroll_start_offset_y = 0.0f;

	// Touch drag scrolling: a finger that lands inside a scrollable panel scrolls it after a small vertical slop,
	// and the release then does not count as a click.
	int64_t touch_scroll_panel_id = 0;
	float touch_scroll_start_x = 0.0f;
	float touch_scroll_start_y = 0.0f;
	float touch_scroll_last_y = 0.0f;
	bool touch_scroll_moved = false;

	HashMap<int64_t, AstraUIPanel *> panels;
	HashMap<String, Ref<Texture2D>> texture_cache;
	HashMap<String, Ref<Font>> font_cache;
	HashMap<String, AstraUIEmboldenedFont> emboldened_fonts; // By path of the regular font; empty for the default font.
	HashMap<String, String> css_var_overrides;
	Vector<AstraUIEvent> event_queue;
	AstraUIStyleSheet stylesheet;

	AstraUIRootState(uint64_t p_canvas_item_rid_id);
	~AstraUIRootState();

	AstraUIPanel *get_panel(int64_t p_id) const;
	int64_t create_panel();
	void destroy_panel(int64_t p_id);
	void append_child(int64_t p_parent_id, int64_t p_child_id);
	void insert_child(int64_t p_parent_id, int64_t p_child_id, int32_t p_index);
	void remove_child(int64_t p_parent_id, int64_t p_child_id);

	void set_viewport_size(float p_width, float p_height);
	void set_stylesheet(const String &p_css);
	void set_css_var(const String &p_name, const String &p_value);
	void clear_css_vars();
	void set_glass_material(uint64_t p_material_rid_id);
	void set_content_warp_material(uint64_t p_material_rid_id);
	void set_panel_meta(int64_t p_panel_id, const String &p_tag, const String &p_id_attr, const String &p_classes);
	void set_a11y(int64_t p_panel_id, const String &p_role, const String &p_aria_label);
	void set_cursor_prompt(int64_t p_panel_id, const String &p_prompt);
	String resolve_panel_cursor(const AstraUIPanel *p_panel) const;
	String resolve_panel_prompt(const AstraUIPanel *p_panel) const;
	String get_hovered_cursor() const;
	String get_hovered_prompt() const;
	void set_water_cursor_enabled(bool p_enabled);
	void set_water_cursor_quality(int32_t p_quality);
	void set_style(int64_t p_panel_id, const AstraUIStyle &p_style);
	void set_inline_css(int64_t p_panel_id, const String &p_css);
	void clear_inline_style(int64_t p_panel_id);
	void set_text(int64_t p_panel_id, const String &p_text);
	void set_texture(int64_t p_panel_id, uint64_t p_texture_rid_id);
	void set_texture_path(int64_t p_panel_id, const String &p_res_path);
	void set_font_path(int64_t p_panel_id, const String &p_res_path);
	void set_material(int64_t p_panel_id, uint64_t p_material_rid_id);
	void set_scroll(int64_t p_panel_id, float p_scroll_x, float p_scroll_y);

	void step_transitions(float p_dt);
	void step_layout();
	int64_t hit_test(float p_x, float p_y) const;

	void feed_mouse_move(float p_x, float p_y, int32_t p_modifiers);
	void feed_mouse_button(float p_x, float p_y, int32_t p_button, bool p_pressed, int32_t p_modifiers);
	void feed_mouse_wheel(float p_x, float p_y, float p_dx, float p_dy, int32_t p_modifiers);
	void feed_key(int32_t p_keycode, uint32_t p_unicode, bool p_pressed, int32_t p_modifiers);

private:
	void step_panel(AstraUIPanel *p_panel, float p_dt, bool p_parent_hidden);
	void restart_animations(AstraUIPanel *p_panel);
	void suspend_animation(AstraUIPanel *p_panel);
	void resolve_panel_style(AstraUIPanel *p_panel);
	void update_animation(AstraUIPanel *p_panel, const AstraCSSAnimation &p_css);
	void step_animation(AstraUIPanel *p_panel, float p_dt, bool p_restyled);
	void inherit_from_parent(AstraUIPanel *p_panel);
	Ref<Font> load_font(const String &p_res_path);
	Ref<Font> embolden(const String &p_res_path, const Ref<Font> &p_font);
	void update_font_ref(AstraUIPanel *p_panel);
	const AstraUIStyle &get_inherited_style(const AstraUIPanel *p_panel) const;
	void apply_current_color(AstraUIPanel *p_panel);
	void refresh_emboldened_fonts();
	void apply_font_path(AstraUIPanel *p_panel, const String &p_res_path);
	void mark_text_metrics_dirty(AstraUIPanel *p_panel);
	void sync_yoga_style(AstraUIPanel *p_panel);
	void compute_abs_rects(AstraUIPanel *p_panel, float p_parent_x, float p_parent_y, float p_scroll_ox, float p_scroll_oy);
	int64_t hit_test_recursive(const AstraUIPanel *p_panel, float p_x, float p_y, float p_clip_x, float p_clip_y, float p_clip_w, float p_clip_h) const;
	void push_event(int32_t p_type, int64_t p_target_id, float p_x = 0.0f, float p_y = 0.0f, int32_t p_button = 0, int32_t p_keycode = 0, uint32_t p_unicode = 0, int32_t p_modifiers = 0, float p_dx = 0.0f, float p_dy = 0.0f);
	void mark_subtree_style_dirty(AstraUIPanel *p_panel);
	bool state_affects_descendants(const AstraUIPanel *p_panel, uint32_t p_flags) const;
	// Every change of AstraUIPanel::state_flags goes through here, so that descendants matched through the panel restyle.
	void set_panel_state(AstraUIPanel *p_panel, uint32_t p_flag, bool p_enabled);
	void set_state_chain(Vector<int64_t> &r_chain, int64_t p_panel_id, uint32_t p_flag);
	void set_hovered_panel(int64_t p_new_id, float p_x, float p_y, int32_t p_modifiers);
	void set_focused_panel(int64_t p_new_id);
	friend void ASTRA_UI_CALL astra_ui_root_focus_panel(int64_t root_id, int64_t panel_id);
	void collect_focusable_panels(const AstraUIPanel *p_panel, Vector<const AstraUIPanel *> &r_out) const;
	void move_focus_linear(int p_step);
	void move_focus_directional(float p_dir_x, float p_dir_y);
};
