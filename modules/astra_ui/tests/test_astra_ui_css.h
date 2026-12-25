#pragma once

#include "tests/test_macros.h"

#include "../astra_ui_abi.h"

#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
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

	void step(float p_dt = 0.0f) { astra_ui_root_step_and_render(root, p_dt); }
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

TEST_CASE("[AstraUI] Hex shorthand, CSS color names, rem and em are parsed and win over the parent") {
	UITree t(R"(
.menu { color: #000000; font-size: 30px; }
.menu:hover { font-size: 40px; }
.menu { width: 200px; height: 200px; }
.btn { color: #fff; font-size: 1rem; }
.em { font-size: 1.5em; }
.short_alpha { color: #f008; }
.green { color: green; }
.gray { color: Gray; }
.grey { color: darkslategrey; }
.navy { color: navy; }
.goldenrod { color: lightgoldenrodyellow; }
.tomato { color: tomato; }
)");
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t btn = t.add(menu, "div", "btn");
	int64_t em = t.add(menu, "div", "em");
	int64_t em_child = t.add(em, "label", "", "x");
	int64_t em_em = t.add(em, "label", "em", "x");
	int64_t top_em = t.add(t.body, "label", "em", "x");
	auto color_of = [&](const char *p_class) {
		int64_t id = t.add(menu, "label", p_class, "x");
		t.step();
		return t.style(id).text_color;
	};
	t.step();
	CHECK(is_rgb(t.style(btn).text_color, 1.0f, 1.0f, 1.0f));
	CHECK(t.style(btn).font_size == 16.0f);
	CHECK(t.style(em).font_size == 45.0f);
	CHECK(t.style(em_child).font_size == 45.0f);
	CHECK(t.style(em_em).font_size == 67.5f);
	CHECK(t.style(top_em).font_size == 24.0f);

	const AstraUIColor short_alpha = color_of("short_alpha");
	CHECK(is_rgb(short_alpha, 1.0f, 0.0f, 0.0f));
	CHECK(Math::abs(short_alpha.a - 0x88 / 255.0f) < 0.01f);
	CHECK(is_rgb(color_of("green"), 0.0f, 0x80 / 255.0f, 0.0f));
	CHECK(is_rgb(color_of("gray"), 0x80 / 255.0f, 0x80 / 255.0f, 0x80 / 255.0f));
	CHECK(is_rgb(color_of("grey"), 0x2f / 255.0f, 0x4f / 255.0f, 0x4f / 255.0f));
	CHECK(is_rgb(color_of("navy"), 0.0f, 0.0f, 0x80 / 255.0f));
	CHECK(is_rgb(color_of("goldenrod"), 0xfa / 255.0f, 0xfa / 255.0f, 0xd2 / 255.0f));
	CHECK(is_rgb(color_of("tomato"), 1.0f, 0x63 / 255.0f, 0x47 / 255.0f));

	// em follows the parent when only the parent restyles.
	t.move(100.0f, 190.0f);
	CHECK(t.style(em).font_size == 60.0f);
	CHECK(t.style(em_em).font_size == 90.0f);
	CHECK(t.style(btn).font_size == 16.0f);
}

TEST_CASE("[AstraUI] A declaration with a value that is not understood keeps the default instead of inheriting") {
	UITree t(R"(
.menu { color: #ff0000; font-size: 30px; }
.bad { color: nonsense(1); font-size: huge; }
.weak { color: #00ff00; }
.weak.bad { color: nonsense(1); }
.inherit { color: inherit; font-size: inherit; }
)");
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t bad = t.add(menu, "div", "bad");
	int64_t bad_child = t.add(bad, "label", "", "x");
	int64_t weak = t.add(menu, "div", "weak bad");
	int64_t bad_inline = t.add(menu, "div", "");
	astra_ui_panel_set_inline_css(t.root, bad_inline, "font-size: huge");
	// The text tags have always inherited here.
	int64_t bad_span = t.add(menu, "span", "bad", "x");
	int64_t inherit = t.add(menu, "div", "inherit");
	t.step();
	CHECK(is_rgb(t.style(bad).text_color, 1.0f, 1.0f, 1.0f));
	CHECK(t.style(bad).font_size == 16.0f);
	CHECK(is_rgb(t.style(bad_child).text_color, 1.0f, 1.0f, 1.0f));
	CHECK(is_rgb(t.style(weak).text_color, 0.0f, 1.0f, 0.0f));
	CHECK(is_rgb(t.style(bad_inline).text_color, 1.0f, 0.0f, 0.0f));
	CHECK(t.style(bad_inline).font_size == 16.0f);
	CHECK(is_rgb(t.style(bad_span).text_color, 1.0f, 0.0f, 0.0f));
	CHECK(t.style(bad_span).font_size == 30.0f);
	CHECK(is_rgb(t.style(inherit).text_color, 1.0f, 0.0f, 0.0f));
	CHECK(t.style(inherit).font_size == 30.0f);
}

TEST_CASE("[AstraUI] A class change on a hovered panel does not leave its descendants in the hover style") {
	UITree t(R"(
.card { width: 200px; height: 100px; }
.label { color: #000000; }
.card:hover .label { color: #ff0000; }
)");
	int64_t card = t.add(t.body, "div", "card");
	int64_t label = t.add(card, "label", "label", "x");
	t.step();
	t.move(150.0f, 80.0f);
	REQUIRE(is_rgb(t.style(label).text_color, 1.0f, 0.0f, 0.0f));
	astra_ui_panel_set_meta(t.root, card, "div", "", "other");
	t.move(700.0f, 500.0f);
	CHECK(is_rgb(t.style(label).text_color, 0.0f, 0.0f, 0.0f));
}

TEST_CASE("[SceneTree][AstraUI] Bold text without a bold face is emboldened and keeps the font's own settings") {
	const String spaced = save_spaced_font("astra_ui_spaced.tres", 40);
	const String css = "@font-face { font-family: Spaced; src: url(" + spaced + "); }\n" + R"(
.menu { width: 600px; height: 200px; align-items: flex-start; }
.spaced { font-family: Spaced; }
)";
	UITree t(css.utf8().get_data());
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t plain = t.add(menu, "label", "", "Hello");
	int64_t plain_bold = t.add(menu, "b", "", "Hello");
	int64_t spaced_plain = t.add(menu, "label", "spaced", "Hello");
	int64_t spaced_bold = t.add(menu, "b", "spaced", "Hello");
	t.step();
	// Emboldened glyphs are a little wider.
	CHECK(t.width(plain_bold) > t.width(plain));
	CHECK(t.width(plain_bold) < t.width(plain) * 1.5f);
	CHECK(t.width(spaced_plain) > t.width(plain) + 100.0f);
	CHECK(t.width(spaced_bold) > t.width(spaced_plain));
	CHECK(t.width(spaced_bold) < t.width(spaced_plain) * 1.5f);
}

TEST_CASE("[SceneTree][AstraUI] Setting the stylesheet again retries a font that was missing") {
	const String path = TestUtils::get_temp_path("astra_ui_late.tres");
	DirAccess::remove_absolute(path); // From an earlier run.
	const String css = "@font-face { font-family: Late; src: url(" + path + "); }\n" +
			".menu { width: 600px; height: 200px; align-items: flex-start; font-family: Late; }";
	UITree t(css.utf8().get_data());
	int64_t label = t.add(t.add(t.body, "div", "menu"), "label", "", "Hello");
	ERR_PRINT_OFF;
	t.step();
	ERR_PRINT_ON;
	const float default_w = t.width(label);

	REQUIRE(save_spaced_font("astra_ui_late.tres", 40) == path);
	astra_ui_root_set_stylesheet(t.root, css.utf8().get_data());
	t.step();
	CHECK(t.width(label) > default_w + 100.0f);
}

TEST_CASE("[AstraUI] inherit takes the parent's value over weaker rules, unknown values and through var()") {
	UITree t(R"(
:root { --c: inherit; --cc: currentColor; }
.menu { color: #ff0000; font-size: 30px; font-weight: 900; }
.set { color: #0000ff; font-size: 12px; font-weight: 500; }
.bad { color: nonsense; font-size: huge; }
.set.s, .bad.s { color: inherit; font-size: inherit; font-weight: inherit; }
.set.v, .bad.v, .v { color: var(--c); font-size: var(--c); font-weight: var(--c); }
.set.cc { color: currentColor; }
.set.vcc { color: var(--cc); }
.s.then_bad.x { color: nonsense; font-size: huge; }
.s.then_set.x { color: #00ff00; font-size: 20px; font-weight: 400; }
b.s { font-weight: inherit; }
.light { font-weight: 300; }
)");
	int64_t menu = t.add(t.body, "div", "menu");
	const char *inherits[] = { "set s", "bad s", "set v", "bad v", "v", "set s then_bad x" };
	for (const char *classes : inherits) {
		CAPTURE(String(classes));
		int64_t id = t.add(menu, "div", classes);
		t.step();
		CHECK(is_rgb(t.style(id).text_color, 1.0f, 0.0f, 0.0f));
		CHECK(t.style(id).font_size == 30.0f);
		CHECK(t.style(id).font_weight == 900);
	}
	int64_t cc = t.add(menu, "div", "set cc");
	int64_t vcc = t.add(menu, "div", "set vcc");
	int64_t then_set = t.add(menu, "div", "set s then_set x");
	int64_t light_b = t.add(t.add(t.body, "div", "light"), "b", "s", "x");
	int64_t inline_inherit = t.add(menu, "div", "set");
	astra_ui_panel_set_inline_css(t.root, inline_inherit, "color: inherit; font-size: inherit");
	t.step();
	CHECK(is_rgb(t.style(cc).text_color, 1.0f, 0.0f, 0.0f));
	CHECK(is_rgb(t.style(vcc).text_color, 1.0f, 0.0f, 0.0f));
	CHECK(is_rgb(t.style(then_set).text_color, 0.0f, 1.0f, 0.0f));
	CHECK(t.style(then_set).font_size == 20.0f);
	CHECK(t.style(then_set).font_weight == 400);
	CHECK(t.style(light_b).font_weight == 300);
	CHECK(is_rgb(t.style(inline_inherit).text_color, 1.0f, 0.0f, 0.0f));
	CHECK(t.style(inline_inherit).font_size == 30.0f);
}

TEST_CASE("[AstraUI] currentColor is the panel's own color in other color properties") {
	UITree t(R"(
.menu { color: #ff0000; width: 200px; height: 200px; }
.menu:hover { color: #00ff00; }
.box { background-color: currentColor; border-color: currentcolor; box-shadow: 1px 1px 2px currentColor; }
.own { color: #0000ff; }
.grad { background: linear-gradient(90deg, #ffffff, currentColor); }
.box.over { background-color: #ffffff; }
.eased { color: #000000; background-color: currentColor; transition: all 1s; }
.eased.to { color: #ff0000; }
)");
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t box = t.add(menu, "div", "box");
	int64_t own = t.add(menu, "div", "box own");
	int64_t grad = t.add(menu, "div", "grad");
	int64_t over = t.add(menu, "div", "box over");
	t.step();
	CHECK(is_rgb(t.style(box).background_color, 1.0f, 0.0f, 0.0f));
	CHECK(t.style(box).background_color.a == 1.0f);
	CHECK(is_rgb(t.style(box).border_color, 1.0f, 0.0f, 0.0f));
	CHECK(is_rgb(t.style(box).shadow_color, 1.0f, 0.0f, 0.0f));
	CHECK(is_rgb(t.style(own).background_color, 0.0f, 0.0f, 1.0f));
	CHECK(t.style(grad).has_gradient == 1);
	CHECK(is_rgb(t.style(grad).background_color, 1.0f, 1.0f, 1.0f));
	CHECK(is_rgb(t.style(grad).background_color_end, 1.0f, 0.0f, 0.0f));
	CHECK(is_rgb(t.style(over).background_color, 1.0f, 1.0f, 1.0f));
	CHECK(is_rgb(t.style(over).border_color, 1.0f, 0.0f, 0.0f));

	// Follows an inherited color that changes later.
	t.move(100.0f, 190.0f);
	CHECK(is_rgb(t.style(box).background_color, 0.0f, 1.0f, 0.0f));
	CHECK(is_rgb(t.style(box).shadow_color, 0.0f, 1.0f, 0.0f));
	CHECK(is_rgb(t.style(own).background_color, 0.0f, 0.0f, 1.0f));

	// With a transition, both colors ease together.
	int64_t eased = t.add(t.body, "div", "eased");
	t.step(1.0f); // Ends the transition from the default color.
	astra_ui_panel_set_meta(t.root, eased, "div", "", "eased to");
	t.step(0.1f);
	t.step(0.1f);
	const AstraUIStyle mid = t.style(eased);
	CHECK(mid.text_color.r > 0.05f);
	CHECK(mid.text_color.r < 0.95f);
	CHECK(mid.background_color.r == doctest::Approx(mid.text_color.r));

	// A style struct replaces the rules.
	AstraUIStyle s{};
	astra_ui_style_default(&s);
	s.background_color = { 1.0f, 1.0f, 1.0f, 1.0f };
	astra_ui_panel_set_style(t.root, box, &s);
	t.step();
	CHECK(is_rgb(t.style(box).background_color, 1.0f, 1.0f, 1.0f));
}

TEST_CASE("[AstraUI] font-size takes 0em and clamp() with em, and refuses negative sizes") {
	UITree t(R"(
.menu { font-size: 30px; width: 200px; height: 200px; }
.menu:hover { font-size: 50px; }
.sized { font-size: 20px; }
.zero.zero { font-size: 0em; }
.negative.negative { font-size: -1em; }
.clamp { font-size: clamp(10px, 2em, 90px); }
.clamp_low { font-size: clamp(3rem, 1em, 90px); }
.clamp_em { font-size: clamp(1em, 100px, 1.5em); }
.clamp_bad { font-size: clamp(10px, huge, 90px); }
)");
	int64_t menu = t.add(t.body, "div", "menu");
	auto size_of = [&](const char *p_classes) {
		int64_t id = t.add(menu, "div", p_classes);
		t.step();
		return t.style(id).font_size;
	};
	CHECK(size_of("zero") == 0.0f);
	CHECK(size_of("sized zero") == 0.0f);
	CHECK(size_of("negative") == 16.0f);
	CHECK(size_of("sized negative") == 20.0f);
	CHECK(size_of("clamp_low") == 48.0f);
	CHECK(size_of("clamp_em") == 45.0f);
	CHECK(size_of("clamp_bad") == 16.0f);
	int64_t clamped = t.add(menu, "div", "clamp");
	t.step();
	CHECK(t.style(clamped).font_size == 60.0f);
	t.move(100.0f, 190.0f);
	CHECK(t.style(clamped).font_size == 90.0f);
}

TEST_CASE("[SceneTree][AstraUI] Emboldened text follows later changes to its font") {
	const String path = save_spaced_font("astra_ui_live.tres", 0);
	// Keep the loaded font, so that the UI gets the same object from the resource cache.
	Ref<FontVariation> font = ResourceLoader::load(path);
	REQUIRE(font.is_valid());
	const String css = "@font-face { font-family: Live; src: url(" + path + "); }\n" +
			".menu { width: 600px; height: 200px; align-items: flex-start; font-family: Live; }";
	UITree t(css.utf8().get_data());
	int64_t bold = t.add(t.add(t.body, "div", "menu"), "b", "", "Hello");
	t.step();
	const float before = t.width(bold);

	font->set_spacing(TextServer::SPACING_GLYPH, 40);
	t.step();
	const float after = t.width(bold);
	CHECK(after > before + 100.0f);

	// And again, on the rebuilt copy.
	font->set_spacing(TextServer::SPACING_GLYPH, 0);
	t.step();
	CHECK(t.width(bold) == before);
}

TEST_CASE("[AstraUI] font-size clamp() takes viewport units and percentages, and is never negative") {
	UITree t(R"(
.menu { font-size: 30px; width: 200px; height: 200px; }
.vw_bounds { font-size: clamp(1vw, 20px, 5vw); }
.percent_max { font-size: clamp(10px, 20px, 100%); }
.percent_low { font-size: clamp(10px, 50px, 50%); }
.vh_max { font-size: clamp(10px, 90px, 5vh); }
.fluid { font-size: clamp(14px, 2vw, 24px); }
.calc_min { font-size: clamp(calc(1px + 1vw), 20px, 18px); }
.calc_max { font-size: clamp(22px, 20px, calc(1px + 1vw)); }
.below_zero { font-size: clamp(-20px, -10px, -5px); }
)");
	astra_ui_root_set_viewport_size(t.root, 1000.0f, 800.0f);
	int64_t menu = t.add(t.body, "div", "menu");
	auto size_of = [&](const char *p_classes) {
		int64_t id = t.add(menu, "div", p_classes);
		t.step();
		return t.style(id).font_size;
	};
	CHECK(size_of("vw_bounds") == 20.0f);
	CHECK(size_of("percent_max") == 20.0f);
	CHECK(size_of("percent_low") == 15.0f);
	CHECK(size_of("vh_max") == 40.0f);
	// A bound that can't be parsed is ignored, the other one still holds.
	CHECK(size_of("calc_min") == 18.0f);
	CHECK(size_of("calc_max") == 22.0f);
	CHECK(size_of("below_zero") == 0.0f);

	// Follows the viewport.
	int64_t fluid = t.add(menu, "div", "fluid");
	t.step();
	CHECK(t.style(fluid).font_size == 20.0f);
	astra_ui_root_set_viewport_size(t.root, 400.0f, 800.0f);
	t.step();
	CHECK(t.style(fluid).font_size == 14.0f);
	astra_ui_root_set_viewport_size(t.root, 2000.0f, 800.0f);
	t.step();
	CHECK(t.style(fluid).font_size == 24.0f);
}

TEST_CASE("[AstraUI] font-size takes min(), max(), vmin and vmax, also inside clamp()") {
	UITree t(R"(
:root { --floor: min(1vw, 5px); }
.menu { font-size: 30px; width: 200px; height: 200px; }
.min_bound { font-size: clamp(min(1vw, 5px), 20px, 40px); }
.var_bound { font-size: clamp(var(--floor), 20px, 40px); }
.max_bound { font-size: clamp(10px, 90px, max(2vw, 1em, 25px)); }
.max_middle { font-size: clamp(10px, max(12px, 2vw), 40px); }
.nested { font-size: min(max(10px, 50%), clamp(1px, 4vw, 90px)); }
.one { font-size: max(1.5rem); }
.negative { font-size: min(-5px, 10px); }
.calc_bound { font-size: clamp(min(calc(1px + 1vw), 90px), 20px, 40px); }
.sized { font-size: 18px; }
.sized.bad_arg { font-size: max(12px, huge); }
.sized.empty_arg { font-size: max(12px, ); }
.sized.unbalanced { font-size: min(1px) + max(2px); }
.sized.calc_middle { font-size: clamp(1px, calc(1px + 1vw), 90px); }
.max { font-size: max(12px, 2vw); }
.vmin { font-size: 2vmin; }
.vw { font-size: 2vw; }
.double { font-size: 2em; }
.half { font-size: 50%; }
.vmax { font-size: 2vmax; }
.vmin_bound { font-size: clamp(4vmin, 1px, 5vmax); }
.vmax_bound { font-size: clamp(1px, 90px, 5vmax); }
)");
	astra_ui_root_set_viewport_size(t.root, 1000.0f, 500.0f);
	int64_t menu = t.add(t.body, "div", "menu");
	auto size_of = [&](const char *p_classes) {
		int64_t id = t.add(menu, "div", p_classes);
		t.step();
		return t.style(id).font_size;
	};
	CHECK(size_of("min_bound") == 20.0f);
	CHECK(size_of("var_bound") == 20.0f);
	CHECK(size_of("max_bound") == 30.0f);
	CHECK(size_of("max_middle") == 20.0f);
	CHECK(size_of("nested") == 15.0f);
	CHECK(size_of("one") == 24.0f);
	CHECK(size_of("negative") == 0.0f);
	CHECK(size_of("calc_bound") == 20.0f);
	// Refused, so the weaker rule's size stays.
	CHECK(size_of("sized bad_arg") == 18.0f);
	CHECK(size_of("sized empty_arg") == 18.0f);
	CHECK(size_of("sized unbalanced") == 18.0f);
	CHECK(size_of("sized calc_middle") == 18.0f);

	int64_t max = t.add(menu, "div", "max");
	int64_t vmin = t.add(menu, "div", "vmin");
	int64_t vmax = t.add(menu, "div", "vmax");
	int64_t vw = t.add(menu, "div", "vw");
	int64_t vw_double = t.add(vw, "div", "double");
	int64_t vw_half = t.add(vw_double, "div", "half");
	int64_t vmin_bound = t.add(menu, "div", "vmin_bound");
	int64_t vmax_bound = t.add(menu, "div", "vmax_bound");
	t.step();
	CHECK(t.style(max).font_size == 20.0f);
	CHECK(t.style(vmin).font_size == 10.0f);
	CHECK(t.style(vmax).font_size == 20.0f);
	CHECK(t.style(vmin_bound).font_size == 20.0f);
	CHECK(t.style(vmax_bound).font_size == 50.0f);
	CHECK(t.style(vw_double).font_size == 40.0f);
	CHECK(t.style(vw_half).font_size == 20.0f);
	// Follows a resize, also when the short side changes.
	astra_ui_root_set_viewport_size(t.root, 400.0f, 800.0f);
	t.step();
	CHECK(t.style(max).font_size == 12.0f);
	CHECK(t.style(vmin).font_size == 8.0f);
	CHECK(t.style(vw_double).font_size == 16.0f);
	CHECK(t.style(vw_half).font_size == 8.0f);
	CHECK(t.style(vmax).font_size == 16.0f);
	CHECK(t.style(vmin_bound).font_size == 16.0f);
	CHECK(t.style(vmax_bound).font_size == 40.0f);
}

TEST_CASE("[AstraUI] font-size refuses functions nested too deep, and clamp() without usable bounds is never negative") {
	auto nested = [](int p_depth) { return String("max(").repeat(p_depth) + "20px" + String(")").repeat(p_depth); };
	const String css = String(".sized { font-size: 18px; }\n") +
			".sized.deepest { font-size: " + nested(32) + "; }\n" +
			".sized.too_deep { font-size: " + nested(33) + "; }\n" +
			".sized.too_deep_bound { font-size: clamp(" + nested(32) + ", 30px, 40px); }\n" +
			".sized.far_too_deep { font-size: " + nested(1000) + "; }\n" +
			".sized.negative { font-size: clamp(calc(1px + 1vw), -5px, calc(1px + 1vw)); }\n" +
			".sized.plain_negative { font-size: -5px; }\n";
	UITree t(css.utf8().get_data());
	auto size_of = [&](const char *p_classes) {
		int64_t id = t.add(t.body, "div", p_classes);
		t.step();
		return t.style(id).font_size;
	};
	CHECK(size_of("sized deepest") == 20.0f);
	CHECK(size_of("sized plain_negative") == 18.0f);
	CHECK(size_of("sized negative") == 0.0f);
	CHECK(size_of("sized too_deep") == 18.0f);
	CHECK(size_of("sized too_deep_bound") == 18.0f);
	CHECK(size_of("sized far_too_deep") == 18.0f);
}

} // namespace TestAstraUICss
