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
	// States some rule requires of an ancestor (.btn:hover .label): only these restyle descendants when they change.
	uint32_t ancestor_state_flags = 0;

	void parse(const String &p_css);
	void clear();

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
			Vector<String> *r_applied_props = nullptr) const;

	static bool apply_declaration(const String &p_prop, const String &p_val, const HashMap<String, String> &p_vars, AstraUIStyle &r_style, String *r_bg_image = nullptr, const HashMap<String, String> *p_var_overrides = nullptr, const HashMap<String, String> *p_fonts = nullptr, String *r_font_path = nullptr, AstraGridDef *r_grid = nullptr, float *r_backdrop_blur = nullptr, String *r_cursor = nullptr);
	static bool parse_color(const String &p_val, AstraUIColor &r_color);
	static bool parse_value(const String &p_val, AstraUIValue &r_val);
};
