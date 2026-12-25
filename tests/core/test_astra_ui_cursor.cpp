/**************************************************************************/
/*  test_astra_ui_cursor.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            AD ASTRA ENGINE                             */
/*                        https://godotengine.org                         */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_astra_ui_cursor)

#include "modules/astra_ui/astra_ui_abi.h"
#include "modules/astra_ui/style/astra_ui_css.h"

namespace TestAstraUICursor {

TEST_CASE("[Astra.UI] CSS cursor parsing, tag defaults, and contextual prompts") {
	AstraUIStyleSheet sheet;
	sheet.parse(".custom-grab { cursor: grab; } .hidden-cursor { cursor: none; }", 1280.0f, 720.0f);

	AstraUIStyle st{};
	String cursor_out;
	Vector<AstraCSSPanelNode> ancestors;
	ancestors.push_back({ "div", "", { "custom-grab" }, 0 });
	sheet.resolve_style(ancestors, st, nullptr, nullptr, nullptr, nullptr, nullptr, &cursor_out);
	CHECK(cursor_out == "grab");

	int64_t root_id = astra_ui_create_root(0);
	astra_ui_root_set_viewport_size(root_id, 1280.0f, 720.0f);
	int64_t root_panel = astra_ui_root_get_root_panel(root_id);

	int64_t btn_id = astra_ui_create_panel(root_id);
	astra_ui_panel_append_child(root_id, root_panel, btn_id);
	astra_ui_panel_set_meta(root_id, btn_id, "button", "ok-btn", "");

	AstraUIStyle btn_style{};
	astra_ui_style_default(&btn_style);
	btn_style.width = { 200.0f, ASTRA_UI_UNIT_PX };
	btn_style.height = { 60.0f, ASTRA_UI_UNIT_PX };
	astra_ui_panel_set_style(root_id, btn_id, &btn_style);

	astra_ui_root_feed_mouse_move(root_id, 50.0f, 30.0f, 0);

	char buf[128] = {};
	astra_ui_root_get_hovered_cursor(root_id, buf, sizeof(buf));
	CHECK(String::utf8(buf) == "pointer");

	astra_ui_root_get_hovered_prompt(root_id, buf, sizeof(buf));
	CHECK(String::utf8(buf) == "Click");

	astra_ui_panel_set_cursor_prompt(root_id, btn_id, "Confirm Action");
	astra_ui_root_get_hovered_prompt(root_id, buf, sizeof(buf));
	CHECK(String::utf8(buf) == "Confirm Action");

	// Verify cascade SetInlineCss preserves CSS class height/props while applying width%.
	astra_ui_root_set_stylesheet(root_id, ".bar-track { width: 200px; height: 20px; } .bar-fill { height: 100%; }");
	int64_t track_id = astra_ui_create_panel(root_id);
	astra_ui_panel_append_child(root_id, root_panel, track_id);
	astra_ui_panel_set_meta(root_id, track_id, "div", "", "bar-track");
	int64_t fill_id = astra_ui_create_panel(root_id);
	astra_ui_panel_append_child(root_id, track_id, fill_id);
	astra_ui_panel_set_meta(root_id, fill_id, "div", "", "bar-fill");
	astra_ui_panel_set_inline_css(root_id, fill_id, "width: 50%;");
	astra_ui_root_step_and_render(root_id, 0.016f);

	AstraUILayoutRect fill_rect{};
	CHECK(astra_ui_panel_get_layout_rect(root_id, fill_id, &fill_rect) == 1);
	CHECK(fill_rect.width == doctest::Approx(100.0f));
	CHECK(fill_rect.height == doctest::Approx(20.0f));

	// Subsequent reconciliations calling clear_inline_style must NOT wipe inline_css.
	astra_ui_panel_clear_inline_style(root_id, fill_id);
	astra_ui_root_step_and_render(root_id, 0.016f);
	CHECK(astra_ui_panel_get_layout_rect(root_id, fill_id, &fill_rect) == 1);
	CHECK(fill_rect.width == doctest::Approx(100.0f));
	CHECK(fill_rect.height == doctest::Approx(20.0f));

	// Clearing inline_css explicitly via empty string resets width back to auto (stretched 200px).
	astra_ui_panel_set_inline_css(root_id, fill_id, "");
	astra_ui_root_step_and_render(root_id, 0.016f);
	CHECK(astra_ui_panel_get_layout_rect(root_id, fill_id, &fill_rect) == 1);
	CHECK(fill_rect.width == doctest::Approx(200.0f));

	astra_ui_destroy_root(root_id);
}

} // namespace TestAstraUICursor
