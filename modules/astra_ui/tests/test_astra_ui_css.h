#pragma once

#include "tests/test_macros.h"

#include "../astra_ui_abi.h"

#include <cstring>

// CSS behaviour of Astra.UI seen through its C ABI, the same surface the managed runtime uses: build panels,
// set a stylesheet, feed the pointer, step a frame, then read the panel's computed style back.
namespace TestAstraUICss {

struct UITree {
	int64_t root = 0;
	int64_t body = 0;

	explicit UITree(const char *p_css) {
		root = astra_ui_create_root(0);
		astra_ui_root_set_viewport_size(root, 800.0f, 600.0f);
		astra_ui_root_set_stylesheet(root, p_css);
		body = astra_ui_root_get_root_panel(root);
	}
	~UITree() { astra_ui_destroy_root(root); }

	int64_t add(int64_t p_parent, const char *p_tag, const char *p_classes, const char *p_text = nullptr) {
		int64_t id = astra_ui_create_panel(root);
		astra_ui_panel_set_meta(root, id, p_tag, "", p_classes);
		if (p_text) {
			astra_ui_panel_set_text(root, id, p_text);
		}
		astra_ui_panel_append_child(root, p_parent, id);
		return id;
	}

	void step() { astra_ui_root_step_and_render(root, 0.0f); }
	void move(float p_x, float p_y) {
		astra_ui_root_feed_mouse_move(root, p_x, p_y, 0);
		step();
	}

	AstraUIStyle style(int64_t p_panel) const {
		AstraUIStyle s{};
		astra_ui_panel_get_computed_style(root, p_panel, &s);
		return s;
	}
	bool has_state(int64_t p_panel, uint32_t p_flag) const { return (astra_ui_panel_get_state_flags(root, p_panel) & p_flag) != 0; }
};

static bool is_rgb(const AstraUIColor &p_c, float p_r, float p_g, float p_b) {
	return Math::abs(p_c.r - p_r) < 0.01f && Math::abs(p_c.g - p_g) < 0.01f && Math::abs(p_c.b - p_b) < 0.01f;
}

// A 200x100 card at the top-left with a 50x20 label in its corner. (10, 10) is over the label,
// (150, 80) is over the card only, (500, 500) is outside both.
static const char *CARD_CSS = R"(
.card { width: 200px; height: 100px; background-color: #000000; }
.card:hover { background-color: #ff0000; }
.card:active { border-color: #00ff00; }
.label { width: 50px; height: 20px; }
)";

TEST_CASE("[AstraUI] :hover applies to every ancestor of the panel under the pointer") {
	UITree t(CARD_CSS);
	int64_t card = t.add(t.body, "div", "card");
	int64_t label = t.add(card, "label", "label", "Hi");
	t.step();

	t.move(10.0f, 10.0f);
	CHECK(t.has_state(label, ASTRA_UI_STATE_HOVERED));
	CHECK(t.has_state(card, ASTRA_UI_STATE_HOVERED));
	CHECK(is_rgb(t.style(card).background_color, 1.0f, 0.0f, 0.0f));

	t.move(150.0f, 80.0f);
	CHECK_FALSE(t.has_state(label, ASTRA_UI_STATE_HOVERED));
	CHECK(t.has_state(card, ASTRA_UI_STATE_HOVERED));
	CHECK(is_rgb(t.style(card).background_color, 1.0f, 0.0f, 0.0f));

	t.move(500.0f, 500.0f);
	CHECK_FALSE(t.has_state(card, ASTRA_UI_STATE_HOVERED));
	CHECK(is_rgb(t.style(card).background_color, 0.0f, 0.0f, 0.0f));
}

TEST_CASE("[AstraUI] Pointer enter and leave events still name only the innermost panel") {
	UITree t(CARD_CSS);
	int64_t card = t.add(t.body, "div", "card");
	int64_t label = t.add(card, "label", "label", "Hi");
	t.step();
	AstraUIEvent ev[16];
	astra_ui_root_poll_events(t.root, ev, 16);

	t.move(10.0f, 10.0f);
	int n = astra_ui_root_poll_events(t.root, ev, 16);
	REQUIRE(n == 1);
	CHECK(ev[0].type == ASTRA_UI_EVENT_POINTER_ENTER);
	CHECK(ev[0].target_panel_id == label);

	t.move(150.0f, 80.0f);
	n = astra_ui_root_poll_events(t.root, ev, 16);
	REQUIRE(n == 2);
	CHECK(ev[0].type == ASTRA_UI_EVENT_POINTER_LEAVE);
	CHECK(ev[0].target_panel_id == label);
	CHECK(ev[1].type == ASTRA_UI_EVENT_POINTER_ENTER);
	CHECK(ev[1].target_panel_id == card);
}

TEST_CASE("[AstraUI] :active applies to every ancestor of the pressed panel and clears on release") {
	UITree t(CARD_CSS);
	int64_t card = t.add(t.body, "div", "card");
	int64_t label = t.add(card, "label", "label", "Hi");
	t.step();

	astra_ui_root_feed_mouse_button(t.root, 10.0f, 10.0f, 1, 1, 0);
	t.step();
	CHECK(t.has_state(label, ASTRA_UI_STATE_ACTIVE));
	CHECK(t.has_state(card, ASTRA_UI_STATE_ACTIVE));
	CHECK(is_rgb(t.style(card).border_color, 0.0f, 1.0f, 0.0f));

	astra_ui_root_feed_mouse_button(t.root, 10.0f, 10.0f, 1, 0, 0);
	t.step();
	CHECK_FALSE(t.has_state(label, ASTRA_UI_STATE_ACTIVE));
	CHECK_FALSE(t.has_state(card, ASTRA_UI_STATE_ACTIVE));
}

TEST_CASE("[AstraUI] An ancestor stops being hovered after the hovered child is destroyed") {
	UITree t(CARD_CSS);
	int64_t card = t.add(t.body, "div", "card");
	int64_t label = t.add(card, "label", "label", "Hi");
	t.step();
	t.move(10.0f, 10.0f);
	REQUIRE(t.has_state(label, ASTRA_UI_STATE_HOVERED));

	astra_ui_destroy_panel(t.root, label);
	t.step();
	// The root panel fills the viewport, so leave the viewport to hit nothing at all.
	t.move(-50.0f, -50.0f);
	CHECK_FALSE(t.has_state(card, ASTRA_UI_STATE_HOVERED));
	CHECK(is_rgb(t.style(card).background_color, 0.0f, 0.0f, 0.0f));
}

TEST_CASE("[AstraUI] A state change restyles descendants matched through the changed panel") {
	UITree t(R"(
.btn { width: 200px; height: 100px; }
.label { width: 50px; height: 20px; color: #000000; }
.btn:hover .label { color: #ff0000; }
.btn:active .label { color: #0000ff; }
.row { width: 200px; height: 50px; focusable: true; }
.icon { color: #000000; }
.row:focus > .icon { color: #00ff00; }
)");
	int64_t btn = t.add(t.body, "div", "btn");
	int64_t mid = t.add(btn, "div", "mid");
	int64_t label = t.add(mid, "label", "label", "Hi");
	int64_t row = t.add(t.body, "div", "row");
	int64_t icon = t.add(row, "label", "icon", "x");
	t.step();
	CHECK(is_rgb(t.style(label).text_color, 0.0f, 0.0f, 0.0f));

	// Over the button, not over the label.
	t.move(150.0f, 80.0f);
	CHECK(is_rgb(t.style(label).text_color, 1.0f, 0.0f, 0.0f));
	astra_ui_root_feed_mouse_button(t.root, 150.0f, 80.0f, 1, 1, 0);
	t.step();
	CHECK(is_rgb(t.style(label).text_color, 0.0f, 0.0f, 1.0f));
	astra_ui_root_feed_mouse_button(t.root, 150.0f, 80.0f, 1, 0, 0);
	t.step();
	CHECK(is_rgb(t.style(label).text_color, 1.0f, 0.0f, 0.0f));
	t.move(700.0f, 500.0f);
	CHECK(is_rgb(t.style(label).text_color, 0.0f, 0.0f, 0.0f));

	astra_ui_root_focus_panel(t.root, row);
	t.step();
	CHECK(is_rgb(t.style(icon).text_color, 0.0f, 1.0f, 0.0f));
	astra_ui_root_focus_panel(t.root, 0);
	t.step();
	CHECK(is_rgb(t.style(icon).text_color, 0.0f, 0.0f, 0.0f));
}

} // namespace TestAstraUICss
