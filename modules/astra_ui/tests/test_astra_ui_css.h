#pragma once

#include "tests/test_macros.h"

#include "../astra_ui_abi.h"
#include "../nodes/astra_ui_root.h"
#include "astra_ui_frame_probe.h"

#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"
#include "tests/test_utils.h"

#include <cstring>

// CSS behaviour of Astra.UI seen through its C ABI, the same surface the managed runtime uses: build panels,
// set a stylesheet, feed the pointer, step a frame, then read the panel's computed style back.
namespace TestAstraUICss {

struct UITree {
	int64_t root = 0;
	int64_t body = 0;

	explicit UITree(const char *p_css, uint64_t p_canvas_item = 0) {
		root = astra_ui_create_root(p_canvas_item);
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

TEST_CASE("[AstraUI] text-shadow parses a list, so four shadows make an outline") {
	UITree t(R"(
.outline { text-shadow: -1px -1px 0 #000, 1px -1px 0 #000000, -1px 1px 0 #000, 1px 1px 0 #ff0000; }
.glow { text-shadow: 0 2px 6px rgba(0, 255, 0, 0.5), 3px 4px #0000ff; }
.color-first { text-shadow: #ff0000 1px 2px; }
.none { text-shadow: 1px 1px #000; }
.none { text-shadow: none; }
.bad { text-shadow: 5px 6px #ff0000; }
.bad { text-shadow: 1px 1px #000, 2px #000; }
.bad { text-shadow: 1px; }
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

TEST_CASE("[AstraUI] A text-shadow without a color follows the text color") {
	UITree t(R"(
.hud { text-shadow: 1px 2px 3px, 4px 5px #ff0000; }
.keyword { text-shadow: currentColor 1px 1px; }
)");
	int64_t hud = t.add(t.body, "div", "hud");
	int64_t text = t.add(hud, "label", "", "x");
	int64_t keyword = t.add(t.body, "label", "keyword", "x");
	t.step();
	for (int64_t id : { hud, text }) {
		const AstraUIStyle s = t.style(id);
		REQUIRE(s.text_shadow_count == 2);
		CHECK(s.text_shadow_blur[0] == 3.0f);
		CHECK(s.text_shadow_color[0].a < 0.0f); // Stands for the text color, also for whoever inherits it.
		CHECK(s.text_shadow_color[1].a == 1.0f);
	}
	REQUIRE(t.style(keyword).text_shadow_count == 1);
	CHECK(t.style(keyword).text_shadow_color[0].a < 0.0f);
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

static bool is_near(float p_a, float p_b) {
	return Math::abs(p_a - p_b) < 0.002f;
}

TEST_CASE("[AstraUI] An animation passes through its keyframes at the right times") {
	UITree t(R"(
@keyframes grow {
	0% { width: 100px; background-color: #000000; opacity: 0; transform: translate(0px, 10px); }
	50% { width: 200px; transform: scale(3); }
	100% { width: 400px; background-color: #ffffff; opacity: 1; transform: none; }
}
.box { width: 10px; height: 10px; background-color: #ff0000; animation: grow 2s linear; }
)");
	int64_t box = t.add(t.body, "div", "box");
	t.step();
	CHECK(t.style(box).width.value == 100.0f);
	CHECK(t.width(box) == 100.0f);
	CHECK(is_rgb(t.style(box).background_color, 0.0f, 0.0f, 0.0f));
	CHECK(t.style(box).transform_y == 10.0f);
	CHECK(t.style(box).transform_scale == 1.0f);
	t.step(0.5f); // 25%
	CHECK(is_near(t.style(box).width.value, 150.0f));
	CHECK(is_near(t.style(box).opacity, 0.25f));
	CHECK(is_near(t.style(box).transform_scale, 2.0f));
	CHECK(is_near(t.style(box).transform_y, 5.0f));
	t.step(0.5f); // 50%
	CHECK(is_near(t.style(box).width.value, 200.0f));
	CHECK(t.width(box) == 200.0f);
	// The middle keyframe doesn't set the color, so it runs from the first to the last.
	CHECK(is_rgb(t.style(box).background_color, 0.5f, 0.5f, 0.5f));
	CHECK(is_near(t.style(box).transform_scale, 3.0f));
	t.step(0.5f); // 75%
	CHECK(is_near(t.style(box).width.value, 300.0f));
	t.step(0.4999f);
	CHECK(t.style(box).width.value > 399.0f);
	CHECK(is_rgb(t.style(box).background_color, 1.0f, 1.0f, 1.0f));
	// Without a fill mode the panel's own style is back after the end.
	t.step(0.1f);
	CHECK(t.style(box).width.value == 10.0f);
	CHECK(t.width(box) == 10.0f);
	CHECK(is_rgb(t.style(box).background_color, 1.0f, 0.0f, 0.0f));
	CHECK(t.style(box).opacity == 1.0f);
}

TEST_CASE("[AstraUI] Animation iteration count and direction") {
	UITree t(R"(
@keyframes fade { from { opacity: 0; } to { opacity: 1; } }
.box { opacity: 0.5; animation: fade 1s linear; }
.pulse { animation: fade 1s linear infinite alternate; }
.reverse { animation-direction: reverse; }
.twice { animation-iteration-count: 2; }
.alt-reverse { animation: fade 1s linear infinite alternate-reverse; }
)");
	int64_t pulse = t.add(t.body, "div", "box pulse");
	int64_t reverse = t.add(t.body, "div", "box reverse");
	int64_t twice = t.add(t.body, "div", "box twice");
	int64_t alt_reverse = t.add(t.body, "div", "box alt-reverse");
	t.step();
	t.step(0.25f);
	CHECK(is_near(t.style(pulse).opacity, 0.25f));
	CHECK(is_near(t.style(reverse).opacity, 0.75f));
	CHECK(is_near(t.style(alt_reverse).opacity, 0.75f));
	t.step(1.0f); // 1.25 s
	CHECK(is_near(t.style(pulse).opacity, 0.75f));
	CHECK(t.style(reverse).opacity == 0.5f);
	CHECK(is_near(t.style(twice).opacity, 0.25f));
	CHECK(is_near(t.style(alt_reverse).opacity, 0.25f));
	t.step(1.0f); // 2.25 s
	CHECK(is_near(t.style(pulse).opacity, 0.25f));
	CHECK(t.style(twice).opacity == 0.5f);
	t.step(3601.0f);
	CHECK(is_near(t.style(pulse).opacity, 0.75f));
}

TEST_CASE("[AstraUI] Animation delay and fill mode") {
	UITree t(R"(
@keyframes fade { from { opacity: 0; } to { opacity: 0.8; } }
.box { opacity: 0.5; animation: fade 1s linear 1s; }
.forwards { animation-fill-mode: forwards; }
.backwards { animation-fill-mode: backwards; }
.both { animation-fill-mode: both; }
.back-and-forth { animation: fade 1s linear 1s 2 alternate forwards; }
.instant { animation: fade 0s forwards; }
.late { animation-delay: -500ms; }
)");
	int64_t none = t.add(t.body, "div", "box");
	int64_t forwards = t.add(t.body, "div", "box forwards");
	int64_t backwards = t.add(t.body, "div", "box backwards");
	int64_t both = t.add(t.body, "div", "box both");
	int64_t back_and_forth = t.add(t.body, "div", "box back-and-forth");
	int64_t instant = t.add(t.body, "div", "box instant");
	int64_t late = t.add(t.body, "div", "box late");
	t.step();
	CHECK(is_near(t.style(late).opacity, 0.4f)); // A negative delay starts part of the way through.
	t.step(0.5f);
	CHECK(t.style(none).opacity == 0.5f);
	CHECK(t.style(forwards).opacity == 0.5f);
	CHECK(t.style(backwards).opacity == 0.0f);
	CHECK(t.style(both).opacity == 0.0f);
	CHECK(t.style(instant).opacity == 0.8f);
	t.step(1.0f); // Half of the animation.
	CHECK(is_near(t.style(none).opacity, 0.4f));
	CHECK(is_near(t.style(both).opacity, 0.4f));
	for (int i = 0; i < 3; ++i) {
		t.step(10.0f);
		CHECK(t.style(none).opacity == 0.5f);
		CHECK(t.style(forwards).opacity == 0.8f);
		CHECK(t.style(backwards).opacity == 0.5f);
		CHECK(t.style(both).opacity == 0.8f);
		CHECK(t.style(back_and_forth).opacity == 0.0f);
	}
}

TEST_CASE("[AstraUI] Animation timing functions ease between two keyframes") {
	UITree t(R"(
@keyframes fade { from { opacity: 0; } to { opacity: 1; } }
@keyframes steps { from { opacity: 0; } 50% { opacity: 0.5; } to { opacity: 1; } }
.ease { animation: fade 1s; }
.in { animation: fade 1s ease-in; }
.out { animation: fade 1s ease-out; }
.in-out { animation: fade 1s ease-in-out; }
.linear { animation: fade 1s; animation-timing-function: linear; }
.per-frame { animation: steps 1s ease-in; }
)");
	int64_t ease = t.add(t.body, "div", "ease");
	int64_t in = t.add(t.body, "div", "in");
	int64_t out = t.add(t.body, "div", "out");
	int64_t in_out = t.add(t.body, "div", "in-out");
	int64_t linear = t.add(t.body, "div", "linear");
	int64_t per_frame = t.add(t.body, "div", "per-frame");
	t.step();
	t.step(0.25f);
	CHECK(is_near(t.style(ease).opacity, 0.4085f));
	CHECK(is_near(t.style(in_out).opacity, 0.1292f));
	CHECK(is_near(t.style(linear).opacity, 0.25f));
	CHECK(is_near(t.style(per_frame).opacity, 0.3154f * 0.5f)); // Halfway to the 50% keyframe.
	t.step(0.25f);
	CHECK(is_near(t.style(ease).opacity, 0.8024f));
	CHECK(is_near(t.style(in).opacity, 0.3154f));
	CHECK(is_near(t.style(out).opacity, 0.6846f));
	CHECK(is_near(t.style(in_out).opacity, 0.5f));
	CHECK(is_near(t.style(per_frame).opacity, 0.5f));
}

TEST_CASE("[AstraUI] Animation parsing: longhands, missing ends, selector lists, variables, @media") {
	UITree t(R"(
:root { --peak: 0.9; }
@keyframes dip { 25%, 75% { opacity: 0.2; } }
@keyframes to-var { to { opacity: var(--peak); } }
@keyframes sized { to { opacity: 0.1; } }
@media (max-width: 500px) { @keyframes sized { to { opacity: 0.7; } } }
.dip { opacity: 0.6; animation-name: dip; animation-duration: 1000ms; animation-timing-function: linear; }
.var { animation: linear both to-var 1s; }
.sized { animation: sized 1s forwards; }
.unknown { opacity: 0.6; animation: nothing 1s infinite; }
.bad { opacity: 0.6; animation: dip 1s bogus words; }
.off { animation: none; }
)");
	int64_t dip = t.add(t.body, "div", "dip");
	int64_t var = t.add(t.body, "div", "var");
	int64_t sized = t.add(t.body, "div", "sized");
	int64_t unknown = t.add(t.body, "div", "unknown");
	int64_t bad = t.add(t.body, "div", "bad");
	int64_t off = t.add(t.body, "div", "dip off");
	int64_t inline_box = t.add(t.body, "div", "");
	astra_ui_panel_set_inline_css(t.root, inline_box, "opacity: 0.6; animation: dip 1s linear");
	t.step();
	CHECK(is_near(t.style(dip).opacity, 0.6f));
	t.step(0.125f);
	CHECK(is_near(t.style(dip).opacity, 0.4f)); // From the panel's own value to 0.2.
	CHECK(is_near(t.style(inline_box).opacity, 0.4f));
	t.step(0.375f);
	CHECK(is_near(t.style(dip).opacity, 0.2f));
	CHECK(t.style(unknown).opacity == 0.6f);
	CHECK(t.style(bad).opacity == 0.6f);
	CHECK(t.style(off).opacity == 0.6f);
	t.step(0.375f);
	CHECK(is_near(t.style(dip).opacity, 0.4f));
	t.step(1.0f);
	CHECK(is_near(t.style(var).opacity, 0.9f));
	CHECK(is_near(t.style(sized).opacity, 0.1f));
	astra_ui_root_set_css_var(t.root, "--peak", "0.3");
	astra_ui_root_set_viewport_size(t.root, 400.0f, 600.0f);
	t.step();
	CHECK(is_near(t.style(var).opacity, 0.3f));
	CHECK(is_near(t.style(sized).opacity, 0.7f));
}

TEST_CASE("[AstraUI] An animation restarts only when its name changes") {
	UITree t(R"(
@keyframes fade { from { opacity: 0; } to { opacity: 1; } }
@keyframes grow { from { width: 100px; } to { width: 200px; } }
.box { width: 50px; height: 50px; animation: fade 1s linear forwards; }
.box:hover { background-color: #ff0000; }
.red { background-color: #ff0000; }
.slow { animation-duration: 2s; }
.grow { animation-name: grow; }
.still { animation-name: none; }
)");
	int64_t box = t.add(t.body, "div", "box");
	t.step();
	t.step(0.5f);
	CHECK(is_near(t.style(box).opacity, 0.5f));
	astra_ui_panel_set_meta(t.root, box, "div", "", "box red");
	t.step(0.25f);
	CHECK(is_near(t.style(box).opacity, 0.75f));
	t.move(10.0f, 10.0f);
	REQUIRE(is_rgb(t.style(box).background_color, 1.0f, 0.0f, 0.0f));
	CHECK(is_near(t.style(box).opacity, 0.75f));
	astra_ui_panel_set_meta(t.root, box, "div", "", "box slow");
	t.step();
	CHECK(is_near(t.style(box).opacity, 0.375f)); // The same 0.75 s of a longer animation.
	t.step(5.0f);
	CHECK(t.style(box).opacity == 1.0f);
	astra_ui_panel_set_meta(t.root, box, "div", "", "box");
	t.step();
	CHECK(t.style(box).opacity == 1.0f); // Finished, and it stays finished.

	astra_ui_panel_set_meta(t.root, box, "div", "", "box grow");
	t.step(0.5f); // The frame that starts it shows its beginning.
	CHECK(t.width(box) == 100.0f);
	t.step(0.5f);
	CHECK(t.width(box) == 150.0f);
	astra_ui_panel_set_meta(t.root, box, "div", "", "box still");
	t.step();
	CHECK(t.width(box) == 50.0f);
	CHECK(t.style(box).opacity == 1.0f);

	astra_ui_panel_set_meta(t.root, box, "div", "", "box grow");
	t.step();
	t.step(0.5f);
	AstraUIStyle s{};
	astra_ui_style_default(&s);
	s.width = { 30.0f, ASTRA_UI_UNIT_PX };
	astra_ui_panel_set_style(t.root, box, &s); // A style struct has no animation.
	t.step(0.1f);
	CHECK(t.width(box) == 30.0f);
}

TEST_CASE("[AstraUI] An animation leaves a transition alone, and children inherit the animated color") {
	UITree t(R"(
@keyframes flash { from { color: #ffffff; } to { color: #ff0000; } }
.menu { color: #000000; }
.flash { animation: flash 1s linear; transition: 4s; }
)");
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t text = t.add(menu, "label", "", "Hello");
	t.step();
	REQUIRE(is_rgb(t.style(text).text_color, 0.0f, 0.0f, 0.0f));
	astra_ui_panel_set_meta(t.root, menu, "div", "", "menu flash");
	t.step();
	CHECK(is_rgb(t.style(text).text_color, 1.0f, 1.0f, 1.0f));
	t.step(0.5f);
	CHECK(is_rgb(t.style(text).text_color, 1.0f, 0.5f, 0.5f));
	// The transition had nothing to do, so it doesn't ease back from the animated color.
	t.step(1.0f);
	CHECK(is_rgb(t.style(menu).text_color, 0.0f, 0.0f, 0.0f));
	CHECK(is_rgb(t.style(text).text_color, 0.0f, 0.0f, 0.0f));
}

TEST_CASE("[SceneTree][AstraUI] Panels that don't animate aren't touched each frame") {
	RID canvas_item = RenderingServer::get_singleton()->canvas_item_create();
	{
		UITree t(R"(
@keyframes fade { from { opacity: 0.2; } to { opacity: 1; } }
@keyframes grow { from { width: 10px; } to { width: 20px; } }
.box { width: 50px; height: 50px; background-color: #ff0000; }
.fade { animation: fade 1s linear; }
.grow { animation: grow 1s linear forwards; }
.hidden { display: none; }
)",
				canvas_item.get_id());
		int64_t still = t.add(t.body, "div", "box", "Hello");
		t.step();
		t.step(0.1f);
		AstraUIFrameProbe probe = astra_ui_test_step(t.root, still, 0.1f);
		CHECK_FALSE(probe.panel_animates);
		CHECK_FALSE(probe.panel_dirty);
		CHECK_FALSE(probe.paint_dirty);
		CHECK_FALSE(probe.layout_dirty);

		int64_t fading = t.add(t.body, "div", "box fade");
		int64_t child = t.add(fading, "label", "", "Hello");
		t.step();
		t.step(0.5f);
		CHECK(is_near(astra_ui_test_step(t.root, child, 0.0f).painted_opacity, 0.6f)); // It fades with its parent.
		probe = astra_ui_test_step(t.root, fading, 0.1f);
		CHECK(probe.panel_animates);
		CHECK(probe.panel_dirty);
		CHECK(probe.paint_dirty);
		CHECK_FALSE(probe.layout_dirty); // Opacity needs no layout.
		CHECK_FALSE(astra_ui_test_step(t.root, still, 0.0f).panel_dirty);

		// A finished animation is as quiet as none, also when it holds its last frame.
		astra_ui_panel_set_meta(t.root, fading, "div", "", "box grow");
		t.step();
		t.step(0.5f);
		CHECK(astra_ui_test_step(t.root, fading, 0.1f).layout_dirty);
		t.step(1.0f);
		CHECK(t.width(fading) == 20.0f);
		probe = astra_ui_test_step(t.root, fading, 0.1f);
		CHECK_FALSE(probe.panel_dirty);
		CHECK_FALSE(probe.paint_dirty);
		CHECK_FALSE(probe.layout_dirty);

		// So is one on a hidden panel.
		astra_ui_panel_set_meta(t.root, fading, "div", "", "box fade hidden");
		t.step();
		probe = astra_ui_test_step(t.root, fading, 0.1f);
		CHECK(probe.panel_animates);
		CHECK_FALSE(probe.paint_dirty);
	}
	RenderingServer::get_singleton()->free_rid(canvas_item);
}

TEST_CASE("[AstraUI] Sizes in different units animate smoothly where both are lengths") {
	UITree t(R"(
@keyframes load { from { width: 0; } to { width: 100%; } }
@keyframes unload { from { width: 50%; } to { width: 0px; } }
@keyframes open { from { width: 100px; } to { width: 50%; } }
@keyframes view { from { width: 10vw; } to { width: 180px; } }
@keyframes unknown { from { width: auto; } to { width: 100px; } }
@keyframes tall { from { height: 20px; } to { height: 50%; } }
.parent { width: 420px; padding: 10px; align-items: flex-start; }
.fixed { height: 220px; }
.box { width: 30px; height: 10px; }
.load { animation: load 1s linear; }
.unload { animation: unload 1s linear; }
.open { animation: open 1s linear forwards; }
.view { animation: view 1s linear; }
.unknown { animation: unknown 1s linear; }
.tall { animation: tall 1s linear; }
)");
	int64_t parent = t.add(t.body, "div", "parent fixed");
	int64_t load = t.add(parent, "div", "box load");
	int64_t unload = t.add(parent, "div", "box unload");
	int64_t open = t.add(parent, "div", "box open");
	int64_t view = t.add(parent, "div", "box view");
	int64_t unknown = t.add(parent, "div", "box unknown");
	int64_t tall = t.add(parent, "div", "box tall");
	int64_t in_auto = t.add(t.add(t.body, "div", "parent"), "div", "box tall");
	t.step();
	CHECK(t.width(load) == 0.0f);
	CHECK(t.width(unload) == 200.0f);
	for (int i = 1; i <= 9; ++i) {
		t.step(0.1f);
		CHECK(Math::abs(t.width(load) - 40.0f * i) <= 1.0f);
		CHECK(Math::abs(t.width(unload) - 20.0f * (10 - i)) <= 1.0f);
		CHECK(Math::abs(t.width(open) - (100.0f + 10.0f * i)) <= 1.0f); // To half of the parent's 400 px inside.
		CHECK(Math::abs(t.width(view) - (80.0f + 10.0f * i)) <= 1.0f);
	}
	CHECK(is_near(t.style(tall).height.value, 92.0f));
	// Nothing lies between auto and a length, or a percentage of a parent without a height. They switch halfway.
	CHECK(t.style(unknown).width.value == 100.0f);
	CHECK(t.style(in_auto).height.unit == ASTRA_UI_UNIT_PERCENT);
	t.step(1.0f);
	CHECK(t.style(open).width.unit == ASTRA_UI_UNIT_PERCENT); // The end is the keyframe itself, so it follows the parent.
	CHECK(t.width(open) == 200.0f);
}

TEST_CASE("[SceneTree][AstraUI] Scale 0 draws nothing, and a small scale is drawn small") {
	RID canvas_item = RenderingServer::get_singleton()->canvas_item_create();
	{
		UITree t(R"(
@keyframes appear { from { transform: scale(0); } to { transform: scale(1); } }
@keyframes vanish { to { transform: scale(0); } }
.box { width: 1000px; height: 50px; background-color: #ff0000; }
.appear { animation: appear 1s linear; }
.vanish { animation: vanish 1s linear forwards; }
)",
				canvas_item.get_id());
		int64_t appear = t.add(t.body, "div", "box appear");
		int64_t vanish = t.add(t.body, "div", "box vanish");
		auto painted = [&](int64_t p_id) { return astra_ui_test_step(t.root, p_id, 0.0f).painted_width; };
		t.step();
		CHECK(painted(appear) == 0.0f);
		CHECK(painted(vanish) == 1000.0f);
		t.step(0.005f);
		CHECK(Math::abs(painted(appear) - 5.0f) < 0.1f);
		t.step(0.495f);
		CHECK(Math::abs(painted(appear) - 500.0f) < 0.1f);
		t.step(2.0f);
		CHECK(painted(appear) == 1000.0f);
		CHECK(painted(vanish) == 0.0f);
		t.step(2.0f);
		CHECK(painted(vanish) == 0.0f);
	}
	RenderingServer::get_singleton()->free_rid(canvas_item);
}

TEST_CASE("[AstraUI] A panel at scale 0 takes no pointer") {
	UITree t(".menu { width: 100px; height: 100px; } .item { width: 50px; height: 50px; } .gone { transform: scale(0); }");
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t item = t.add(menu, "div", "item");
	t.step();
	t.move(10.0f, 10.0f);
	CHECK(astra_ui_root_get_hovered_panel(t.root) == item);
	astra_ui_panel_set_meta(t.root, menu, "div", "", "menu gone");
	t.step();
	t.move(11.0f, 11.0f);
	const int64_t hovered = astra_ui_root_get_hovered_panel(t.root);
	CHECK(hovered != item);
	CHECK(hovered != menu);
}

TEST_CASE("[SceneTree][AstraUI] An animation inside a hidden parent marks nothing dirty") {
	RID canvas_item = RenderingServer::get_singleton()->canvas_item_create();
	{
		UITree t(R"(
@keyframes grow { from { width: 10px; background-color: #ff0000; } to { width: 20px; background-color: #0000ff; } }
.grow { height: 10px; animation: grow 1s linear infinite; }
.hidden { display: none; }
)",
				canvas_item.get_id());
		int64_t menu = t.add(t.body, "div", "");
		int64_t box = t.add(t.add(menu, "div", ""), "div", "grow");
		t.step();
		t.step(0.5f);
		CHECK(t.width(box) == 15.0f);
		astra_ui_panel_set_meta(t.root, menu, "div", "", "hidden");
		t.step(0.1f);
		for (int i = 0; i < 3; ++i) {
			const AstraUIFrameProbe probe = astra_ui_test_step(t.root, box, 0.1f);
			CHECK(probe.panel_animates);
			CHECK_FALSE(probe.paint_dirty);
			CHECK_FALSE(probe.layout_dirty);
		}
		astra_ui_panel_set_meta(t.root, menu, "div", "", "");
		t.step();
		CHECK(t.width(box) == 10.0f);
		t.step(0.5f);
		CHECK(t.width(box) == 15.0f);
	}
	RenderingServer::get_singleton()->free_rid(canvas_item);
}

TEST_CASE("[AstraUI] An animation starts again when its panel is shown or attached again") {
	UITree t(R"(
@keyframes fade { from { opacity: 0; } to { opacity: 1; } }
.box { opacity: 0.5; animation: fade 1s linear forwards; }
.hidden { display: none; }
.red { background-color: #ff0000; }
)");
	int64_t menu = t.add(t.body, "div", "");
	int64_t box = t.add(menu, "div", "box");
	auto play = [&](float p_from) {
		CHECK(is_near(t.style(box).opacity, p_from));
		t.step(0.25f);
		CHECK(is_near(t.style(box).opacity, p_from + 0.25f));
	};
	t.step();
	play(0.0f);
	astra_ui_panel_set_meta(t.root, menu, "div", "", "red");
	astra_ui_panel_set_meta(t.root, box, "div", "", "box red");
	t.step();
	play(0.25f); // Other changes don't restart it.
	t.step(5.0f);
	CHECK(t.style(box).opacity == 1.0f);

	astra_ui_panel_set_meta(t.root, box, "div", "", "box hidden");
	t.step(0.1f);
	astra_ui_panel_set_meta(t.root, box, "div", "", "box");
	t.step(0.1f);
	play(0.0f);

	astra_ui_panel_set_meta(t.root, menu, "div", "", "hidden");
	t.step(0.1f);
	astra_ui_panel_set_meta(t.root, menu, "div", "", "");
	t.step(0.1f);
	play(0.0f);

	astra_ui_panel_remove_child(t.root, t.body, menu);
	t.step(0.1f);
	astra_ui_panel_append_child(t.root, t.body, menu);
	t.step(0.1f);
	play(0.0f);

	// Attached again before the next frame, as part of its parent.
	astra_ui_panel_remove_child(t.root, t.body, menu);
	astra_ui_panel_append_child(t.root, t.body, menu);
	t.step(0.1f);
	play(0.0f);
}

TEST_CASE("[AstraUI] A transition runs on unseen under an animation of the same property") {
	UITree t(R"(
@keyframes fade { from { opacity: 0; } to { opacity: 1; } }
.box { opacity: 1; transition: 1s; }
.dim { opacity: 0.2; }
.fade { animation: fade 1s linear; }
)");
	int64_t animated = t.add(t.body, "div", "box");
	int64_t plain = t.add(t.body, "div", "box");
	t.step();
	t.step(0.1f);
	astra_ui_panel_set_meta(t.root, animated, "div", "", "box dim fade");
	astra_ui_panel_set_meta(t.root, plain, "div", "", "box dim");
	t.step();
	for (int i = 1; i <= 9; ++i) {
		t.step(0.1f);
		CHECK(is_near(t.style(animated).opacity, 0.1f * i));
	}
	CHECK(t.style(plain).opacity > 0.25f); // Still on its way to 0.2.
	for (int i = 0; i < 3; ++i) {
		t.step(0.11f);
		CHECK(t.style(animated).opacity == t.style(plain).opacity);
	}
}

TEST_CASE("[AstraUI] Reloading the stylesheet without the @keyframes ends the animation") {
	const char *box_css = ".box { width: 50px; height: 50px; animation: grow 1s linear infinite; }";
	const String with_keyframes = String("@keyframes grow { from { width: 100px; } to { width: 200px; } } ") + box_css;
	UITree t(with_keyframes.utf8().get_data());
	int64_t box = t.add(t.body, "div", "box");
	t.step();
	t.step(0.5f);
	CHECK(t.width(box) == 150.0f);
	astra_ui_root_set_stylesheet(t.root, box_css);
	t.step(0.1f);
	CHECK(t.width(box) == 50.0f);
	t.step(0.1f);
	CHECK(t.width(box) == 50.0f);
	astra_ui_root_set_stylesheet(t.root, with_keyframes.utf8().get_data());
	t.step(0.1f);
	CHECK(t.width(box) == 100.0f);
}

TEST_CASE("[AstraUI] Destroying panels in the middle of their animation") {
	UITree t(R"(
@keyframes grow { from { width: 100px; } to { width: 200px; } }
.box { height: 50px; animation: grow 1s linear infinite; }
)");
	int64_t parent = t.add(t.body, "div", "box");
	int64_t child = t.add(parent, "div", "box");
	int64_t other = t.add(t.body, "div", "box");
	t.step();
	t.step(0.25f);
	astra_ui_destroy_panel(t.root, child);
	t.step(0.25f);
	CHECK(t.width(parent) == 150.0f);
	t.add(parent, "div", "box");
	t.step();
	astra_ui_destroy_panel(t.root, parent);
	t.step(0.25f);
	CHECK(t.width(other) == 175.0f);
	AstraUIStyle s{};
	CHECK(astra_ui_panel_get_computed_style(t.root, parent, &s) == 0);
}

TEST_CASE("[SceneTree][AstraUI] Only glass drawn after a visible faded label copies the screen") {
	RID canvas_item = RenderingServer::get_singleton()->canvas_item_create();
	RID other_canvas_item = RenderingServer::get_singleton()->canvas_item_create();
	RID material = RenderingServer::get_singleton()->material_create();
	{
		const char *css = R"(
.box { width: 100px; height: 30px; }
.glass { backdrop-filter: blur(8px); }
.label { text-shadow: 1px 1px 0 #000000; }
.faded { opacity: 0.5; }
.hidden { display: none; }
.clip { overflow: hidden; }
)";
		UITree t(css, canvas_item.get_id());
		UITree other(css, other_canvas_item.get_id());
		astra_ui_root_set_water_cursor_enabled(t.root, 1);
		int64_t before = t.add(t.body, "div", "box glass");
		int64_t menu = t.add(t.body, "div", "");
		int64_t label = t.add(menu, "label", "box label", "Hi");
		int64_t clip = t.add(t.body, "div", "box clip");
		int64_t clipped = t.add(clip, "div", "box glass");
		int64_t plain = t.add(t.body, "div", "box");
		astra_ui_panel_set_material(t.root, plain, material.get_id());
		int64_t after = t.add(t.body, "div", "box glass");
		int64_t last = t.add(t.body, "div", "box glass");
		int64_t elsewhere = other.add(other.body, "div", "box glass");
		auto copies = [](const UITree &p_tree, int64_t p_id) { return astra_ui_test_step(p_tree.root, p_id, 0.0f).copies_screen; };
		auto check_none = [&]() {
			for (int64_t id : { before, clipped, plain, after, last }) {
				CHECK_FALSE(copies(t, id));
			}
			CHECK_FALSE(copies(other, elsewhere));
			CHECK_FALSE(astra_ui_test_step(t.root, last, 0.0f).cursor_copies_screen);
		};
		t.move(5.0f, 5.0f);
		other.step();
		check_none();

		astra_ui_panel_set_meta(t.root, label, "label", "", "box label faded");
		t.step();
		other.step(); // Idle by itself, but its canvas may be the same.
		CHECK_FALSE(copies(t, before));
		CHECK(copies(t, clipped));
		CHECK_FALSE(copies(t, plain));
		CHECK(copies(t, after)); // The clipped one may be skipped, so it doesn't count.
		CHECK_FALSE(copies(t, last)); // Shares the copy, as it does without a faded label.
		CHECK(copies(other, elsewhere));
		CHECK_FALSE(astra_ui_test_step(t.root, last, 0.0f).cursor_copies_screen);

		// Without glass after the label, the cursor is the first to read the screen.
		for (int64_t id : { clipped, after, last }) {
			astra_ui_panel_set_meta(t.root, id, "div", "", "box");
		}
		t.step();
		CHECK(astra_ui_test_step(t.root, last, 0.0f).cursor_copies_screen);
		for (int64_t id : { clipped, after, last }) {
			astra_ui_panel_set_meta(t.root, id, "div", "", "box glass");
		}

		SUBCASE("The fade ends") {
			astra_ui_panel_set_meta(t.root, label, "label", "", "box label");
		}
		SUBCASE("The label is hidden") {
			astra_ui_panel_set_meta(t.root, menu, "div", "", "hidden");
		}
		SUBCASE("The label is destroyed") {
			astra_ui_destroy_panel(t.root, label);
		}
		t.step();
		other.step();
		check_none();
	}
	{
		// A root that goes away takes its faded labels with it.
		const char *css = ".glass { width: 100px; height: 30px; backdrop-filter: blur(8px); } .faded { width: 100px; height: 30px; text-shadow: 1px 1px 0 #000000; opacity: 0.5; }";
		UITree t(css, canvas_item.get_id());
		int64_t glass = t.add(t.body, "div", "glass");
		{
			UITree other(css, other_canvas_item.get_id());
			other.add(other.body, "label", "faded", "Hi");
			other.step();
			t.step();
			CHECK(astra_ui_test_step(t.root, glass, 0.0f).copies_screen);
		}
		t.step();
		CHECK_FALSE(astra_ui_test_step(t.root, glass, 0.0f).copies_screen);
	}
	RenderingServer::get_singleton()->free_rid(material);
	RenderingServer::get_singleton()->free_rid(canvas_item);
	RenderingServer::get_singleton()->free_rid(other_canvas_item);
}

TEST_CASE("[AstraUI] A width animation doesn't feed back through a parent that shrinks to its content") {
	UITree t(R"(
@keyframes grow { from { width: 40px; } to { width: 100%; } }
.shrink { position: absolute; flex-direction: row; height: 20px; }
.block { width: 400px; }
.pinned { position: absolute; left: 10px; right: 10px; height: 20px; }
.sibling { width: 100px; height: 10px; flex-shrink: 0; }
.bar { height: 10px; flex-shrink: 0; animation: grow 1s linear; }
)");
	int64_t shrink = t.add(t.body, "div", "shrink");
	t.add(shrink, "div", "sibling");
	int64_t in_shrink = t.add(shrink, "div", "bar");
	int64_t in_stretched = t.add(t.add(t.add(t.body, "div", "block"), "div", ""), "div", "bar");
	int64_t in_pinned = t.add(t.add(t.body, "div", "pinned"), "div", "bar");
	t.step();
	for (int i = 1; i <= 4; ++i) {
		t.step(0.1f);
		CHECK(t.width(in_shrink) == 40.0f); // Switches halfway instead.
		CHECK(Math::abs(t.width(in_stretched) - (40.0f + 36.0f * i)) <= 1.0f);
		CHECK(Math::abs(t.width(in_pinned) - (40.0f + 74.0f * i)) <= 1.0f); // To 780 px, 10 px from both sides.
	}
}

TEST_CASE("[AstraUI] text-shadow takes inherit and unset, and currentColor stays with each panel's own color") {
	UITree t(R"(
:root { --i: inherit; --cc: currentColor; }
.menu { color: #ff0000; text-shadow: 1px 1px var(--cc), 2px 2px #00ff00; }
.set { text-shadow: 5px 5px #000; }
.set.s { text-shadow: inherit; }
.set.u { text-shadow: unset; }
.set.v { text-shadow: var(--i); }
.set.s.again { text-shadow: 7px 7px #000; }
.bad { text-shadow: nonsense; }
.set.bad { text-shadow: nonsense; }
.blue { color: #0000ff; }
)");
	int64_t menu = t.add(t.body, "div", "menu");
	const char *inherits[] = { "set s", "set u", "set v", "bad", "", "blue" };
	for (const char *classes : inherits) {
		CAPTURE(String(classes));
		int64_t id = t.add(menu, "label", classes, "x");
		t.step();
		REQUIRE(t.style(id).text_shadow_count == 2);
		CHECK(t.style(id).text_shadow_color[0].a < 0.0f); // The color of the panel it is drawn on.
		CHECK(is_rgb(t.style(id).text_shadow_color[1], 0.0f, 1.0f, 0.0f));
	}
	int64_t again = t.add(menu, "label", "set s again", "x");
	int64_t set_bad = t.add(menu, "label", "set bad", "x");
	int64_t inlined = t.add(menu, "label", "set", "x");
	astra_ui_panel_set_inline_css(t.root, inlined, "text-shadow: inherit");
	int64_t outside = t.add(t.body, "label", "set s", "x");
	t.step();
	REQUIRE(t.style(again).text_shadow_count == 1);
	CHECK(t.style(again).text_shadow_x[0] == 7.0f);
	REQUIRE(t.style(set_bad).text_shadow_count == 1);
	CHECK(t.style(set_bad).text_shadow_x[0] == 5.0f);
	CHECK(t.style(inlined).text_shadow_count == 2);
	CHECK(t.style(outside).text_shadow_count == 0);
}

TEST_CASE("[SceneTree][AstraUI] currentColor and inherit work with animated colors") {
	RID canvas_item = RenderingServer::get_singleton()->canvas_item_create();
	{
		UITree t(R"(
@keyframes redden { from { color: #000000; } to { color: #ff0000; } }
@keyframes fill { from { background-color: #000000; border-color: currentColor; } to { background-color: currentColor; border-color: currentColor; } }
@keyframes back { from { color: #000000; } to { color: inherit; } }
.redden { color: #0000ff; animation: redden 1s linear forwards; }
.follow { background: linear-gradient(currentColor, currentColor); border-color: currentColor; box-shadow: 1px 1px 2px currentColor; }
.fill { color: #00ff00; animation: fill 1s linear forwards; }
.menu { color: #ff0000; }
.back { color: #0000ff; animation: back 1s linear forwards; }
.once { color: #0000ff; animation: redden 1s linear; }
)",
				canvas_item.get_id());
		int64_t redden = t.add(t.body, "div", "redden follow");
		int64_t child = t.add(redden, "div", "follow");
		int64_t fill = t.add(t.body, "div", "fill");
		int64_t back = t.add(t.add(t.body, "div", "menu"), "div", "back");
		int64_t once = t.add(t.body, "div", "once follow");
		t.step();
		t.step(0.5f);
		for (int64_t id : { redden, child, once }) {
			const AstraUIStyle s = t.style(id);
			CHECK(is_rgb(s.text_color, 0.5f, 0.0f, 0.0f));
			CHECK(is_rgb(s.background_color, 0.5f, 0.0f, 0.0f));
			CHECK(is_rgb(s.background_color_end, 0.5f, 0.0f, 0.0f));
			CHECK(is_rgb(s.border_color, 0.5f, 0.0f, 0.0f));
			CHECK(is_rgb(s.shadow_color, 0.5f, 0.0f, 0.0f));
		}
		CHECK(is_rgb(t.style(fill).background_color, 0.0f, 0.5f, 0.0f));
		CHECK(is_rgb(t.style(fill).border_color, 0.0f, 1.0f, 0.0f));
		CHECK(is_rgb(t.style(back).text_color, 0.5f, 0.0f, 0.0f));
		t.step(1.0f);
		CHECK(is_rgb(t.style(redden).background_color, 1.0f, 0.0f, 0.0f));
		CHECK(is_rgb(t.style(back).text_color, 1.0f, 0.0f, 0.0f));
		// Without a fill mode the panel's own color is back, in all of them.
		CHECK(is_rgb(t.style(once).text_color, 0.0f, 0.0f, 1.0f));
		CHECK(is_rgb(t.style(once).background_color, 0.0f, 0.0f, 1.0f));
		CHECK(is_rgb(t.style(once).shadow_color, 0.0f, 0.0f, 1.0f));
		// Nothing changes any more, so nothing is redrawn.
		t.step(0.1f);
		for (int64_t id : { redden, child, fill, back, once }) {
			const AstraUIFrameProbe probe = astra_ui_test_step(t.root, id, 0.1f);
			CHECK_FALSE(probe.panel_dirty);
			CHECK_FALSE(probe.paint_dirty);
		}
	}
	RenderingServer::get_singleton()->free_rid(canvas_item);
}

TEST_CASE("[AstraUI] A width animation is smooth inside a parent that its container sizes") {
	UITree t(R"(
@keyframes grow { from { width: 40px; } to { width: 100%; } }
.row { width: 600px; flex-direction: row; height: 20px; }
.label { width: 100px; height: 10px; flex-shrink: 0; }
.track { flex: 1 1 0; height: 20px; }
.grow_only { flex-grow: 1; height: 20px; }
.basis { flex-basis: 500px; flex-shrink: 0; height: 20px; }
.min { position: absolute; min-width: 500px; flex-direction: row; height: 20px; }
.shrink { height: 20px; flex-direction: row; }
.bar { height: 10px; flex-shrink: 0; animation: grow 1s linear forwards; }
)");
	int64_t bars[4];
	const char *parents[3] = { "track", "grow_only", "basis" };
	for (int i = 0; i < 3; ++i) {
		int64_t row = t.add(t.body, "div", "row");
		t.add(row, "div", "label");
		bars[i] = t.add(t.add(row, "div", parents[i]), "div", "bar");
	}
	int64_t min_parent = t.add(t.body, "div", "min");
	t.add(min_parent, "div", "label");
	bars[3] = t.add(min_parent, "div", "bar");
	// In a row, but sized by its content.
	int64_t row = t.add(t.body, "div", "row");
	int64_t shrink = t.add(row, "div", "shrink");
	t.add(shrink, "div", "label");
	int64_t in_shrink = t.add(shrink, "div", "bar");
	t.step();
	for (int i = 1; i <= 9; ++i) {
		t.step(0.1f);
		for (int k = 0; k < 4; ++k) {
			CAPTURE(k);
			CHECK(Math::abs(t.width(bars[k]) - (40.0f + 46.0f * i)) <= 1.0f);
		}
		if (i < 5) {
			CHECK(t.width(in_shrink) == 40.0f);
		}
	}
	t.step(0.2f);
	for (int k = 0; k < 3; ++k) {
		CHECK(t.width(bars[k]) == 500.0f);
	}
}

TEST_CASE("[AstraUI] A missing keyframe end that is currentColor takes the animated color") {
	UITree t(R"(
@keyframes to_blue { from { color: #ffffff; } to { color: #ffffff; border-color: #0000ff; background-color: #0000ff; } }
@keyframes from_blue { from { color: #ffffff; border-color: #0000ff; } to { color: #ffffff; } }
@keyframes still { to { border-color: #0000ff; } }
.c { color: #000000; border-color: currentColor; }
.to_blue { animation: to_blue 1s linear; }
.from_blue { animation: from_blue 1s linear forwards; }
.still { color: #ff0000; animation: still 1s linear; }
.own { background-color: #00ff00; }
)");
	int64_t to_blue = t.add(t.body, "div", "c own to_blue");
	int64_t from_blue = t.add(t.body, "div", "c from_blue");
	int64_t still = t.add(t.body, "div", "c still");
	t.step();
	CHECK(is_rgb(t.style(to_blue).border_color, 1.0f, 1.0f, 1.0f));
	CHECK(is_rgb(t.style(to_blue).background_color, 0.0f, 1.0f, 0.0f)); // Has a color of its own.
	CHECK(is_rgb(t.style(from_blue).border_color, 0.0f, 0.0f, 1.0f));
	CHECK(is_rgb(t.style(still).border_color, 1.0f, 0.0f, 0.0f));
	t.step(0.5f);
	CHECK(is_rgb(t.style(to_blue).border_color, 0.5f, 0.5f, 1.0f));
	CHECK(is_rgb(t.style(from_blue).border_color, 0.5f, 0.5f, 1.0f));
	CHECK(is_rgb(t.style(still).border_color, 0.5f, 0.0f, 0.5f));
	t.step(1.0f);
	CHECK(is_rgb(t.style(to_blue).border_color, 0.0f, 0.0f, 0.0f)); // The panel's own again.
	CHECK(is_rgb(t.style(from_blue).border_color, 1.0f, 1.0f, 1.0f));
}

TEST_CASE("[AstraUI] Relative font sizes hold during an animation, also when the viewport changes") {
	UITree t(R"(
@keyframes load { from { width: 10vmin; font-size: max(50px, 9vmax); } to { width: 200px; font-size: 5vmin; } }
@keyframes tint { from { color: #000000; } to { color: #ff0000; } }
.menu { font-size: clamp(10px, max(2vmin, 1vw), 40px); }
.load { height: 20px; animation: load 1s linear; }
.own { font-size: min(200%, 5vmax); }
.tint { font-size: max(1em, 3vmin); border-color: currentColor; animation: tint 1s linear; }
)");
	astra_ui_root_set_viewport_size(t.root, 1000.0f, 800.0f);
	int64_t menu = t.add(t.body, "div", "menu");
	int64_t load = t.add(menu, "label", "load", "x");
	int64_t own = t.add(menu, "label", "load own", "x");
	int64_t tint = t.add(menu, "label", "tint", "x");
	t.step();
	t.step(0.5f);
	// A font-size in a keyframe is ignored, so each panel keeps its own.
	CHECK(t.style(load).font_size == 16.0f);
	CHECK(t.style(own).font_size == 32.0f);
	CHECK(t.style(tint).font_size == 24.0f);
	CHECK(t.width(load) == 140.0f); // 80 to 200 px
	CHECK(is_rgb(t.style(tint).border_color, 0.5f, 0.0f, 0.0f));

	astra_ui_root_set_viewport_size(t.root, 600.0f, 1000.0f);
	t.step(0.25f);
	CHECK(t.style(load).font_size == 12.0f);
	CHECK(t.style(own).font_size == 24.0f);
	CHECK(t.style(tint).font_size == 18.0f);
	CHECK(t.width(load) == 165.0f); // 60 to 200 px
	CHECK(is_rgb(t.style(tint).border_color, 0.75f, 0.0f, 0.0f)); // And the animation goes on.
	t.step(1.0f);
	CHECK(t.style(load).font_size == 12.0f);
	CHECK(t.style(own).font_size == 24.0f);
	CHECK(t.style(tint).font_size == 18.0f);
}

TEST_CASE("[AstraUI] A width animation doesn't feed back through a growing parent that its content can widen") {
	for (int fps : { 20, 60, 240 }) {
		CAPTURE(fps);
		UITree t(R"(
@keyframes grow { from { width: 40px; } to { width: 100%; } }
.row { width: 600px; flex-direction: row; height: 20px; }
.scroll { overflow: scroll; }
.wrap { flex-wrap: wrap; }
.label { width: 100px; height: 10px; flex-shrink: 0; }
.track { flex-grow: 1; flex-direction: row; height: 20px; }
.rigid { flex-shrink: 0; }
.shorthand { flex: 1 0 auto; }
.zero { flex: 1 0 0; }
.sized { flex: 1 0 200px; }
.bar { height: 10px; flex-shrink: 0; animation: grow 1s linear forwards; }
)");
		auto add_bar = [&](const char *p_row, const char *p_track) {
			int64_t row = t.add(t.body, "div", p_row);
			t.add(row, "div", "label");
			int64_t track = t.add(row, "div", p_track);
			t.add(track, "div", "label");
			return t.add(track, "div", "bar");
		};
		const int64_t switching[] = {
			add_bar("row", "track rigid"),
			add_bar("row", "track shorthand"),
			add_bar("row scroll", "track"),
			add_bar("row wrap", "track rigid"),
			add_bar("row wrap", "track"),
		};
		const int64_t smooth[] = {
			add_bar("row", "track"),
			add_bar("row", "track zero"),
			add_bar("row", "track sized"),
			add_bar("row wrap", "track sized"),
		};
		t.step();
		for (int i = 1; i < fps; ++i) {
			t.step(1.0f / fps);
			if (i == fps / 4) {
				for (int64_t bar : switching) {
					CHECK(t.width(bar) == 40.0f);
				}
				for (int64_t bar : smooth) {
					CHECK(Math::abs(t.width(bar) - 155.0f) <= 1.0f); // A quarter of the way to 500 px.
				}
			}
			for (int64_t bar : switching) {
				REQUIRE(t.width(bar) <= 700.0f); // Never wider than at the end.
			}
			for (int64_t bar : smooth) {
				REQUIRE(t.width(bar) <= 501.0f);
			}
		}
	}
}

// Whether a rule inside "@media <query>" applies at a viewport size.
static bool media_applies(const char *p_query, float p_width, float p_height) {
	const String css = String(".box { font-size: 10px; }\n@media ") + p_query + " { .box { font-size: 20px; } }";
	UITree t(css.utf8().get_data());
	astra_ui_root_set_viewport_size(t.root, p_width, p_height);
	const int64_t box = t.add(t.body, "div", "box");
	t.step();
	return t.style(box).font_size == 20.0f;
}

TEST_CASE("[AstraUI] @media orientation: portrait includes a square viewport") {
	CHECK(media_applies("(orientation: portrait)", 1080, 1920));
	CHECK(media_applies("(orientation: portrait)", 800, 800));
	CHECK_FALSE(media_applies("(orientation: portrait)", 1920, 1080));
	CHECK(media_applies("(orientation: landscape)", 1920, 1080));
	CHECK_FALSE(media_applies("(orientation: landscape)", 800, 800));
	CHECK_FALSE(media_applies("(orientation: landscape)", 1080, 1920));
	CHECK(media_applies("( ORIENTATION :Portrait )", 1080, 1920));
	CHECK_FALSE(media_applies("(orientation: sideways)", 1080, 1920));
	CHECK_FALSE(media_applies("(orientation: sideways)", 1920, 1080));
}

TEST_CASE("[AstraUI] @media width and height bounds include their limit") {
	CHECK(media_applies("(min-width: 600px)", 600, 400));
	CHECK_FALSE(media_applies("(min-width: 600px)", 599, 400));
	CHECK(media_applies("(max-width: 600px)", 600, 400));
	CHECK_FALSE(media_applies("(max-width: 600px)", 601, 400));
	CHECK(media_applies("(max-width: 600)", 600, 400)); // Without a unit, as before.
	CHECK(media_applies("(min-height: 600px)", 400, 600));
	CHECK_FALSE(media_applies("(min-height: 600px)", 1000, 599));
	CHECK(media_applies("(max-height: 600px)", 1000, 600));
	CHECK_FALSE(media_applies("(max-height: 600px)", 400, 601));
	CHECK_FALSE(media_applies("(min-height: tall)", 1000, 1000));
}

TEST_CASE("[AstraUI] @media aspect-ratio bounds take W/H and a plain number") {
	CHECK(media_applies("(min-aspect-ratio: 16/9)", 1920, 1080));
	CHECK(media_applies("(max-aspect-ratio: 16 / 9)", 1920, 1080));
	CHECK(media_applies("(min-aspect-ratio: 16/9)", 2400, 1080));
	CHECK_FALSE(media_applies("(max-aspect-ratio: 16/9)", 2400, 1080));
	CHECK_FALSE(media_applies("(min-aspect-ratio: 16/9)", 1024, 768));
	CHECK(media_applies("(max-aspect-ratio: 3/4)", 1080, 1920));
	CHECK(media_applies("(min-aspect-ratio: 1.5)", 1200, 800));
	CHECK_FALSE(media_applies("(min-aspect-ratio: 1.5)", 1199, 800));
	for (const char *bad : { "(min-aspect-ratio: 16/)", "(min-aspect-ratio: /9)", "(min-aspect-ratio: 1/1/1)", "(min-aspect-ratio: -1/2)", "(min-aspect-ratio: 1px/2)", "(min-aspect-ratio: wide)", "(min-aspect-ratio:)" }) {
		CAPTURE(bad);
		CHECK_FALSE(media_applies(bad, 1920, 1080));
	}
}

TEST_CASE("[AstraUI] @media conditions joined by and all have to hold, one query of a list is enough") {
	const char *phone = "screen and (orientation: portrait) and (max-width: 600px)";
	CHECK(media_applies(phone, 400, 800));
	CHECK_FALSE(media_applies(phone, 700, 800));
	CHECK_FALSE(media_applies(phone, 400, 300));
	const char *window = "(min-width: 400px) AND (max-width: 800px)\n\tand (min-height: 300px)";
	CHECK(media_applies(window, 600, 300));
	CHECK_FALSE(media_applies(window, 300, 300));
	CHECK_FALSE(media_applies(window, 900, 300));
	CHECK_FALSE(media_applies(window, 600, 200));

	const char *list = "(max-width: 300px), all and (orientation: portrait) and (max-width: 600px) , (min-height: 2000px)";
	CHECK(media_applies(list, 300, 200));
	CHECK(media_applies(list, 600, 700));
	CHECK(media_applies(list, 3000, 2000));
	CHECK_FALSE(media_applies(list, 600, 500));

	CHECK(media_applies("screen", 800, 600));
	CHECK(media_applies("all", 800, 600));
	CHECK(media_applies("only screen and (min-width: 1px)", 800, 600));
	CHECK(media_applies("", 800, 600));
}

TEST_CASE("[AstraUI] An @media query that is not understood does not apply, and leaves the rest of its list alone") {
	for (const char *bad : { "print", "(hover: hover)", "(min-width: 1px) and (prefers-reduced-motion: reduce)", "(min-width: 1em)",
				 "(min-width: 1px) or (min-width: 2px)", "not print", "not all", "only", "and", "screen and", "and (min-width: 1px)",
				 "(min-width: 1px) and", "(min-width: 1px) and and (min-width: 1px)", "(min-width: 1px) (min-width: 1px)",
				 "screen (min-width: 1px)", "(min-width: 1px) and screen", "screen and all", "()", "(", ")", "(min-width: 1px", "min-width: 1px)",
				 "((min-width: 1px))", "(orientation)", "(width >= 1px)", ",", "(a: b, screen, c)" }) {
		CAPTURE(bad);
		CHECK_FALSE(media_applies(bad, 800, 600));
	}
	CHECK(media_applies("print, (hover: hover), (min-width: 1px)", 800, 600));
	CHECK(media_applies("screen, (nonsense", 800, 600));

	// The rules after it still count.
	UITree t(R"(
@media (hover: hover) { .box { font-size: 30px; } @media (min-width: 1px) { .box { font-size: 40px; } } }
.box { font-size: 12px; }
)");
	const int64_t box = t.add(t.body, "div", "box");
	t.step();
	CHECK(t.style(box).font_size == 12.0f);
}

TEST_CASE("[AstraUI] Nested @media needs the conditions of every level") {
	UITree t(R"(
.box { font-size: 10px; }
@media (orientation: portrait), (min-width: 1000px) {
	.box { font-size: 20px; }
	@media (min-height: 500px), (max-height: 100px) {
		.box { font-size: 30px; }
		@media (max-width: 1200px) { .box { font-size: 40px; } }
	}
	.after { font-size: 25px; }
}
.last { font-size: 15px; }
)");
	const int64_t box = t.add(t.body, "div", "box");
	const int64_t after = t.add(t.body, "div", "box after");
	const int64_t last = t.add(t.body, "div", "box after last");
	auto size_at = [&](int64_t p_panel, float p_width, float p_height) {
		astra_ui_root_set_viewport_size(t.root, p_width, p_height);
		t.step();
		return t.style(p_panel).font_size;
	};
	CHECK(size_at(box, 800, 600) == 10.0f); // The inner conditions alone don't count.
	CHECK(size_at(box, 300, 400) == 20.0f);
	CHECK(size_at(box, 1300, 600) == 30.0f);
	CHECK(size_at(box, 1300, 100) == 30.0f);
	CHECK(size_at(box, 1100, 600) == 40.0f);
	CHECK(size_at(box, 400, 600) == 40.0f);
	CHECK(size_at(after, 400, 600) == 25.0f);
	CHECK(size_at(after, 800, 600) == 10.0f);
	CHECK(size_at(last, 400, 600) == 15.0f);
}

TEST_CASE("[AstraUI] Rotating the viewport switches styles and layout both ways without a new stylesheet") {
	UITree t(R"(
.hud { width: 100%; height: 100%; flex-direction: row; font-size: 16px; }
.side { width: 200px; height: 50px; background-color: #ff0000; }
@media (orientation: portrait) {
	.hud { flex-direction: column; font-size: 24px; }
	.side { width: 100%; background-color: #0000ff; }
}
)");
	const int64_t hud = t.add(t.body, "div", "hud");
	const int64_t side = t.add(hud, "div", "side");
	const int64_t text = t.add(side, "span", "");
	const int64_t inline_box = t.add(hud, "div", "side");
	astra_ui_panel_set_inline_css(t.root, inline_box, "height: 60px");
	for (int i = 0; i < 2; ++i) {
		astra_ui_root_set_viewport_size(t.root, 800.0f, 400.0f);
		t.step();
		CHECK(t.style(hud).flex_direction == ASTRA_UI_FLEX_ROW);
		CHECK(t.width(side) == 200.0f);
		CHECK(t.width(inline_box) == 200.0f);
		CHECK(is_rgb(t.style(side).background_color, 1.0f, 0.0f, 0.0f));
		CHECK(t.style(text).font_size == 16.0f);
		astra_ui_root_set_viewport_size(t.root, 400.0f, 800.0f);
		t.step();
		CHECK(t.style(hud).flex_direction == ASTRA_UI_FLEX_COLUMN);
		CHECK(t.width(side) == 400.0f);
		CHECK(t.width(inline_box) == 400.0f);
		CHECK(is_rgb(t.style(side).background_color, 0.0f, 0.0f, 1.0f));
		CHECK(t.style(text).font_size == 24.0f);
	}
	// Only the height changes.
	astra_ui_root_set_viewport_size(t.root, 400.0f, 300.0f);
	t.step();
	CHECK(t.width(side) == 200.0f);
	// A sheet set after the resize is evaluated for the current size.
	astra_ui_root_set_stylesheet(t.root, "@media (orientation: landscape) { .side { width: 70px; } } @media (orientation: portrait) { .side { width: 90px; } }");
	t.step();
	CHECK(t.width(side) == 70.0f);
}

TEST_CASE("[AstraUI] Variables and @keyframes inside @media follow the viewport") {
	UITree t(R"(
:root { --gap: 10px; --size: 11px; }
@media (orientation: portrait) {
	:root { --gap: 30px; }
	@keyframes glow { from, to { opacity: 0.2; } }
}
@media (orientation: landscape) { @keyframes glow { from, to { opacity: 0.8; } } }
@media (hover: hover) { :root { --size: 99px; } @keyframes glow { from, to { opacity: 0.5; } } }
.box { width: var(--gap); font-size: var(--size); animation: glow 1s infinite; }
)");
	const int64_t box = t.add(t.body, "div", "box");
	for (int i = 0; i < 2; ++i) {
		astra_ui_root_set_viewport_size(t.root, 800.0f, 400.0f);
		t.step();
		CHECK(t.width(box) == 10.0f);
		CHECK(t.style(box).font_size == 11.0f);
		CHECK(is_near(t.style(box).opacity, 0.8f));
		astra_ui_root_set_viewport_size(t.root, 400.0f, 800.0f);
		t.step();
		CHECK(t.width(box) == 30.0f);
		CHECK(is_near(t.style(box).opacity, 0.2f));
	}
}

TEST_CASE("[SceneTree][AstraUI] @font-face inside @media follows the viewport") {
	const String wide = save_spaced_font("astra_ui_media_wide.tres", 40);
	const String narrow = save_spaced_font("astra_ui_media_narrow.tres", 0);
	const String css = "@font-face { font-family: Hud; src: url(" + narrow + "); }\n@media (orientation: portrait) { @font-face { font-family: Hud; src: url(" + wide +
			"); } }\n.menu { font-family: Hud; align-items: flex-start; }";
	UITree t(css.utf8().get_data());
	const int64_t label = t.add(t.add(t.body, "div", "menu"), "label", "", "Hello");
	t.step();
	const float landscape = t.width(label);
	astra_ui_root_set_viewport_size(t.root, 600.0f, 800.0f);
	t.step();
	CHECK(t.width(label) > landscape + 100.0f);
	astra_ui_root_set_viewport_size(t.root, 800.0f, 600.0f);
	t.step();
	CHECK(t.width(label) == landscape);
}

TEST_CASE("[SceneTree][AstraUI] A background-image goes away with its rule, and uncovers the texture set by code") {
	Ref<ImageTexture> texture = ImageTexture::create_from_image(Image::create_empty(4, 4, false, Image::FORMAT_RGBA8));
	const String path = TestUtils::get_temp_path("astra_ui_media_image.tres");
	REQUIRE(ResourceSaver::save(texture, path) == OK);
	const String css = "@media (orientation: portrait) { .box { background-image: url(" + path + "); } }";
	UITree t(css.utf8().get_data());
	const int64_t box = t.add(t.body, "div", "box");
	const int64_t image = t.add(t.body, "div", "box");
	const uint64_t own = texture->get_rid().get_id();
	astra_ui_panel_set_texture(t.root, image, own);
	auto texture_of = [&](int64_t p_panel) { return astra_ui_test_step(t.root, p_panel, 0.0f).texture; };
	for (int i = 0; i < 2; ++i) {
		astra_ui_root_set_viewport_size(t.root, 800.0f, 600.0f);
		t.step();
		CHECK(texture_of(box) == 0);
		CHECK(texture_of(image) == own);
		astra_ui_root_set_viewport_size(t.root, 600.0f, 800.0f);
		t.step();
		CHECK(texture_of(box) != 0);
		CHECK(texture_of(image) == texture_of(box));
	}
}

TEST_CASE("[SceneTree][AstraUI] An AstraUIRoot switches @media styles when its viewport rotates") {
	SubViewport *viewport = memnew(SubViewport);
	viewport->set_size(Size2i(1920, 1080));
	AstraUIRoot *node = memnew(AstraUIRoot);
	viewport->add_child(node);
	SceneTree::get_singleton()->get_root()->add_child(viewport);
	node->set_stylesheet(".box { font-size: 10px; } @media (orientation: portrait) and (max-aspect-ratio: 9/16) { .box { font-size: 20px; } }");
	const int64_t root = node->get_root_id();
	const int64_t box = astra_ui_create_panel(root);
	astra_ui_panel_set_meta(root, box, "div", "", "box");
	astra_ui_panel_append_child(root, node->get_root_panel_id(), box);
	auto font_size = [&]() {
		SceneTree::get_singleton()->process(0);
		AstraUIStyle s{};
		astra_ui_panel_get_computed_style(root, box, &s);
		return s.font_size;
	};
	CHECK(font_size() == 10.0f);
	viewport->set_size(Size2i(1080, 1920));
	CHECK(font_size() == 20.0f);
	viewport->set_size(Size2i(1920, 1080));
	CHECK(font_size() == 10.0f);
	memdelete(viewport);
}

TEST_CASE("[SceneTree][AstraUI] background-image: none removes the image of a weaker rule") {
	Ref<ImageTexture> texture = ImageTexture::create_from_image(Image::create_empty(4, 4, false, Image::FORMAT_RGBA8));
	const String path = TestUtils::get_temp_path("astra_ui_none_image.tres");
	REQUIRE(ResourceSaver::save(texture, path) == OK);
	const String url = "background-image: url(" + path + ");";
	const String css = ":root { --image: none; } .box { " + url + " } .plain { background-image: None; } .var { background-image: var(--image); } .plain.again { " + url +
			" } .bad { background-image: nonsense; } @media (orientation: portrait) { .box { background-image: none; } }";
	UITree t(css.utf8().get_data());
	const int64_t box = t.add(t.body, "div", "box");
	const int64_t plain = t.add(t.body, "div", "box plain");
	const int64_t var = t.add(t.body, "div", "box var");
	const int64_t again = t.add(t.body, "div", "box plain again");
	const int64_t bad = t.add(t.body, "div", "box bad");
	const int64_t inline_box = t.add(t.body, "div", "box");
	astra_ui_panel_set_inline_css(t.root, inline_box, "background-image: none");
	const int64_t image = t.add(t.body, "div", "box plain");
	const uint64_t own = texture->get_rid().get_id();
	astra_ui_panel_set_texture(t.root, image, own);
	auto texture_of = [&](int64_t p_panel) { return astra_ui_test_step(t.root, p_panel, 0.0f).texture; };
	for (int i = 0; i < 2; ++i) {
		astra_ui_root_set_viewport_size(t.root, 800.0f, 600.0f);
		t.step();
		CHECK(texture_of(box) != 0);
		CHECK(texture_of(plain) == 0);
		CHECK(texture_of(var) == 0);
		CHECK(texture_of(again) != 0);
		CHECK(texture_of(bad) != 0); // Not understood, so the weaker rule stays.
		CHECK(texture_of(inline_box) == 0);
		CHECK(texture_of(image) == own); // Only CSS images are removed.
		astra_ui_root_set_viewport_size(t.root, 600.0f, 800.0f);
		t.step();
		CHECK(texture_of(box) == 0);
	}
}

TEST_CASE("[AstraUI] @media takes and right after a closing parenthesis, as minifiers write it") {
	CHECK(media_applies("(min-width:1px)and (max-width:900px)", 800, 600));
	CHECK_FALSE(media_applies("(min-width:1px)and (max-width:700px)", 800, 600));
	CHECK(media_applies("screen and (min-width:1px)and (orientation:landscape)AND (min-height:1px),print", 800, 600));
	// "and(" is a function in CSS, and two conditions need an "and".
	for (const char *bad : { "(min-width:1px)and(max-width:900px)", "(min-width:1px) and(max-width:900px)", "(min-width:1px)(max-width:900px)", "(min-width:1px)and", "(min-width:1px)or (max-width:900px)", "((min-width:1px)and (max-width:900px))" }) {
		CAPTURE(bad);
		CHECK_FALSE(media_applies(bad, 800, 600));
	}
}

} // namespace TestAstraUICss
