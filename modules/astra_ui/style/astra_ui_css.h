#pragma once

#include "../astra_ui_abi.h"

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

struct AstraCSSDecl {
	String property;
	String value;
};

struct AstraCSSRule {
	String tag;
	String id_attr;
	Vector<String> classes;
	uint32_t required_state_flags = 0; // :hover, :active, :focus
	int32_t specificity = 0;
	int32_t order = 0;
	Vector<AstraCSSDecl> declarations;
};

class AstraUIStyleSheet {
public:
	HashMap<String, String> variables;
	Vector<AstraCSSRule> rules;

	void parse(const String &p_css);
	void clear();

	void resolve_style(
			const String &p_tag,
			const String &p_id_attr,
			const Vector<String> &p_classes,
			uint32_t p_state_flags,
			AstraUIStyle &r_style) const;

	static bool apply_declaration(const String &p_prop, const String &p_val, const HashMap<String, String> &p_vars, AstraUIStyle &r_style);
	static bool parse_color(const String &p_val, AstraUIColor &r_color);
	static bool parse_value(const String &p_val, AstraUIValue &r_val);
};
