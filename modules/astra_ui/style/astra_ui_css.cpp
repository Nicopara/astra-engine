#include "astra_ui_css.h"

#include "core/math/color.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace {

String strip_comments(const String &p_css) {
	String out;
	int len = p_css.length();
	int i = 0;
	while (i < len) {
		if (i + 1 < len && p_css[i] == '/' && p_css[i + 1] == '*') {
			i += 2;
			while (i + 1 < len && !(p_css[i] == '*' && p_css[i + 1] == '/')) {
				i++;
			}
			i += 2;
		} else {
			out += p_css[i++];
		}
	}
	return out;
}

int hex_val(char32_t c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
	if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
	return -1;
}

String resolve_vars(const String &p_val, const HashMap<String, String> &p_vars, const HashMap<String, String> *p_overrides = nullptr, int p_depth = 0) {
	String cur = p_val.strip_edges();
	if (p_depth > 4) {
		return cur;
	}
	int pos = 0;
	while (true) {
		int idx = cur.find("var(", pos);
		if (idx < 0) {
			break;
		}
		int depth = 1;
		int end = idx + 4;
		while (end < cur.length() && depth > 0) {
			if (cur[end] == '(') {
				depth++;
			} else if (cur[end] == ')') {
				depth--;
			}
			end++;
		}
		if (depth != 0) {
			break;
		}
		String inner = cur.substr(idx + 4, end - idx - 5).strip_edges();
		int comma = inner.find_char(',');
		String var_name = (comma >= 0) ? inner.substr(0, comma).strip_edges() : inner;
		String replacement;
		bool found = false;
		if (p_overrides) {
			if (const HashMap<String, String>::ConstIterator oit = p_overrides->find(var_name)) {
				replacement = resolve_vars(oit->value, p_vars, p_overrides, p_depth + 1);
				found = true;
			}
		}
		if (!found) {
			if (const HashMap<String, String>::ConstIterator it = p_vars.find(var_name)) {
				replacement = resolve_vars(it->value, p_vars, p_overrides, p_depth + 1);
				found = true;
			}
		}
		if (!found && comma >= 0) {
			replacement = resolve_vars(inner.substr(comma + 1).strip_edges(), p_vars, p_overrides, p_depth + 1);
			found = true;
		}
		if (found) {
			cur = cur.substr(0, idx) + replacement + cur.substr(end);
			pos = idx + replacement.length();
		} else {
			pos = end;
		}
	}
	return cur;
}

Vector<String> split_ws(const String &p_s) {
	Vector<String> parts;
	String cur;
	for (int i = 0; i < p_s.length(); ++i) {
		char32_t c = p_s[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
			if (!cur.is_empty()) {
				parts.push_back(cur);
				cur = String();
			}
		} else {
			cur += c;
		}
	}
	if (!cur.is_empty()) {
		parts.push_back(cur);
	}
	return parts;
}

// Splits at p_separator (' ' stands for any whitespace) outside parentheses, so that rgba(0, 0, 0, 0.5) stays whole.
Vector<String> split_top_level(const String &p_s, char32_t p_separator) {
	Vector<String> parts;
	int depth = 0;
	int start = 0;
	for (int i = 0; i <= p_s.length(); ++i) {
		const char32_t c = i < p_s.length() ? p_s[i] : p_separator;
		if (c == '(') {
			depth++;
		} else if (c == ')') {
			depth--;
		}
		const bool at_separator = c == p_separator || (p_separator == ' ' && (c == '\t' || c == '\n' || c == '\r'));
		if (i == p_s.length() || (at_separator && depth <= 0)) {
			const String part = p_s.substr(start, i - start).strip_edges();
			if (!part.is_empty() || p_separator != ' ') {
				parts.push_back(part);
			}
			start = i + 1;
		}
	}
	return parts;
}

bool parse_px_float(const String &p_val, float &r_px) {
	String s = p_val.strip_edges().to_lower();
	if (s.ends_with("px")) {
		s = s.substr(0, s.length() - 2);
	}
	if (!s.is_valid_float()) {
		return false;
	}
	r_px = static_cast<float>(s.to_float());
	return true;
}

bool parse_duration_sec(const String &p_val, float &r_sec) {
	String s = p_val.strip_edges().to_lower();
	if (s.ends_with("ms")) {
		s = s.substr(0, s.length() - 2);
		if (!s.is_valid_float()) return false;
		r_sec = static_cast<float>(s.to_float()) * 0.001f;
		return true;
	}
	if (s.ends_with("s")) {
		s = s.substr(0, s.length() - 1);
	}
	if (!s.is_valid_float()) return false;
	r_sec = static_cast<float>(s.to_float());
	return true;
}

bool parse_font_weight(const String &p_val, int32_t &r_weight) {
	const String s = p_val.strip_edges().to_lower();
	if (s == "normal") {
		r_weight = 400;
		return true;
	}
	if (s == "bold") {
		r_weight = 700;
		return true;
	}
	if (!s.is_valid_float()) {
		return false;
	}
	const float weight = static_cast<float>(s.to_float());
	if (weight < 1.0f || weight > 1000.0f) {
		return false;
	}
	r_weight = static_cast<int32_t>(weight);
	return true;
}

// Color's table has every CSS color, but keeps the X11 values under four of the names and spells a few differently.
bool parse_named_color(const String &p_name, AstraUIColor &r_color) {
	String name = p_name.replace("grey", "gray");
	if (name == "gray" || name == "green" || name == "maroon" || name == "purple") {
		name = "web" + name;
	} else if (name == "lightgoldenrodyellow") {
		name = "lightgoldenrod";
	} else if (name == "navy") {
		name = "navyblue";
	}
	const int idx = Color::find_named_color(name);
	if (idx < 0) {
		return false;
	}
	const Color c = Color::get_named_color(idx);
	r_color = { c.r, c.g, c.b, c.a };
	return true;
}

// Leaves r_style alone unless the whole list is valid.
bool parse_text_shadow(const String &p_val, AstraUIStyle &r_style) {
	if (p_val.strip_edges().to_lower() == "none") {
		r_style.text_shadow_count = 0;
		return true;
	}
	struct {
		float lengths[3] = {}; // x, y, blur
		AstraUIColor color = {};
	} shadows[ASTRA_UI_MAX_TEXT_SHADOWS];
	int32_t count = 0;
	for (const String &item : split_top_level(p_val, ',')) {
		float lengths[3] = {};
		int length_count = 0;
		AstraUIColor color = { 0.0f, 0.0f, 0.0f, -1.0f }; // The text color.
		bool has_color = false;
		for (const String &part : split_top_level(item, ' ')) {
			if (length_count < 3 && parse_px_float(part, lengths[length_count])) {
				length_count++;
			} else if (!has_color && (part.to_lower() == "currentcolor" || AstraUIStyleSheet::parse_color(part, color))) {
				has_color = true;
			} else {
				return false;
			}
		}
		if (length_count < 2 || lengths[2] < 0.0f) {
			return false;
		}
		if (count < ASTRA_UI_MAX_TEXT_SHADOWS) {
			for (int i = 0; i < 3; ++i) {
				shadows[count].lengths[i] = lengths[i];
			}
			shadows[count].color = color;
			count++;
		}
	}
	r_style.text_shadow_count = count;
	for (int i = 0; i < count; ++i) {
		r_style.text_shadow_x[i] = shadows[i].lengths[0];
		r_style.text_shadow_y[i] = shadows[i].lengths[1];
		r_style.text_shadow_blur[i] = shadows[i].lengths[2];
		r_style.text_shadow_color[i] = shadows[i].color;
	}
	return true;
}

bool parse_animation_time(const String &p_val, float &r_sec) {
	// CSS needs a unit here. In the shorthand, a bare number is the iteration count.
	return p_val.to_lower().ends_with("s") && parse_duration_sec(p_val, r_sec);
}

bool parse_animation_timing(const String &p_val, AstraCSSTiming &r_timing) {
	if (p_val == "ease") r_timing = ASTRA_CSS_TIMING_EASE;
	else if (p_val == "linear") r_timing = ASTRA_CSS_TIMING_LINEAR;
	else if (p_val == "ease-in") r_timing = ASTRA_CSS_TIMING_EASE_IN;
	else if (p_val == "ease-out") r_timing = ASTRA_CSS_TIMING_EASE_OUT;
	else if (p_val == "ease-in-out") r_timing = ASTRA_CSS_TIMING_EASE_IN_OUT;
	else return false;
	return true;
}

bool parse_animation_iterations(const String &p_val, float &r_iterations) {
	if (p_val == "infinite") {
		r_iterations = std::numeric_limits<float>::infinity();
		return true;
	}
	if (!p_val.is_valid_float() || p_val.to_float() < 0.0) {
		return false;
	}
	r_iterations = static_cast<float>(p_val.to_float());
	return true;
}

bool parse_animation_direction(const String &p_val, AstraCSSAnimationDirection &r_direction) {
	if (p_val == "normal") r_direction = ASTRA_CSS_DIRECTION_NORMAL;
	else if (p_val == "reverse") r_direction = ASTRA_CSS_DIRECTION_REVERSE;
	else if (p_val == "alternate") r_direction = ASTRA_CSS_DIRECTION_ALTERNATE;
	else if (p_val == "alternate-reverse") r_direction = ASTRA_CSS_DIRECTION_ALTERNATE_REVERSE;
	else return false;
	return true;
}

bool parse_animation_fill(const String &p_val, AstraCSSAnimation &r_animation) {
	if (p_val != "none" && p_val != "forwards" && p_val != "backwards" && p_val != "both") {
		return false;
	}
	r_animation.fill_forwards = p_val == "forwards" || p_val == "both";
	r_animation.fill_backwards = p_val == "backwards" || p_val == "both";
	return true;
}

// Only one animation per panel, so a comma-separated list is invalid.
bool parse_animation(const String &p_val, AstraCSSAnimation &r_animation) {
	AstraCSSAnimation parsed;
	bool has_duration = false;
	bool has_delay = false;
	const Vector<String> parts = split_top_level(p_val, ' ');
	for (const String &part : parts) {
		const String lower = part.to_lower();
		if (!has_delay && parse_animation_time(part, has_duration ? parsed.delay : parsed.duration)) {
			has_delay = has_duration;
			has_duration = true;
		} else if (!parse_animation_timing(lower, parsed.timing) && !parse_animation_iterations(lower, parsed.iterations) &&
				!parse_animation_direction(lower, parsed.direction) && !parse_animation_fill(lower, parsed)) {
			if (!parsed.name.is_empty() || !part.replace("-", "_").is_valid_ascii_identifier()) {
				return false;
			}
			parsed.name = part;
		}
	}
	if (parts.is_empty() || parsed.duration < 0.0f) {
		return false;
	}
	r_animation = parsed;
	return true;
}

Vector<AstraCSSDecl> parse_declarations(const String &p_body) {
	Vector<AstraCSSDecl> decls;
	for (const String &raw_decl : p_body.split(";", false)) {
		const int colon = raw_decl.find_char(':');
		if (colon > 0) {
			const String prop = raw_decl.substr(0, colon).strip_edges();
			decls.push_back({ prop.begins_with("--") ? prop : prop.to_lower(), raw_decl.substr(colon + 1).strip_edges() });
		}
	}
	return decls;
}

Vector<AstraCSSKeyframe> parse_keyframes(const String &p_body) {
	Vector<AstraCSSKeyframe> frames;
	int i = 0;
	while (true) {
		const int open = p_body.find_char('{', i);
		const int close = open < 0 ? -1 : p_body.find_char('}', open);
		if (close < 0) {
			break;
		}
		const Vector<AstraCSSDecl> decls = parse_declarations(p_body.substr(open + 1, close - open - 1));
		for (const String &raw_sel : p_body.substr(i, open - i).split(",", false)) {
			const String sel = raw_sel.strip_edges().to_lower();
			float offset = 0.0f;
			if (sel == "to") {
				offset = 1.0f;
			} else if (sel != "from") {
				const String number = sel.trim_suffix("%");
				if (number == sel || !number.is_valid_float()) {
					continue;
				}
				offset = static_cast<float>(number.to_float() / 100.0);
				if (offset < 0.0f || offset > 1.0f) {
					continue;
				}
			}
			int at = 0;
			while (at < frames.size() && frames[at].offset < offset) {
				at++;
			}
			if (at == frames.size() || frames[at].offset != offset) {
				AstraCSSKeyframe frame;
				frame.offset = offset;
				frames.insert(at, frame);
			}
			frames.write[at].declarations.append_array(decls);
		}
		i = close + 1;
	}
	return frames;
}

AstraCSSSimpleSelector parse_simple_selector(const String &p_sel, int32_t &r_spec) {
	AstraCSSSimpleSelector out;
	String s = p_sel.strip_edges();
	int len = s.length();
	int i = 0;
	while (i < len) {
		char32_t c = s[i];
		if (c == '.') {
			i++;
			int start = i;
			while (i < len && s[i] != '.' && s[i] != '#' && s[i] != ':') i++;
			String cls = s.substr(start, i - start);
			if (!cls.is_empty()) {
				out.classes.push_back(cls);
				r_spec += 10;
			}
		} else if (c == '#') {
			i++;
			int start = i;
			while (i < len && s[i] != '.' && s[i] != '#' && s[i] != ':') i++;
			out.id_attr = s.substr(start, i - start);
			r_spec += 100;
		} else if (c == ':') {
			i++;
			int start = i;
			while (i < len && s[i] != '.' && s[i] != '#' && s[i] != ':') i++;
			String pseudo = s.substr(start, i - start).to_lower();
			if (pseudo == "hover") {
				out.required_state_flags |= ASTRA_UI_STATE_HOVERED;
				r_spec += 10;
			} else if (pseudo == "active") {
				out.required_state_flags |= ASTRA_UI_STATE_ACTIVE;
				r_spec += 10;
			} else if (pseudo == "focus") {
				out.required_state_flags |= ASTRA_UI_STATE_FOCUSED;
				r_spec += 10;
			}
		} else {
			int start = i;
			while (i < len && s[i] != '.' && s[i] != '#' && s[i] != ':') i++;
			String tag = s.substr(start, i - start).to_lower();
			if (!tag.is_empty() && tag != "*") {
				out.tag = tag;
				r_spec += 1;
			}
		}
	}
	return out;
}

AstraCSSRule parse_single_selector(const String &p_sel, int32_t p_order) {
	AstraCSSRule rule;
	rule.order = p_order;
	String normalized = p_sel.strip_edges().replace(">", " > ");
	Vector<String> tokens = split_ws(normalized);
	bool next_direct = false;
	for (int i = 0; i < tokens.size(); ++i) {
		if (tokens[i] == ">") {
			next_direct = true;
			continue;
		}
		AstraCSSRuleSegment seg;
		seg.sel = parse_simple_selector(tokens[i], rule.specificity);
		seg.direct_child = next_direct;
		rule.chain.push_back(seg);
		next_direct = false;
	}
	return rule;
}

bool simple_matches(const AstraCSSSimpleSelector &p_sel, const AstraCSSPanelNode &p_node) {
	if ((p_node.state_flags & p_sel.required_state_flags) != p_sel.required_state_flags) {
		return false;
	}
	if (!p_sel.tag.is_empty() && p_sel.tag != p_node.tag) {
		return false;
	}
	if (!p_sel.id_attr.is_empty() && p_sel.id_attr != p_node.id_attr) {
		return false;
	}
	for (const String &req_cls : p_sel.classes) {
		if (!p_node.classes.has(req_cls)) {
			return false;
		}
	}
	return true;
}

bool rule_matches(const AstraCSSRule &p_rule, const Vector<AstraCSSPanelNode> &p_ancestors) {
	if (p_rule.chain.is_empty() || p_ancestors.is_empty()) {
		return false;
	}
	int seg_idx = p_rule.chain.size() - 1;
	if (!simple_matches(p_rule.chain[seg_idx].sel, p_ancestors[0])) {
		return false;
	}
	int anc_idx = 1;
	bool need_direct = p_rule.chain[seg_idx].direct_child;
	seg_idx--;
	while (seg_idx >= 0) {
		if (anc_idx >= p_ancestors.size()) {
			return false;
		}
		if (need_direct) {
			if (!simple_matches(p_rule.chain[seg_idx].sel, p_ancestors[anc_idx])) {
				return false;
			}
			anc_idx++;
		} else {
			bool found = false;
			while (anc_idx < p_ancestors.size()) {
				if (simple_matches(p_rule.chain[seg_idx].sel, p_ancestors[anc_idx])) {
					anc_idx++;
					found = true;
					break;
				}
				anc_idx++;
			}
			if (!found) {
				return false;
			}
		}
		need_direct = p_rule.chain[seg_idx].direct_child;
		seg_idx--;
	}
	return true;
}

// p_part is "(feature: value)" in lower case.
bool parse_media_condition(const String &p_part, AstraCSSMediaCondition &r_condition) {
	const int colon = p_part.find_char(':');
	if (!p_part.begins_with("(") || !p_part.ends_with(")") || colon < 0) {
		return false;
	}
	const String feature = p_part.substr(1, colon - 1).strip_edges();
	const String value = p_part.substr(colon + 1, p_part.length() - colon - 2).strip_edges();
	if (feature == "orientation") {
		r_condition.feature = value == "portrait" ? AstraCSSMediaCondition::PORTRAIT : AstraCSSMediaCondition::LANDSCAPE;
		return value == "portrait" || value == "landscape";
	}
	if (feature == "min-aspect-ratio" || feature == "max-aspect-ratio") {
		r_condition.feature = feature == "min-aspect-ratio" ? AstraCSSMediaCondition::MIN_ASPECT_RATIO : AstraCSSMediaCondition::MAX_ASPECT_RATIO;
		const Vector<String> sides = value.split("/");
		float *targets[2] = { &r_condition.value, &r_condition.ratio_height };
		if (sides.size() > 2) {
			return false;
		}
		for (int i = 0; i < sides.size(); ++i) {
			const String side = sides[i].strip_edges();
			if (!side.is_valid_float() || side.to_float() < 0.0) {
				return false;
			}
			*targets[i] = static_cast<float>(side.to_float());
		}
		return true;
	}
	if (feature == "min-width") {
		r_condition.feature = AstraCSSMediaCondition::MIN_WIDTH;
	} else if (feature == "max-width") {
		r_condition.feature = AstraCSSMediaCondition::MAX_WIDTH;
	} else if (feature == "min-height") {
		r_condition.feature = AstraCSSMediaCondition::MIN_HEIGHT;
	} else if (feature == "max-height") {
		r_condition.feature = AstraCSSMediaCondition::MAX_HEIGHT;
	} else {
		return false;
	}
	return parse_px_float(value, r_condition.value);
}

// "[[only] screen|all] [and] (feature: value) [and (feature: value)]...". Returns false for anything else.
bool parse_media_query(const String &p_query, Vector<AstraCSSMediaCondition> &r_conditions) {
	// Minified sheets have "(a)and (b)", which is valid. "(a)and(b)" isn't: "and(" starts a function.
	const Vector<String> parts = split_top_level(p_query.to_lower().replace(")", ") "), ' ');
	int i = 0;
	const bool only = !parts.is_empty() && parts[0] == "only";
	if (only) {
		i++;
	}
	const bool has_type = i < parts.size() && (parts[i] == "screen" || parts[i] == "all");
	if (has_type) {
		i++;
	} else if (only || parts.is_empty()) {
		return false;
	}
	bool needs_and = has_type;
	while (i < parts.size()) {
		if (needs_and && parts[i++] != "and") {
			return false;
		}
		AstraCSSMediaCondition condition;
		if (i == parts.size() || !parse_media_condition(parts[i++], condition)) {
			return false;
		}
		r_conditions.push_back(condition);
		needs_and = true;
	}
	return true;
}

// A query that isn't understood never matches, so it is left out. The others in the list still count.
Vector<Vector<AstraCSSMediaCondition>> parse_media_queries(const String &p_list) {
	Vector<Vector<AstraCSSMediaCondition>> queries;
	if (p_list.is_empty()) {
		queries.push_back({}); // "@media { }" always applies.
		return queries;
	}
	for (const String &query : split_top_level(p_list, ',')) {
		Vector<AstraCSSMediaCondition> conditions;
		if (parse_media_query(query, conditions)) {
			queries.push_back(conditions);
		}
	}
	return queries;
}

// p_media is the @media that p_clean is the body of, or -1.
void parse_css_block(const String &p_clean, int32_t p_media, int32_t &r_order, AstraUIStyleSheet &r_sheet) {
	int len = p_clean.length();
	int i = 0;

	while (i < len) {
		int open = p_clean.find_char('{', i);
		if (open < 0) {
			break;
		}
		String sel_block = p_clean.substr(i, open - i).strip_edges();

		// Find matching '}' supporting nested @media blocks
		int depth = 1;
		int close = open + 1;
		while (close < len && depth > 0) {
			if (p_clean[close] == '{') depth++;
			else if (p_clean[close] == '}') depth--;
			if (depth > 0) close++;
		}
		if (depth != 0) {
			break;
		}

		String body = p_clean.substr(open + 1, close - open - 1);
		i = close + 1;

		if (sel_block.to_lower().begins_with("@media")) {
			AstraCSSMedia media;
			media.queries = parse_media_queries(sel_block.substr(6).strip_edges());
			media.parent = p_media;
			r_sheet.media.push_back(media);
			parse_css_block(body, r_sheet.media.size() - 1, r_order, r_sheet);
			continue;
		}

		if (sel_block.to_lower().begins_with("@keyframes")) {
			AstraCSSKeyframes keyframes;
			keyframes.name = sel_block.substr(10).strip_edges();
			keyframes.media = p_media;
			keyframes.frames = parse_keyframes(body);
			r_sheet.keyframes.push_back(keyframes);
			continue;
		}

		if (sel_block.to_lower() == "@font-face") {
			String fam;
			String src_path;
			int32_t weight = 400;
			Vector<String> lines = body.split(";", false);
			for (const String &raw_decl : lines) {
				int colon = raw_decl.find_char(':');
				if (colon <= 0) continue;
				String prop = raw_decl.substr(0, colon).strip_edges().to_lower();
				String val = raw_decl.substr(colon + 1).strip_edges();
				if (prop == "font-family") {
					fam = val;
					if ((fam.begins_with("\"") && fam.ends_with("\"")) || (fam.begins_with("'") && fam.ends_with("'"))) {
						fam = fam.substr(1, fam.length() - 2);
					}
				} else if (prop == "font-weight") {
					parse_font_weight(val, weight);
				} else if (prop == "src") {
					String vl = val.to_lower();
					if (vl.begins_with("url(") && vl.ends_with(")")) {
						src_path = val.substr(4, val.length() - 5).strip_edges();
						if ((src_path.begins_with("\"") && src_path.ends_with("\"")) || (src_path.begins_with("'") && src_path.ends_with("'"))) {
							src_path = src_path.substr(1, src_path.length() - 2);
						}
					}
				}
			}
			if (!fam.is_empty() && !src_path.is_empty()) {
				r_sheet.declared_font_faces.push_back({ fam.to_lower(), src_path, weight >= AstraUIStyleSheet::BOLD_WEIGHT, p_media });
			}
			continue;
		}

		Vector<AstraCSSDecl> decls;
		for (const AstraCSSDecl &decl : parse_declarations(body)) {
			if (decl.property.begins_with("--")) {
				r_sheet.declared_variables.push_back({ decl.property, decl.value, p_media });
			} else {
				decls.push_back(decl);
			}
		}

		if (sel_block == ":root" || decls.is_empty()) {
			continue;
		}

		Vector<String> selectors = sel_block.split(",", false);
		for (const String &sel : selectors) {
			AstraCSSRule rule = parse_single_selector(sel, r_order++);
			rule.media = p_media;
			rule.declarations = decls;
			r_sheet.rules.push_back(rule);
		}
	}
}

} // namespace

void AstraUIStyleSheet::clear() {
	variables.clear();
	font_faces.clear();
	bold_faces.clear();
	rules.clear();
	keyframes.clear();
	media.clear();
	declared_variables.clear();
	declared_font_faces.clear();
	ancestor_state_selectors.clear();
}

bool AstraCSSMediaCondition::matches(float p_viewport_width, float p_viewport_height) const {
	// Both sides of the comparison of two ratios, multiplied out so that 1920 x 1080 is exactly 16/9.
	const double viewport_ratio = static_cast<double>(p_viewport_width) * ratio_height;
	const double ratio = static_cast<double>(value) * p_viewport_height;
	switch (feature) {
		case PORTRAIT:
			return p_viewport_height >= p_viewport_width;
		case LANDSCAPE:
			return p_viewport_height < p_viewport_width;
		case MIN_WIDTH:
			return p_viewport_width >= value;
		case MAX_WIDTH:
			return p_viewport_width <= value;
		case MIN_HEIGHT:
			return p_viewport_height >= value;
		case MAX_HEIGHT:
			return p_viewport_height <= value;
		case MIN_ASPECT_RATIO:
			return viewport_ratio >= ratio;
		case MAX_ASPECT_RATIO:
			return viewport_ratio <= ratio;
	}
	return false;
}

bool AstraUIStyleSheet::update_media(float p_viewport_width, float p_viewport_height) {
	bool changed = false;
	for (AstraCSSMedia &block : media) {
		bool applies = false;
		if (media_applies(block.parent)) {
			for (const Vector<AstraCSSMediaCondition> &query : block.queries) {
				applies = true;
				for (const AstraCSSMediaCondition &condition : query) {
					applies = applies && condition.matches(p_viewport_width, p_viewport_height);
				}
				if (applies) {
					break;
				}
			}
		}
		changed = changed || applies != block.applies;
		block.applies = applies;
	}
	if (changed) {
		collect_variables_and_faces();
	}
	return changed;
}

void AstraUIStyleSheet::collect_variables_and_faces() {
	variables.clear();
	font_faces.clear();
	bold_faces.clear();
	for (const AstraCSSVariable &variable : declared_variables) {
		if (media_applies(variable.media)) {
			variables.insert(variable.name, variable.value);
		}
	}
	struct Faces {
		String regular;
		String bold;
	};
	HashMap<String, Faces> families;
	for (const AstraCSSFontFace &face : declared_font_faces) {
		if (media_applies(face.media)) {
			Faces &faces = families[face.family];
			(face.bold ? faces.bold : faces.regular) = face.path;
		}
	}
	for (const KeyValue<String, Faces> &kv : families) {
		const String &path = kv.value.regular.is_empty() ? kv.value.bold : kv.value.regular;
		font_faces.insert(kv.key, path);
		if (!kv.value.bold.is_empty()) {
			bold_faces.insert(path, kv.value.bold);
		}
	}
}

void AstraUIStyleSheet::parse(const String &p_css, float p_viewport_width, float p_viewport_height) {
	clear();
	int32_t order = 0;
	parse_css_block(strip_comments(p_css), -1, order, *this);
	if (!update_media(p_viewport_width, p_viewport_height)) {
		collect_variables_and_faces();
	}
	for (const AstraCSSRule &rule : rules) {
		for (int i = 0; i + 1 < rule.chain.size(); ++i) {
			if (rule.chain[i].sel.required_state_flags != 0) {
				ancestor_state_selectors.push_back(rule.chain[i].sel);
			}
		}
	}
}

bool AstraUIStyleSheet::state_affects_descendants(AstraCSSPanelNode p_node, uint32_t p_flags) const {
	p_node.state_flags = UINT32_MAX; // Match on tag, id and classes only.
	for (const AstraCSSSimpleSelector &sel : ancestor_state_selectors) {
		if ((sel.required_state_flags & p_flags) && simple_matches(sel, p_node)) {
			return true;
		}
	}
	return false;
}

void AstraUIStyleSheet::resolve_style(
		const Vector<AstraCSSPanelNode> &p_ancestors,
		AstraUIStyle &r_style,
		String *r_bg_image,
		const HashMap<String, String> *p_var_overrides,
		AstraCSSCascade *r_cascade,
		AstraGridDef *r_grid,
		float *r_backdrop_blur,
		String *r_cursor,
		AstraCSSAnimation *r_animation) const {
	Vector<const AstraCSSRule *> matched;
	for (int i = 0; i < rules.size(); ++i) {
		if (media_applies(rules[i].media) && rule_matches(rules[i], p_ancestors)) {
			matched.push_back(&rules[i]);
		}
	}
	if (matched.is_empty()) {
		return;
	}
	std::sort(matched.ptrw(), matched.ptrw() + matched.size(), [](const AstraCSSRule *a, const AstraCSSRule *b) {
		if (a->specificity != b->specificity) {
			return a->specificity < b->specificity;
		}
		return a->order < b->order;
	});
	AstraCSSCascade unused;
	AstraCSSCascade &cascade = r_cascade ? *r_cascade : unused;
	for (const AstraCSSRule *r : matched) {
		for (const AstraCSSDecl &d : r->declarations) {
			apply_declaration(d.property, d.value, variables, r_style, cascade, r_bg_image, p_var_overrides, &font_faces, r_grid, r_backdrop_blur, r_cursor, r_animation);
		}
	}
}

const AstraCSSKeyframes *AstraUIStyleSheet::find_keyframes(const String &p_name) const {
	for (int i = keyframes.size() - 1; i >= 0; --i) {
		const AstraCSSKeyframes &k = keyframes[i];
		if (k.name == p_name && media_applies(k.media)) {
			return &k;
		}
	}
	return nullptr;
}

bool AstraCSSAnimation::get_progress(double p_time, float &r_progress) const {
	const double active = p_time - delay;
	const double total = duration > 0.0f ? static_cast<double>(duration) * iterations : 0.0;
	double iteration = 0.0;
	double progress = 0.0;
	if (active < 0.0) {
		if (!fill_backwards) {
			return false;
		}
	} else if (active < total) {
		const double position = active / duration;
		iteration = std::floor(position);
		progress = position - iteration;
	} else {
		if (!fill_forwards) {
			return false;
		}
		// The end of the last iteration, not the start of the one after it.
		if (std::isinf(iterations)) {
			progress = 1.0;
		} else if (iterations > 0.0f) {
			iteration = std::ceil(iterations) - 1.0;
			progress = iterations - iteration;
		}
	}
	const bool odd = std::fmod(iteration, 2.0) == 1.0;
	const bool backwards = direction == ASTRA_CSS_DIRECTION_REVERSE || (direction == ASTRA_CSS_DIRECTION_ALTERNATE && odd) ||
			(direction == ASTRA_CSS_DIRECTION_ALTERNATE_REVERSE && !odd);
	r_progress = static_cast<float>(backwards ? 1.0 - progress : progress);
	return true;
}

float AstraCSSAnimation::ease(float p_t) const {
	// The CSS curves: x1, y1, x2, y2 of a cubic Bezier from (0, 0) to (1, 1).
	static constexpr float CURVES[][4] = {
		{ 0.25f, 0.1f, 0.25f, 1.0f },
		{ 0.0f, 0.0f, 1.0f, 1.0f },
		{ 0.42f, 0.0f, 1.0f, 1.0f },
		{ 0.0f, 0.0f, 0.58f, 1.0f },
		{ 0.42f, 0.0f, 0.58f, 1.0f },
	};
	if (timing == ASTRA_CSS_TIMING_LINEAR || p_t <= 0.0f || p_t >= 1.0f) {
		return p_t;
	}
	const float *curve = CURVES[timing];
	auto bezier = [](float p_a, float p_b, float p_s) {
		const float r = 1.0f - p_s;
		return 3.0f * r * r * p_s * p_a + 3.0f * r * p_s * p_s * p_b + p_s * p_s * p_s;
	};
	// x grows with the curve parameter, so halving the interval finds the parameter for this x.
	float low = 0.0f;
	float high = 1.0f;
	for (int i = 0; i < 16; ++i) {
		const float mid = (low + high) * 0.5f;
		(bezier(curve[0], curve[2], mid) < p_t ? low : high) = mid;
	}
	return bezier(curve[1], curve[3], (low + high) * 0.5f);
}

bool AstraUIStyleSheet::parse_color(const String &p_val, AstraUIColor &r_color) {
	String s = p_val.strip_edges().to_lower();
	if (s == "transparent") {
		r_color = { 0.0f, 0.0f, 0.0f, 0.0f };
		return true;
	}
	if (s == "white") {
		r_color = { 1.0f, 1.0f, 1.0f, 1.0f };
		return true;
	}
	if (s == "black") {
		r_color = { 0.0f, 0.0f, 0.0f, 1.0f };
		return true;
	}
	if (s.begins_with("#")) {
		String hex = s.substr(1);
		if (hex.length() == 3 || hex.length() == 4) {
			String full;
			for (int i = 0; i < hex.length(); ++i) {
				full += String::chr(hex[i]) + String::chr(hex[i]);
			}
			hex = full;
		}
		if (hex.length() == 6 || hex.length() == 8) {
			int r = hex_val(hex[0]) * 16 + hex_val(hex[1]);
			int g = hex_val(hex[2]) * 16 + hex_val(hex[3]);
			int b = hex_val(hex[4]) * 16 + hex_val(hex[5]);
			int a = (hex.length() == 8) ? (hex_val(hex[6]) * 16 + hex_val(hex[7])) : 255;
			if (r >= 0 && g >= 0 && b >= 0 && a >= 0) {
				r_color = { r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f };
				return true;
			}
		}
		return false;
	}
	if ((s.begins_with("rgba(") || s.begins_with("rgb(")) && s.ends_with(")")) {
		int open = s.find_char('(');
		String inner = s.substr(open + 1, s.length() - open - 2);
		Vector<String> parts = inner.split(",", false);
		if (parts.size() >= 3) {
			float r = static_cast<float>(parts[0].strip_edges().to_float()) / 255.0f;
			float g = static_cast<float>(parts[1].strip_edges().to_float()) / 255.0f;
			float b = static_cast<float>(parts[2].strip_edges().to_float()) / 255.0f;
			float a = (parts.size() >= 4) ? static_cast<float>(parts[3].strip_edges().to_float()) : 1.0f;
			r_color = { r, g, b, a };
			return true;
		}
		return false;
	}
	return parse_named_color(s, r_color);
}

bool AstraUIStyleSheet::parse_value(const String &p_val, AstraUIValue &r_val) {
	String s = p_val.strip_edges().to_lower();
	if (s == "auto") {
		r_val = { 0.0f, ASTRA_UI_UNIT_AUTO };
		return true;
	}
	if (s.begins_with("clamp(") && s.ends_with(")")) {
		String inner = s.substr(6, s.length() - 7);
		Vector<String> parts = inner.split(",");
		if (parts.size() == 3) {
			return parse_value(parts[1], r_val);
		}
	}
	if (s.ends_with("vmin")) {
		String num = s.substr(0, s.length() - 4).strip_edges();
		if (!num.is_valid_float()) return false;
		r_val = { static_cast<float>(num.to_float()), ASTRA_UI_UNIT_VMIN };
		return true;
	}
	if (s.ends_with("vmax")) {
		String num = s.substr(0, s.length() - 4).strip_edges();
		if (!num.is_valid_float()) return false;
		r_val = { static_cast<float>(num.to_float()), ASTRA_UI_UNIT_VMAX };
		return true;
	}
	if (s.ends_with("vw")) {
		String num = s.substr(0, s.length() - 2).strip_edges();
		if (!num.is_valid_float()) return false;
		r_val = { static_cast<float>(num.to_float()), ASTRA_UI_UNIT_VW };
		return true;
	}
	if (s.ends_with("vh")) {
		String num = s.substr(0, s.length() - 2).strip_edges();
		if (!num.is_valid_float()) return false;
		r_val = { static_cast<float>(num.to_float()), ASTRA_UI_UNIT_VH };
		return true;
	}
	if (s.ends_with("rem")) {
		String num = s.substr(0, s.length() - 3).strip_edges();
		if (!num.is_valid_float()) return false;
		r_val = { static_cast<float>(num.to_float()) * 16.0f, ASTRA_UI_UNIT_PX };
		return true;
	}
	if (s.ends_with("%")) {
		String num = s.substr(0, s.length() - 1).strip_edges();
		if (!num.is_valid_float()) return false;
		r_val = { static_cast<float>(num.to_float()), ASTRA_UI_UNIT_PERCENT };
		return true;
	}
	float px = 0.0f;
	if (parse_px_float(s, px)) {
		r_val = { px, ASTRA_UI_UNIT_PX };
		return true;
	}
	return false;
}

static Vector<String> parse_grid_tracks(const String &p_val) {
	Vector<String> out;
	String s = p_val.strip_edges();
	int i = 0;
	while (i < s.length()) {
		while (i < s.length() && (s[i] == ' ' || s[i] == '\t')) i++;
		if (i >= s.length()) break;
		if (s.substr(i).to_lower().begins_with("repeat(")) {
			int open = i + 7;
			int close = s.find_char(')', open);
			if (close > open) {
				String inner = s.substr(open, close - open);
				int comma = inner.find_char(',');
				if (comma > 0) {
					int count = MAX(1, inner.substr(0, comma).strip_edges().to_int());
					String track = inner.substr(comma + 1).strip_edges();
					for (int k = 0; k < count; ++k) {
						out.push_back(track);
					}
				}
				i = close + 1;
				continue;
			}
		}
		int next_ws = i;
		while (next_ws < s.length() && s[next_ws] != ' ' && s[next_ws] != '\t') next_ws++;
		out.push_back(s.substr(i, next_ws - i));
		i = next_ws;
	}
	return out;
}

using FontSizeNode = AstraCSSFontSize::Node;

static float resolve_font_size_node(const Vector<FontSizeNode> &p_nodes, int &r_index, const AstraCSSFontContext &p_context) {
	const FontSizeNode &node = p_nodes[r_index++];
	const float vw = p_context.viewport_width;
	const float vh = p_context.viewport_height;
	switch (node.op) {
		case AstraCSSFontSize::PX: return node.value;
		case AstraCSSFontSize::EM: return node.value * p_context.parent_size;
		case AstraCSSFontSize::VW: return node.value * vw / 100.0f;
		case AstraCSSFontSize::VH: return node.value * vh / 100.0f;
		case AstraCSSFontSize::VMIN: return node.value * MIN(vw, vh) / 100.0f;
		case AstraCSSFontSize::VMAX: return node.value * MAX(vw, vh) / 100.0f;
		case AstraCSSFontSize::MIN_OF:
		case AstraCSSFontSize::MAX_OF: break;
	}
	float result = resolve_font_size_node(p_nodes, r_index, p_context);
	for (int32_t i = 1; i < node.operands; ++i) {
		const float v = resolve_font_size_node(p_nodes, r_index, p_context);
		result = node.op == AstraCSSFontSize::MIN_OF ? MIN(result, v) : MAX(result, v);
	}
	return result;
}

bool AstraCSSFontSize::is_relative() const {
	for (const Node &node : nodes) {
		if (node.op >= EM && node.op <= VMAX) {
			return true;
		}
	}
	return nodes.is_empty();
}

float AstraCSSFontSize::resolve(const AstraCSSFontContext &p_context) const {
	if (nodes.is_empty()) {
		return p_context.parent_size;
	}
	int index = 0;
	return MAX(0.0f, resolve_font_size_node(nodes, index, p_context));
}

static bool parse_font_length(const String &p_val, FontSizeNode &r_node) {
	if (p_val.contains_char('(')) {
		return false; // parse_value() would take the middle of a clamp().
	}
	if (p_val.ends_with("em") && !p_val.ends_with("rem")) {
		const String num = p_val.substr(0, p_val.length() - 2).strip_edges();
		if (!num.is_valid_float()) return false;
		r_node = { AstraCSSFontSize::EM, static_cast<float>(num.to_float()) };
		return true;
	}
	AstraUIValue val;
	if (!AstraUIStyleSheet::parse_value(p_val, val)) return false;
	switch (val.unit) {
		case ASTRA_UI_UNIT_PX: r_node = { AstraCSSFontSize::PX, val.value }; return true;
		case ASTRA_UI_UNIT_PERCENT: r_node = { AstraCSSFontSize::EM, val.value / 100.0f }; return true;
		case ASTRA_UI_UNIT_VW: r_node = { AstraCSSFontSize::VW, val.value }; return true;
		case ASTRA_UI_UNIT_VH: r_node = { AstraCSSFontSize::VH, val.value }; return true;
		case ASTRA_UI_UNIT_VMIN: r_node = { AstraCSSFontSize::VMIN, val.value }; return true;
		case ASTRA_UI_UNIT_VMAX: r_node = { AstraCSSFontSize::VMAX, val.value }; return true;
		default: return false;
	}
}

// Splits the inside of a function at its own commas, not those of functions in it. False if the parentheses don't match.
static bool split_arguments(const String &p_inner, Vector<String> &r_args) {
	int depth = 0;
	int start = 0;
	for (int i = 0; i < p_inner.length(); ++i) {
		const char32_t c = p_inner[i];
		if (c == '(') {
			++depth;
		} else if (c == ')') {
			if (--depth < 0) {
				return false;
			}
		} else if (c == ',' && depth == 0) {
			r_args.push_back(p_inner.substr(start, i - start));
			start = i + 1;
		}
	}
	r_args.push_back(p_inner.substr(start));
	return depth == 0;
}

// Appends the nodes of a value in lower case. On false, r_nodes is unchanged.
static bool parse_font_size_nodes(const String &p_val, Vector<FontSizeNode> &r_nodes) {
	const String s = p_val.strip_edges();
	const bool is_clamp = s.begins_with("clamp(");
	const bool is_min = s.begins_with("min(");
	if (!is_clamp && !is_min && !s.begins_with("max(")) {
		FontSizeNode node;
		if (!parse_font_length(s, node)) {
			return false;
		}
		r_nodes.push_back(node);
		return true;
	}
	const int open = s.find_char('(');
	Vector<String> args;
	if (!s.ends_with(")") || !split_arguments(s.substr(open + 1, s.length() - open - 2), args)) {
		return false;
	}
	if (!is_clamp) {
		Vector<FontSizeNode> nodes;
		nodes.push_back({ is_min ? AstraCSSFontSize::MIN_OF : AstraCSSFontSize::MAX_OF, 0.0f, static_cast<int32_t>(args.size()) });
		for (const String &arg : args) {
			if (!parse_font_size_nodes(arg, nodes)) {
				return false;
			}
		}
		r_nodes.append_array(nodes);
		return true;
	}
	Vector<FontSizeNode> low;
	Vector<FontSizeNode> middle;
	Vector<FontSizeNode> high;
	if (args.size() != 3 || !parse_font_size_nodes(args[1], middle)) {
		return false;
	}
	// A bound that isn't understood, such as calc(), is ignored.
	if (parse_font_size_nodes(args[0], low)) {
		r_nodes.push_back({ AstraCSSFontSize::MAX_OF, 0.0f, 2 });
		r_nodes.append_array(low);
	}
	if (parse_font_size_nodes(args[2], high)) {
		r_nodes.push_back({ AstraCSSFontSize::MIN_OF, 0.0f, 2 });
		r_nodes.append_array(high);
	}
	r_nodes.append_array(middle);
	return true;
}

static bool parse_font_size(const String &p_val, AstraCSSFontSize &r_size) {
	// Parsing recurses into nested functions and copies the rest of the value each time, so a broken stylesheet could
	// use up the memory or the stack.
	constexpr int MAX_DEPTH = 32;
	int depth = 0;
	for (int i = 0; i < p_val.length(); ++i) {
		if (p_val[i] == '(' && ++depth > MAX_DEPTH) {
			return false;
		}
		if (p_val[i] == ')') {
			--depth;
		}
	}
	AstraCSSFontSize size;
	if (!parse_font_size_nodes(p_val.to_lower(), size.nodes)) {
		return false;
	}
	// A plain negative length is refused; the result of a function is raised to 0 instead.
	if (!p_val.contains_char('(') && size.nodes[0].value < 0.0f) {
		return false;
	}
	r_size = size;
	return true;
}

static bool parse_font_family(const String &p_val, const HashMap<String, String> *p_fonts, String &r_font_path) {
	String fam = p_val.strip_edges();
	if ((fam.begins_with("\"") && fam.ends_with("\"")) || (fam.begins_with("'") && fam.ends_with("'"))) {
		fam = fam.substr(1, fam.length() - 2);
	}
	if (p_fonts) {
		if (const HashMap<String, String>::ConstIterator fit = p_fonts->find(fam.to_lower())) {
			r_font_path = fit->value;
			return true;
		}
	}
	if (fam.begins_with("res://") || fam.begins_with("user://")) {
		r_font_path = fam;
		return true;
	}
	return false;
}

bool AstraUIStyleSheet::apply_declaration(const String &p_prop, const String &p_val, const HashMap<String, String> &p_vars, AstraUIStyle &r_style, AstraCSSCascade &r_cascade, String *r_bg_image, const HashMap<String, String> *p_var_overrides, const HashMap<String, String> *p_fonts, AstraGridDef *r_grid, float *r_backdrop_blur, String *r_cursor, AstraCSSAnimation *r_animation) {
	String v = resolve_vars(p_val, p_vars, p_var_overrides);
	String vl = v.to_lower();

	// Sets an inherited property. A value the parser doesn't understand leaves what weaker declarations set.
	auto apply_inherited = [&vl](AstraCSSSource &r_source, bool p_parsed) {
		if (vl == "inherit" || vl == "unset") {
			r_source = AstraCSSSource::PARENT;
			return true;
		}
		if (p_parsed) {
			r_source = AstraCSSSource::VALUE;
		} else if (r_source == AstraCSSSource::NONE) {
			r_source = AstraCSSSource::UNKNOWN;
		}
		return p_parsed;
	};
	if (p_prop == "color") {
		if (vl == "currentcolor") {
			vl = "inherit"; // For color itself, currentColor is the parent's color.
		}
		return apply_inherited(r_cascade.color, parse_color(v, r_style.text_color));
	}
	if (p_prop == "font-size") return apply_inherited(r_cascade.font_size, parse_font_size(v, r_cascade.font_size_value));
	if (p_prop == "font-weight") return apply_inherited(r_cascade.font_weight, parse_font_weight(v, r_style.font_weight));
	if (p_prop == "text-shadow") return apply_inherited(r_cascade.text_shadow, parse_text_shadow(v, r_style));
	if (p_prop == "font-family") return apply_inherited(r_cascade.font_family, parse_font_family(v, p_fonts, r_cascade.font_path));

	auto apply_color = [&r_cascade](const String &p_color, AstraUIColor &r_color, uint32_t p_current_color_bit) {
		if (p_color.strip_edges().to_lower() == "currentcolor") {
			r_cascade.current_color |= p_current_color_bit;
			return true;
		}
		if (!parse_color(p_color, r_color)) {
			return false;
		}
		r_cascade.current_color &= ~p_current_color_bit;
		return true;
	};

	if (p_prop == "cursor" && r_cursor) {
		*r_cursor = vl.strip_edges();
		return true;
	}

	if (r_animation && p_prop.begins_with("animation")) {
		if (p_prop == "animation") return parse_animation(v, *r_animation);
		if (p_prop == "animation-name") {
			r_animation->name = vl == "none" ? String() : v;
			return true;
		}
		if (p_prop == "animation-duration") {
			float sec = 0.0f;
			if (!parse_animation_time(v, sec) || sec < 0.0f) {
				return false;
			}
			r_animation->duration = sec;
			return true;
		}
		if (p_prop == "animation-delay") return parse_animation_time(v, r_animation->delay);
		if (p_prop == "animation-timing-function") return parse_animation_timing(vl, r_animation->timing);
		if (p_prop == "animation-iteration-count") return parse_animation_iterations(vl, r_animation->iterations);
		if (p_prop == "animation-direction") return parse_animation_direction(vl, r_animation->direction);
		if (p_prop == "animation-fill-mode") return parse_animation_fill(vl, *r_animation);
	}

	if (p_prop == "backdrop-filter" && r_backdrop_blur) {
		if (vl.begins_with("blur(") && vl.ends_with(")")) {
			float px = 0.0f;
			if (parse_px_float(vl.substr(5, vl.length() - 6), px)) {
				*r_backdrop_blur = MAX(0.0f, px);
				return true;
			}
		} else if (vl == "none") {
			*r_backdrop_blur = 0.0f;
			return true;
		}
	}

	if (r_grid) {
		if (p_prop == "display" && vl == "grid") {
			r_grid->is_grid = true;
			r_style.display = ASTRA_UI_DISPLAY_FLEX;
			return true;
		}
		if (p_prop == "grid-template-columns") {
			r_grid->columns = parse_grid_tracks(v);
			return true;
		}
		if (p_prop == "grid-template-rows") {
			r_grid->rows = parse_grid_tracks(v);
			return true;
		}
		if (p_prop == "grid-gap" || p_prop == "gap") {
			Vector<String> parts = split_ws(vl);
			float g0 = 0.0f;
			if (!parts.is_empty() && parse_px_float(parts[0], g0)) {
				float g1 = g0;
				if (parts.size() >= 2) parse_px_float(parts[1], g1);
				r_grid->gap_y = g0;
				r_grid->gap_x = g1;
				r_style.gap_row = g0;
				r_style.gap_column = g1;
				return true;
			}
		}
	}

	if (p_prop == "background-image" && r_bg_image) {
		if (vl == "none") {
			*r_bg_image = String();
			return true;
		}
		if (vl.begins_with("url(") && vl.ends_with(")")) {
			String inner = v.substr(4, v.length() - 5).strip_edges();
			if ((inner.begins_with("\"") && inner.ends_with("\"")) || (inner.begins_with("'") && inner.ends_with("'"))) {
				inner = inner.substr(1, inner.length() - 2);
			}
			*r_bg_image = inner;
			return true;
		}
	}

	if (p_prop == "display") {
		r_style.display = (vl == "none") ? ASTRA_UI_DISPLAY_NONE : ASTRA_UI_DISPLAY_FLEX;
		return true;
	}
	if (p_prop == "position") {
		r_style.position_type = (vl == "absolute") ? ASTRA_UI_POSITION_ABSOLUTE : ASTRA_UI_POSITION_RELATIVE;
		return true;
	}
	if (p_prop == "flex-direction") {
		if (vl == "row") r_style.flex_direction = ASTRA_UI_FLEX_ROW;
		else if (vl == "column") r_style.flex_direction = ASTRA_UI_FLEX_COLUMN;
		else if (vl == "row-reverse") r_style.flex_direction = ASTRA_UI_FLEX_ROW_REVERSE;
		else if (vl == "column-reverse") r_style.flex_direction = ASTRA_UI_FLEX_COLUMN_REVERSE;
		return true;
	}
	if (p_prop == "flex-wrap") {
		if (vl == "wrap") r_style.flex_wrap = ASTRA_UI_WRAP_WRAP;
		else if (vl == "wrap-reverse") r_style.flex_wrap = ASTRA_UI_WRAP_WRAP_REVERSE;
		else r_style.flex_wrap = ASTRA_UI_WRAP_NONE;
		return true;
	}
	if (p_prop == "justify-content") {
		if (vl == "center") r_style.justify_content = ASTRA_UI_JUSTIFY_CENTER;
		else if (vl == "flex-end" || vl == "end") r_style.justify_content = ASTRA_UI_JUSTIFY_FLEX_END;
		else if (vl == "space-between") r_style.justify_content = ASTRA_UI_JUSTIFY_SPACE_BETWEEN;
		else if (vl == "space-around") r_style.justify_content = ASTRA_UI_JUSTIFY_SPACE_AROUND;
		else if (vl == "space-evenly") r_style.justify_content = ASTRA_UI_JUSTIFY_SPACE_EVENLY;
		else r_style.justify_content = ASTRA_UI_JUSTIFY_FLEX_START;
		return true;
	}
	if (p_prop == "align-items") {
		if (vl == "center") r_style.align_items = ASTRA_UI_ALIGN_CENTER;
		else if (vl == "flex-start" || vl == "start") r_style.align_items = ASTRA_UI_ALIGN_FLEX_START;
		else if (vl == "flex-end" || vl == "end") r_style.align_items = ASTRA_UI_ALIGN_FLEX_END;
		else r_style.align_items = ASTRA_UI_ALIGN_STRETCH;
		return true;
	}
	if (p_prop == "flex") {
		Vector<String> parts = vl.split(" ", false);
		if (parts.size() >= 1 && parts[0].is_valid_float()) {
			r_style.flex_grow = static_cast<float>(parts[0].to_float());
			r_style.flex_shrink = (parts.size() >= 2 && parts[1].is_valid_float()) ? static_cast<float>(parts[1].to_float()) : 1.0f;
			if (parts.size() >= 3) {
				parse_value(parts[2], r_style.flex_basis);
			} else {
				r_style.flex_basis = { 0.0f, ASTRA_UI_UNIT_PX };
			}
			return true;
		}
		if (vl == "none") {
			r_style.flex_grow = 0.0f;
			r_style.flex_shrink = 0.0f;
			r_style.flex_basis = { 0.0f, ASTRA_UI_UNIT_AUTO };
			return true;
		}
	}
	if (p_prop == "flex-grow") {
		r_style.flex_grow = static_cast<float>(vl.to_float());
		return true;
	}
	if (p_prop == "flex-shrink") {
		r_style.flex_shrink = static_cast<float>(vl.to_float());
		return true;
	}
	if (p_prop == "flex-basis") return parse_value(v, r_style.flex_basis);
	if (p_prop == "aspect-ratio") {
		r_style.aspect_ratio = static_cast<float>(vl.to_float());
		return true;
	}
	if (p_prop == "align-self") {
		if (vl == "center") r_style.align_self = ASTRA_UI_ALIGN_CENTER;
		else if (vl == "flex-start" || vl == "start") r_style.align_self = ASTRA_UI_ALIGN_FLEX_START;
		else if (vl == "flex-end" || vl == "end") r_style.align_self = ASTRA_UI_ALIGN_FLEX_END;
		else if (vl == "stretch") r_style.align_self = ASTRA_UI_ALIGN_STRETCH;
		else r_style.align_self = ASTRA_UI_ALIGN_AUTO;
		return true;
	}
	if (p_prop == "width") return parse_value(v, r_style.width);
	if (p_prop == "height") return parse_value(v, r_style.height);
	if (p_prop == "min-width") return parse_value(v, r_style.min_width);
	if (p_prop == "min-height") return parse_value(v, r_style.min_height);
	if (p_prop == "max-width") return parse_value(v, r_style.max_width);
	if (p_prop == "max-height") return parse_value(v, r_style.max_height);
	if (p_prop == "left") return parse_value(v, r_style.left);
	if (p_prop == "top") return parse_value(v, r_style.top);
	if (p_prop == "right") return parse_value(v, r_style.right);
	if (p_prop == "bottom") return parse_value(v, r_style.bottom);

	if (p_prop == "gap") {
		float g = 0.0f;
		if (parse_px_float(v, g)) {
			r_style.gap_row = g;
			r_style.gap_column = g;
			return true;
		}
	}
	if (p_prop == "row-gap") return parse_px_float(v, r_style.gap_row);
	if (p_prop == "column-gap") return parse_px_float(v, r_style.gap_column);

	if (p_prop == "padding" || p_prop == "margin") {
		Vector<String> parts = split_ws(v);
		AstraUIValue vals[4];
		if (parts.size() == 1 && parse_value(parts[0], vals[0])) {
			vals[1] = vals[2] = vals[3] = vals[0];
		} else if (parts.size() == 2 && parse_value(parts[0], vals[1]) && parse_value(parts[1], vals[0])) {
			vals[2] = vals[0];
			vals[3] = vals[1];
		} else if (parts.size() == 4 && parse_value(parts[0], vals[1]) && parse_value(parts[1], vals[2]) && parse_value(parts[2], vals[3]) && parse_value(parts[3], vals[0])) {
			// CSS order: top right bottom left -> our order: left top right bottom
		} else {
			return false;
		}
		AstraUIValue *dst = (p_prop == "padding") ? r_style.padding : r_style.margin;
		for (int i = 0; i < 4; ++i) dst[i] = vals[i];
		return true;
	}

	if (p_prop == "padding-left") return parse_value(v, r_style.padding[0]);
	if (p_prop == "padding-top") return parse_value(v, r_style.padding[1]);
	if (p_prop == "padding-right") return parse_value(v, r_style.padding[2]);
	if (p_prop == "padding-bottom") return parse_value(v, r_style.padding[3]);
	if (p_prop == "margin-left") return parse_value(v, r_style.margin[0]);
	if (p_prop == "margin-top") return parse_value(v, r_style.margin[1]);
	if (p_prop == "margin-right") return parse_value(v, r_style.margin[2]);
	if (p_prop == "margin-bottom") return parse_value(v, r_style.margin[3]);

	if (p_prop == "background-color" || p_prop == "background") {
		if (vl.begins_with("linear-gradient(") && vl.ends_with(")")) {
			String inner = v.substr(16, v.length() - 17);
			// Split top-level commas (ignoring commas inside rgba(...))
			Vector<String> stops;
			String cur;
			int paren = 0;
			for (int i = 0; i < inner.length(); ++i) {
				char32_t c = inner[i];
				if (c == '(') paren++;
				else if (c == ')') paren = std::max(0, paren - 1);
				if (c == ',' && paren == 0) {
					stops.push_back(cur.strip_edges());
					cur = String();
				} else {
					cur += c;
				}
			}
			if (!cur.is_empty()) stops.push_back(cur.strip_edges());
			int color_idx = 0;
			float angle = 180.0f;
			if (!stops.is_empty() && stops[0].to_lower().ends_with("deg")) {
				angle = static_cast<float>(stops[0].substr(0, stops[0].length() - 3).to_float());
				color_idx = 1;
			} else if (!stops.is_empty() && stops[0].to_lower().begins_with("to ")) {
				String dir = stops[0].to_lower();
				if (dir.contains("right")) angle = 90.0f;
				else if (dir.contains("left")) angle = 270.0f;
				else if (dir.contains("top")) angle = 0.0f;
				else angle = 180.0f;
				color_idx = 1;
			}
			if (color_idx + 1 < stops.size() &&
					apply_color(resolve_vars(stops[color_idx], p_vars, p_var_overrides), r_style.background_color, ASTRA_CSS_CURRENT_COLOR_BACKGROUND) &&
					apply_color(resolve_vars(stops[color_idx + 1], p_vars, p_var_overrides), r_style.background_color_end, ASTRA_CSS_CURRENT_COLOR_BACKGROUND_END)) {
				r_style.background_gradient_angle = angle;
				r_style.has_gradient = 1;
				return true;
			}
		}
		r_style.has_gradient = 0;
		return apply_color(v, r_style.background_color, ASTRA_CSS_CURRENT_COLOR_BACKGROUND);
	}
	if (p_prop == "border-color") return apply_color(v, r_style.border_color, ASTRA_CSS_CURRENT_COLOR_BORDER);

	if (p_prop == "border-width") {
		float bw = 0.0f;
		if (parse_px_float(v, bw)) {
			for (int i = 0; i < 4; ++i) r_style.border_width[i] = bw;
			return true;
		}
	}
	if (p_prop == "border-radius") {
		float br = 0.0f;
		if (parse_px_float(v, br)) {
			for (int i = 0; i < 4; ++i) r_style.border_radius[i] = br;
			return true;
		}
	}
	if (p_prop == "opacity") {
		r_style.opacity = static_cast<float>(vl.to_float());
		return true;
	}
	if (p_prop == "z-index") {
		r_style.z_index = vl.to_int();
		return true;
	}
	if (p_prop == "overflow" || p_prop == "overflow-y" || p_prop == "overflow-x") {
		if (vl == "hidden") r_style.overflow = ASTRA_UI_OVERFLOW_HIDDEN;
		else if (vl == "scroll" || vl == "auto") r_style.overflow = ASTRA_UI_OVERFLOW_SCROLL;
		else r_style.overflow = ASTRA_UI_OVERFLOW_VISIBLE;
		return true;
	}
	if (p_prop == "pointer-events") {
		r_style.pointer_events = (vl == "none") ? ASTRA_UI_POINTER_NONE : ASTRA_UI_POINTER_AUTO;
		return true;
	}
	if (p_prop == "focusable") {
		r_style.focusable = (vl == "true" || vl == "1") ? 1 : 0;
		return true;
	}
	if (p_prop == "text-align") {
		if (vl == "center") r_style.text_align = ASTRA_UI_TEXT_CENTER;
		else if (vl == "right") r_style.text_align = ASTRA_UI_TEXT_RIGHT;
		else r_style.text_align = ASTRA_UI_TEXT_LEFT;
		return true;
	}
	if (p_prop == "white-space") {
		r_style.white_space_nowrap = (vl == "nowrap") ? 1 : 0;
		return true;
	}
	if (p_prop == "text-overflow") {
		r_style.text_overflow_ellipsis = (vl == "ellipsis") ? 1 : 0;
		return true;
	}
	if (p_prop == "transition" || p_prop == "transition-duration") {
		Vector<String> parts = split_ws(v);
		for (const String &p : parts) {
			float sec = 0.0f;
			if (parse_duration_sec(p, sec)) {
				r_style.transition_duration = sec;
				return true;
			}
		}
	}
	if (p_prop == "box-shadow") {
		Vector<String> parts = split_ws(v);
		if (parts.size() >= 4) {
			parse_px_float(parts[0], r_style.shadow_offset_x);
			parse_px_float(parts[1], r_style.shadow_offset_y);
			parse_px_float(parts[2], r_style.shadow_blur);
			apply_color(parts[3], r_style.shadow_color, ASTRA_CSS_CURRENT_COLOR_SHADOW);
			return true;
		}
	}
	if (p_prop == "transform") {
		if (vl == "none") {
			r_style.transform_x = 0.0f;
			r_style.transform_y = 0.0f;
			r_style.transform_scale = 1.0f;
			return true;
		}
		if (vl.begins_with("scale(") && vl.ends_with(")")) {
			String inner = vl.substr(6, vl.length() - 7).strip_edges();
			r_style.transform_scale = static_cast<float>(inner.to_float());
			return true;
		}
		if (vl.begins_with("translate(") && vl.ends_with(")")) {
			String inner = vl.substr(10, vl.length() - 11);
			Vector<String> xy = inner.split(",", false);
			if (xy.size() >= 2) {
				parse_px_float(xy[0], r_style.transform_x);
				parse_px_float(xy[1], r_style.transform_y);
				return true;
			}
		}
	}
	return false;
}
