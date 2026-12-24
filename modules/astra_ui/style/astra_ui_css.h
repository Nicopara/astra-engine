#pragma once

#include "../astra_ui_abi.h"

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

struct AstraCSSDecl {
	String property;
	String value;
};

struct AstraCSSSimpleSelector {
	String tag;
	String id_attr;
	Vector<String> classes;
	uint32_t required_state_flags = 0; // :hover, :active, :focus
};

struct AstraCSSRuleSegment {
	AstraCSSSimpleSelector sel;
	bool direct_child = false; // true for 'A > B', false for 'A B'
};

struct AstraCSSRule {
	Vector<AstraCSSRuleSegment> chain; // [0..N-1], last element is target
	int32_t specificity = 0;
	int32_t order = 0;
	float min_vp_width = 0.0f;
	float max_vp_width = 1e9f;
	Vector<AstraCSSDecl> declarations;
};

struct AstraGridDef {
	bool is_grid = false;
	Vector<String> columns;
	Vector<String> rows;
	float gap_x = 0.0f;
	float gap_y = 0.0f;
};

struct AstraCSSPanelNode {
	String tag;
	String id_attr;
	Vector<String> classes;
	uint32_t state_flags = 0;
};

class AstraUIStyleSheet {
public:
	static constexpr int32_t BOLD_WEIGHT = 600; // From this weight up, text and font faces count as bold.

	HashMap<String, String> variables;
	HashMap<String, String> font_faces; // Family to its regular face, or its only one.
	HashMap<String, String> bold_faces; // Path in font_faces to the same family's bold face. A family with only a bold face maps to itself.
	Vector<AstraCSSRule> rules;
	// The parts of rules that require a state of an ancestor (.btn:hover in ".btn:hover .label").
	Vector<AstraCSSSimpleSelector> ancestor_state_selectors;

	void parse(const String &p_css);
	void clear();
	// Whether some rule styles descendants of p_node by one of its p_flags states.
	bool state_affects_descendants(AstraCSSPanelNode p_node, uint32_t p_flags) const;

	// p_ancestors[0] is the target panel, p_ancestors[1] is its parent, etc.
	void resolve_style(
			const Vector<AstraCSSPanelNode> &p_ancestors,
			float p_viewport_width,
			AstraUIStyle &r_style,
			String *r_bg_image = nullptr,
			const HashMap<String, String> *p_var_overrides = nullptr,
			String *r_font_path = nullptr,
			AstraGridDef *r_grid = nullptr,
			float *r_backdrop_blur = nullptr,
			String *r_cursor = nullptr,
			Vector<String> *r_applied_props = nullptr,
			Vector<String> *r_rejected_props = nullptr,
			float *r_font_size_em = nullptr) const;

	// A font size in em goes to r_font_size_em, because it depends on the parent. Any other font size sets that to 0.
	static bool apply_declaration(const String &p_prop, const String &p_val, const HashMap<String, String> &p_vars, AstraUIStyle &r_style, String *r_bg_image = nullptr, const HashMap<String, String> *p_var_overrides = nullptr, const HashMap<String, String> *p_fonts = nullptr, String *r_font_path = nullptr, AstraGridDef *r_grid = nullptr, float *r_backdrop_blur = nullptr, String *r_cursor = nullptr, float *r_font_size_em = nullptr);
	// Whether a declaration that was not applied asks for the inherited value, rather than being one the parser does not know.
	static bool is_inherit_keyword(const String &p_val);
	static bool parse_color(const String &p_val, AstraUIColor &r_color);
	static bool parse_value(const String &p_val, AstraUIValue &r_val);
};
