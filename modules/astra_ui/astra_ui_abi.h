#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define ASTRA_UI_EXTERN extern "C"
#else
#define ASTRA_UI_EXTERN extern
#endif

#if defined(_WIN32)
#define ASTRA_UI_API ASTRA_UI_EXTERN __declspec(dllexport)
#define ASTRA_UI_CALL __cdecl
#else
#define ASTRA_UI_API ASTRA_UI_EXTERN __attribute__((visibility("default")))
#define ASTRA_UI_CALL
#endif

enum AstraUIUnit {
	ASTRA_UI_UNIT_AUTO = 0,
	ASTRA_UI_UNIT_PX = 1,
	ASTRA_UI_UNIT_PERCENT = 2,
	ASTRA_UI_UNIT_UNDEFINED = 3,
	ASTRA_UI_UNIT_VW = 4,
	ASTRA_UI_UNIT_VH = 5,
	ASTRA_UI_UNIT_VMIN = 6,
	ASTRA_UI_UNIT_VMAX = 7,
};

enum AstraUIDisplay {
	ASTRA_UI_DISPLAY_FLEX = 0,
	ASTRA_UI_DISPLAY_NONE = 1,
};

enum AstraUIPositionType {
	ASTRA_UI_POSITION_RELATIVE = 0,
	ASTRA_UI_POSITION_ABSOLUTE = 1,
};

enum AstraUIFlexDirection {
	ASTRA_UI_FLEX_COLUMN = 0,
	ASTRA_UI_FLEX_ROW = 1,
	ASTRA_UI_FLEX_COLUMN_REVERSE = 2,
	ASTRA_UI_FLEX_ROW_REVERSE = 3,
};

enum AstraUIFlexWrap {
	ASTRA_UI_WRAP_NONE = 0,
	ASTRA_UI_WRAP_WRAP = 1,
	ASTRA_UI_WRAP_WRAP_REVERSE = 2,
};

enum AstraUIAlign {
	ASTRA_UI_ALIGN_AUTO = 0,
	ASTRA_UI_ALIGN_FLEX_START = 1,
	ASTRA_UI_ALIGN_CENTER = 2,
	ASTRA_UI_ALIGN_FLEX_END = 3,
	ASTRA_UI_ALIGN_STRETCH = 4,
	ASTRA_UI_ALIGN_BASELINE = 5,
	ASTRA_UI_ALIGN_SPACE_BETWEEN = 6,
	ASTRA_UI_ALIGN_SPACE_AROUND = 7,
	ASTRA_UI_ALIGN_SPACE_EVENLY = 8,
};

enum AstraUIJustify {
	ASTRA_UI_JUSTIFY_FLEX_START = 0,
	ASTRA_UI_JUSTIFY_CENTER = 1,
	ASTRA_UI_JUSTIFY_FLEX_END = 2,
	ASTRA_UI_JUSTIFY_SPACE_BETWEEN = 3,
	ASTRA_UI_JUSTIFY_SPACE_AROUND = 4,
	ASTRA_UI_JUSTIFY_SPACE_EVENLY = 5,
};

enum AstraUIOverflow {
	ASTRA_UI_OVERFLOW_VISIBLE = 0,
	ASTRA_UI_OVERFLOW_HIDDEN = 1,
	ASTRA_UI_OVERFLOW_SCROLL = 2,
};

enum AstraUITextAlign {
	ASTRA_UI_TEXT_LEFT = 0,
	ASTRA_UI_TEXT_CENTER = 1,
	ASTRA_UI_TEXT_RIGHT = 2,
};

enum AstraUIPointerEvents {
	ASTRA_UI_POINTER_AUTO = 0,
	ASTRA_UI_POINTER_NONE = 1,
};

enum AstraUIStateFlags {
	ASTRA_UI_STATE_HOVERED = 1 << 0,
	ASTRA_UI_STATE_ACTIVE = 1 << 1,
	ASTRA_UI_STATE_FOCUSED = 1 << 2,
};

enum AstraUIEventType {
	ASTRA_UI_EVENT_NONE = 0,
	ASTRA_UI_EVENT_POINTER_ENTER = 1,
	ASTRA_UI_EVENT_POINTER_LEAVE = 2,
	ASTRA_UI_EVENT_POINTER_DOWN = 3,
	ASTRA_UI_EVENT_POINTER_UP = 4,
	ASTRA_UI_EVENT_CLICK = 5,
	ASTRA_UI_EVENT_SCROLL = 6,
	ASTRA_UI_EVENT_FOCUS = 7,
	ASTRA_UI_EVENT_BLUR = 8,
	ASTRA_UI_EVENT_KEY_DOWN = 9,
	ASTRA_UI_EVENT_KEY_UP = 10,
};

typedef struct AstraUIColor {
	float r;
	float g;
	float b;
	float a;
} AstraUIColor;

typedef struct AstraUIValue {
	float value;
	int32_t unit;
} AstraUIValue;

// Bump when a struct layout or a function signature changes; the managed runtime refuses any other version.
// 2: AstraUIStyle::font_weight.
// 3: AstraUIStyle::text_shadow_*.
#define ASTRA_UI_ABI_VERSION 3

// Enough for an outline in 8 directions.
#define ASTRA_UI_MAX_TEXT_SHADOWS 8

typedef struct AstraUIStyle {
	int32_t display;
	int32_t position_type;
	int32_t flex_direction;
	int32_t flex_wrap;
	int32_t justify_content;
	int32_t align_items;
	int32_t align_self;
	int32_t align_content;

	float flex_grow;
	float flex_shrink;
	AstraUIValue flex_basis;

	AstraUIValue width;
	AstraUIValue height;
	AstraUIValue min_width;
	AstraUIValue min_height;
	AstraUIValue max_width;
	AstraUIValue max_height;

	AstraUIValue left;
	AstraUIValue top;
	AstraUIValue right;
	AstraUIValue bottom;

	// Left, Top, Right, Bottom
	AstraUIValue margin[4];
	AstraUIValue padding[4];
	float border_width[4];

	float gap_row;
	float gap_column;
	float aspect_ratio;

	AstraUIColor background_color;
	AstraUIColor background_color_end; // Optional linear-gradient end color
	float background_gradient_angle;  // Degrees: 180 = top-to-bottom, 90 = left-to-right
	int32_t has_gradient;
	AstraUIColor border_color;
	// TopLeft, TopRight, BottomRight, BottomLeft
	float border_radius[4];
	float opacity;
	int32_t overflow;
	int32_t z_index;
	int32_t pointer_events;
	int32_t focusable;

	AstraUIColor text_color;
	float font_size;
	int32_t text_align;
	int32_t white_space_nowrap;
	int32_t text_overflow_ellipsis;

	float shadow_offset_x;
	float shadow_offset_y;
	float shadow_blur;
	AstraUIColor shadow_color;

	float transition_duration;
	float transform_x;
	float transform_y;
	float transform_scale;

	int32_t font_weight; // CSS scale: 400 is normal, 600 and up draw bold.

	// Entries 0 to text_shadow_count - 1 are used; the first is drawn on top. An alpha below 0 stands for the text color.
	int32_t text_shadow_count;
	float text_shadow_x[ASTRA_UI_MAX_TEXT_SHADOWS];
	float text_shadow_y[ASTRA_UI_MAX_TEXT_SHADOWS];
	float text_shadow_blur[ASTRA_UI_MAX_TEXT_SHADOWS];
	AstraUIColor text_shadow_color[ASTRA_UI_MAX_TEXT_SHADOWS];
} AstraUIStyle;

typedef struct AstraUILayoutRect {
	float x;
	float y;
	float width;
	float height;
	float content_width;
	float content_height;
	float scroll_x;
	float scroll_y;
} AstraUILayoutRect;

typedef struct AstraUIEvent {
	int32_t type;
	int32_t button;
	int64_t target_panel_id;
	float x;
	float y;
	float delta_x;
	float delta_y;
	int32_t keycode;
	uint32_t unicode;
	int32_t modifiers;
} AstraUIEvent;

ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_abi_version(void);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_style_default(AstraUIStyle *out_style);

ASTRA_UI_API int64_t ASTRA_UI_CALL astra_ui_create_root(uint64_t canvas_item_rid_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_destroy_root(int64_t root_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_viewport_size(int64_t root_id, float width, float height);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_stylesheet(int64_t root_id, const char *utf8_css);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_debug(int64_t root_id, int32_t enabled);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_css_var(int64_t root_id, const char *utf8_name, const char *utf8_value);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_clear_css_vars(int64_t root_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_glass_material(int64_t root_id, uint64_t material_rid_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_content_warp_material(int64_t root_id, uint64_t material_rid_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_focus_panel(int64_t root_id, int64_t panel_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_a11y_tts(int64_t root_id, int32_t enabled);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_a11y(int64_t root_id, int64_t panel_id, const char *utf8_role, const char *utf8_label);
ASTRA_UI_API int64_t ASTRA_UI_CALL astra_ui_root_get_root_panel(int64_t root_id);

ASTRA_UI_API int64_t ASTRA_UI_CALL astra_ui_create_panel(int64_t root_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_destroy_panel(int64_t root_id, int64_t panel_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_append_child(int64_t root_id, int64_t parent_id, int64_t child_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_insert_child(int64_t root_id, int64_t parent_id, int64_t child_id, int32_t index);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_remove_child(int64_t root_id, int64_t parent_id, int64_t child_id);

ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_meta(int64_t root_id, int64_t panel_id, const char *tag, const char *id_attr, const char *classes_space_sep);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_style(int64_t root_id, int64_t panel_id, const AstraUIStyle *style);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_inline_css(int64_t root_id, int64_t panel_id, const char *utf8_css);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_clear_inline_style(int64_t root_id, int64_t panel_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_text(int64_t root_id, int64_t panel_id, const char *utf8_text);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_texture(int64_t root_id, int64_t panel_id, uint64_t texture_rid_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_texture_path(int64_t root_id, int64_t panel_id, const char *utf8_res_path);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_font_path(int64_t root_id, int64_t panel_id, const char *utf8_res_path);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_material(int64_t root_id, int64_t panel_id, uint64_t material_rid_id);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_scroll(int64_t root_id, int64_t panel_id, float scroll_x, float scroll_y);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_caret(int64_t root_id, int64_t panel_id, int32_t caret_pos, int32_t sel_start);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_panel_hit_test_char(int64_t root_id, int64_t panel_id, float local_x, float local_y);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_clipboard_set(const char *utf8_text);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_clipboard_get(char *out_utf8, int32_t max_bytes);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_panel_get_layout_rect(int64_t root_id, int64_t panel_id, AstraUILayoutRect *out_rect);
ASTRA_UI_API uint32_t ASTRA_UI_CALL astra_ui_panel_get_state_flags(int64_t root_id, int64_t panel_id);
// Copies the style the panel is drawn with now: rules, inheritance and running transitions applied. Returns 1 if the panel exists.
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_panel_get_computed_style(int64_t root_id, int64_t panel_id, AstraUIStyle *out_style);

ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_step_and_render(int64_t root_id, float dt);

ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_root_feed_mouse_move(int64_t root_id, float x, float y, int32_t modifiers);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_root_feed_mouse_button(int64_t root_id, float x, float y, int32_t button, int32_t pressed, int32_t modifiers);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_root_feed_mouse_wheel(int64_t root_id, float x, float y, float delta_x, float delta_y, int32_t modifiers);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_root_feed_key(int64_t root_id, int32_t keycode, uint32_t unicode, int32_t pressed, int32_t modifiers);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_root_poll_events(int64_t root_id, AstraUIEvent *out_events, int32_t max_events);

ASTRA_UI_API void ASTRA_UI_CALL astra_ui_panel_set_cursor_prompt(int64_t root_id, int64_t panel_id, const char *utf8_prompt);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_water_cursor_enabled(int64_t root_id, int32_t enabled);
ASTRA_UI_API void ASTRA_UI_CALL astra_ui_root_set_water_cursor_quality(int64_t root_id, int32_t quality);
ASTRA_UI_API int64_t ASTRA_UI_CALL astra_ui_root_get_hovered_panel(int64_t root_id);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_root_get_hovered_cursor(int64_t root_id, char *out_utf8, int32_t max_bytes);
ASTRA_UI_API int32_t ASTRA_UI_CALL astra_ui_root_get_hovered_prompt(int64_t root_id, char *out_utf8, int32_t max_bytes);
