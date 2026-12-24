#pragma once

#include "tests/test_macros.h"

#include "../astra_ui_abi.h"

#include "core/io/resource_saver.h"
#include "scene/resources/font.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"
#include "tests/test_utils.h"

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
	float width(int64_t p_panel) const {
		AstraUILayoutRect r{};
		astra_ui_panel_get_layout_rect(root, p_panel, &r);
		return r.width;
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

TEST_CASE("[AstraUI] color and font-size inherit through any element") {
	UITree t(R"(
.menu { color: #ff0000; font-size: 30px; }
.own { color: #0000ff; }
.menu:hover { color: #00ff00; }
.menu { width: 200px; height: 200px; }
)");
	// Created child first, so an inherited value cannot depend on creation order.
	int64_t text = astra_ui_create_panel(t.root);
	astra_ui_panel_set_meta(t.root, text, "label", "", "");
	astra_ui_panel_set_text(t.root, text, "Hello");
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t item = t.add(menu, "div", "item");
	astra_ui_panel_append_child(t.root, item, text);
	int64_t own = t.add(item, "div", "own");
	int64_t own_text = t.add(own, "label", "", "Hello");
	int64_t inline_text = t.add(item, "label", "", "Hello");
	astra_ui_panel_set_inline_css(t.root, inline_text, "font-size: 10px");
	int64_t outside = t.add(t.body, "label", "", "Hello");
	t.step();

	CHECK(is_rgb(t.style(text).text_color, 1.0f, 0.0f, 0.0f));
	CHECK(t.style(text).font_size == 30.0f);
	CHECK(is_rgb(t.style(own_text).text_color, 0.0f, 0.0f, 1.0f));
	CHECK(t.style(own_text).font_size == 30.0f);
	CHECK(is_rgb(t.style(inline_text).text_color, 1.0f, 0.0f, 0.0f));
	CHECK(t.style(inline_text).font_size == 10.0f);
	CHECK(is_rgb(t.style(outside).text_color, 1.0f, 1.0f, 1.0f));
	CHECK(t.style(outside).font_size == 16.0f);

	// Only the parent's own rule matches :hover; the new color still reaches the text.
	t.move(100.0f, 150.0f);
	CHECK(is_rgb(t.style(text).text_color, 0.0f, 1.0f, 0.0f));
	CHECK(is_rgb(t.style(own_text).text_color, 0.0f, 0.0f, 1.0f));

	// Moving the text to another parent drops what it inherited.
	astra_ui_panel_append_child(t.root, t.body, text);
	t.step();
	CHECK(is_rgb(t.style(text).text_color, 1.0f, 1.0f, 1.0f));
	CHECK(t.style(text).font_size == 16.0f);
}

TEST_CASE("[AstraUI] An inherited color follows the parent's transition") {
	UITree t(R"(
.menu { width: 200px; height: 200px; color: #000000; transition: 1s; }
.menu:hover { color: #ffffff; }
)");
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t text = t.add(menu, "label", "", "Hello");
	for (int i = 0; i < 3; ++i) {
		astra_ui_root_step_and_render(t.root, 1.0f);
	}
	REQUIRE(is_rgb(t.style(text).text_color, 0.0f, 0.0f, 0.0f));
	astra_ui_root_feed_mouse_move(t.root, 100.0f, 150.0f, 0);
	astra_ui_root_step_and_render(t.root, 0.5f);
	const float parent_r = t.style(menu).text_color.r;
	CHECK(parent_r > 0.1f);
	CHECK(parent_r < 0.9f);
	CHECK(t.style(text).text_color.r == parent_r);
}

TEST_CASE("[AstraUI] A panel styled by struct keeps its own color and passes it on") {
	UITree t(".menu { color: #ff0000; font-size: 30px; }");
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t box = t.add(menu, "div", "");
	AstraUIStyle s{};
	astra_ui_style_default(&s);
	s.text_color = { 0.0f, 0.0f, 1.0f, 1.0f };
	astra_ui_panel_set_style(t.root, box, &s);
	int64_t text = t.add(box, "label", "", "Hello");
	t.step();
	CHECK(is_rgb(t.style(box).text_color, 0.0f, 0.0f, 1.0f));
	CHECK(t.style(box).font_size == 16.0f);
	CHECK(is_rgb(t.style(text).text_color, 0.0f, 0.0f, 1.0f));
}

// Saves a font whose glyphs are p_spacing px further apart than the default font's, so that text width shows which
// font was used.
static String save_spaced_font(const String &p_name, int p_spacing) {
	Ref<FontVariation> font;
	font.instantiate();
	font->set_base_font(ThemeDB::get_singleton()->get_default_theme()->get_default_font());
	font->set_spacing(TextServer::SPACING_GLYPH, p_spacing);
	const String path = TestUtils::get_temp_path(p_name);
	REQUIRE(ResourceSaver::save(font, path) == OK);
	return path;
}

TEST_CASE("[SceneTree][AstraUI] The font inherits through any element and a font-size change is measured again") {
	const String wide = save_spaced_font("astra_ui_wide.tres", 40);
	const String css = "@font-face { font-family: Wide; src: url(" + wide + "); }\n" + R"(
.menu { width: 600px; height: 200px; align-items: flex-start; }
.wide { font-family: Wide; }
.menu:hover { font-size: 40px; }
)";
	UITree t(css.utf8().get_data());
	int64_t plain_menu = t.add(t.body, "div", "menu");
	int64_t plain = t.add(t.add(plain_menu, "div", ""), "label", "", "Hello");
	int64_t wide_menu = t.add(t.body, "div", "menu wide");
	int64_t inherited = t.add(t.add(wide_menu, "div", ""), "label", "", "Hello");
	t.step();
	const float plain_w = t.width(plain);
	CHECK(plain_w > 0.0f);
	CHECK(t.width(inherited) > plain_w + 100.0f);

	t.move(500.0f, 150.0f);
	CHECK(t.width(plain) > plain_w * 1.5f);

	// Dropping the class drops the font.
	astra_ui_panel_set_meta(t.root, wide_menu, "div", "", "menu");
	t.step();
	CHECK(t.width(inherited) == plain_w);
}

TEST_CASE("[AstraUI] font-weight parses, inherits, and defaults to bold for b and strong") {
	UITree t(R"(
.heavy { font-weight: bold; }
.w600 { font-weight: 600; }
.normal { font-weight: normal; }
.bad { font-weight: 5000; }
)");
	int64_t plain = t.add(t.body, "label", "", "x");
	int64_t heavy = t.add(t.body, "div", "heavy");
	int64_t inherited = t.add(t.add(heavy, "div", ""), "label", "", "x");
	int64_t normal = t.add(heavy, "label", "normal", "x");
	int64_t bad = t.add(heavy, "label", "bad", "x");
	int64_t w600 = t.add(t.body, "label", "w600", "x");
	int64_t b = t.add(t.body, "b", "", "x");
	int64_t strong = t.add(t.body, "strong", "", "x");
	int64_t b_child = t.add(t.add(t.body, "b", ""), "span", "", "x");
	int64_t light_b = t.add(t.body, "b", "normal", "x");
	t.step();
	CHECK(t.style(plain).font_weight == 400);
	CHECK(t.style(heavy).font_weight == 700);
	CHECK(t.style(inherited).font_weight == 700);
	CHECK(t.style(normal).font_weight == 400);
	CHECK(t.style(bad).font_weight == 700);
	CHECK(t.style(w600).font_weight == 600);
	CHECK(t.style(b).font_weight == 700);
	CHECK(t.style(strong).font_weight == 700);
	CHECK(t.style(b_child).font_weight == 700);
	CHECK(t.style(light_b).font_weight == 400);
}

TEST_CASE("[SceneTree][AstraUI] Bold text uses the family's bold @font-face, normal text its regular one") {
	const String regular = save_spaced_font("astra_ui_regular.tres", 0);
	const String bold = save_spaced_font("astra_ui_bold.tres", 40);
	const String css = "@font-face { font-family: Duo; src: url(" + regular + "); }\n" +
			"@font-face { font-family: Duo; src: url(" + bold + "); font-weight: 700; }\n" + R"(
.menu { width: 600px; height: 200px; align-items: flex-start; font-family: Duo; }
.heavy { font-weight: bold; }
)";
	UITree t(css.utf8().get_data());
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t normal = t.add(menu, "label", "", "Hello");
	int64_t heavy = t.add(menu, "label", "heavy", "Hello");
	int64_t default_font = t.add(t.add(t.body, "div", ""), "label", "", "Hello");
	t.step();
	const float normal_w = t.width(normal);
	CHECK(normal_w > 0.0f);
	CHECK(normal_w < 100.0f);
	CHECK(t.width(heavy) > normal_w + 100.0f);
	CHECK(t.width(default_font) > 0.0f);

	// The weight is measured again when a class changes it.
	astra_ui_panel_set_meta(t.root, normal, "label", "", "heavy");
	t.step();
	CHECK(t.width(normal) == t.width(heavy));
}

TEST_CASE("[AstraUI] text-shadow parses a list, so four shadows make an outline") {
	UITree t(R"(
.outline { text-shadow: -1px -1px 0 #000, 1px -1px 0 #000000, -1px 1px 0 #000, 1px 1px 0 #ff0000; }
.glow { text-shadow: 0 2px 6px rgba(0, 255, 0, 0.5), 3px 4px #0000ff; }
.color-first { text-shadow: #ff0000 1px 2px; }
.none { text-shadow: 1px 1px #000; }
.none { text-shadow: none; }
.bad { text-shadow: 5px 6px #ff0000; }
.bad { text-shadow: 1px 1px #000, 2px #000; }
.bad { text-shadow: 1px 1px; }
.bad { text-shadow: 1px 1px -2px #000; }
.many { text-shadow: 1px 0 #000, 2px 0 #000, 3px 0 #000, 4px 0 #000, 5px 0 #000, 6px 0 #000, 7px 0 #000, 8px 0 #000, 9px 0 #000; }
)");
	int64_t outline = t.add(t.body, "label", "outline", "x");
	int64_t glow = t.add(t.body, "label", "glow", "x");
	int64_t color_first = t.add(t.body, "label", "color-first", "x");
	int64_t none = t.add(t.body, "label", "none", "x");
	int64_t bad = t.add(t.body, "label", "bad", "x");
	int64_t many = t.add(t.body, "label", "many", "x");
	int64_t plain = t.add(t.body, "label", "", "x");
	t.step();

	AstraUIStyle s = t.style(outline);
	REQUIRE(s.text_shadow_count == 4);
	const float x[4] = { -1.0f, 1.0f, -1.0f, 1.0f };
	const float y[4] = { -1.0f, -1.0f, 1.0f, 1.0f };
	for (int i = 0; i < 4; ++i) {
		CHECK(s.text_shadow_x[i] == x[i]);
		CHECK(s.text_shadow_y[i] == y[i]);
		CHECK(s.text_shadow_blur[i] == 0.0f);
		CHECK(is_rgb(s.text_shadow_color[i], i == 3 ? 1.0f : 0.0f, 0.0f, 0.0f));
		CHECK(s.text_shadow_color[i].a == 1.0f);
	}

	s = t.style(glow);
	REQUIRE(s.text_shadow_count == 2);
	CHECK(s.text_shadow_y[0] == 2.0f);
	CHECK(s.text_shadow_blur[0] == 6.0f);
	CHECK(is_rgb(s.text_shadow_color[0], 0.0f, 1.0f, 0.0f));
	CHECK(s.text_shadow_color[0].a == 0.5f);
	CHECK(s.text_shadow_x[1] == 3.0f);
	CHECK(s.text_shadow_blur[1] == 0.0f);
	CHECK(is_rgb(s.text_shadow_color[1], 0.0f, 0.0f, 1.0f));

	CHECK(t.style(color_first).text_shadow_count == 1);
	CHECK(t.style(color_first).text_shadow_y[0] == 2.0f);
	CHECK(t.style(none).text_shadow_count == 0);
	CHECK(t.style(plain).text_shadow_count == 0);
	CHECK(t.style(many).text_shadow_count == ASTRA_UI_MAX_TEXT_SHADOWS);
	// An invalid list is dropped as a whole, and the earlier rule stays.
	REQUIRE(t.style(bad).text_shadow_count == 1);
	CHECK(t.style(bad).text_shadow_x[0] == 5.0f);
}

TEST_CASE("[AstraUI] text-shadow inherits like color") {
	UITree t(R"(
.hud { width: 200px; height: 200px; text-shadow: 1px 1px #000, -1px -1px #000; }
.hud:hover { text-shadow: 2px 2px 4px #ff0000; }
.off { text-shadow: none; }
)");
	int64_t hud = t.add(t.body, "div", "hud");
	int64_t text = t.add(t.add(hud, "div", ""), "label", "", "Hello");
	int64_t off = t.add(hud, "div", "off");
	int64_t off_text = t.add(off, "label", "", "Hello");
	int64_t outside = t.add(t.body, "label", "", "Hello");
	t.step();
	CHECK(t.style(text).text_shadow_count == 2);
	CHECK(t.style(text).text_shadow_x[1] == -1.0f);
	CHECK(t.style(off).text_shadow_count == 0);
	CHECK(t.style(off_text).text_shadow_count == 0);
	CHECK(t.style(outside).text_shadow_count == 0);

	t.move(100.0f, 150.0f);
	REQUIRE(t.style(text).text_shadow_count == 1);
	CHECK(t.style(text).text_shadow_blur[0] == 4.0f);
	CHECK(is_rgb(t.style(text).text_shadow_color[0], 1.0f, 0.0f, 0.0f));
	CHECK(t.style(off_text).text_shadow_count == 0);

	astra_ui_panel_append_child(t.root, t.body, text);
	t.step();
	CHECK(t.style(text).text_shadow_count == 0);
}

} // namespace TestAstraUICss
