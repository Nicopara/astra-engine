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

struct AstraCSSKeyframe {
	float offset = 0.0f; // 0 is 'from', 1 is 'to'.
	Vector<AstraCSSDecl> declarations;
};

struct AstraCSSKeyframes {
	String name;
	float min_vp_width = 0.0f;
	float max_vp_width = 1e9f;
	Vector<AstraCSSKeyframe> frames; // By ascending offset, each offset once.
};

enum AstraCSSTiming {
	ASTRA_CSS_TIMING_EASE,
	ASTRA_CSS_TIMING_LINEAR,
	ASTRA_CSS_TIMING_EASE_IN,
	ASTRA_CSS_TIMING_EASE_OUT,
	ASTRA_CSS_TIMING_EASE_IN_OUT,
};

enum AstraCSSAnimationDirection {
	ASTRA_CSS_DIRECTION_NORMAL,
	ASTRA_CSS_DIRECTION_REVERSE,
	ASTRA_CSS_DIRECTION_ALTERNATE,
	ASTRA_CSS_DIRECTION_ALTERNATE_REVERSE,
};

// The animation-* properties of one panel. Not part of AstraUIStyle, so not part of the ABI.
struct AstraCSSAnimation {
	String name; // Empty for none.
	float duration = 0.0f;
	float delay = 0.0f;
	float iterations = 1.0f; // Infinity for 'infinite'.
	AstraCSSTiming timing = ASTRA_CSS_TIMING_EASE;
	AstraCSSAnimationDirection direction = ASTRA_CSS_DIRECTION_NORMAL;
	bool fill_forwards = false;
	bool fill_backwards = false;

	// How far through the keyframes the animation is p_time seconds after it started, from 0 to 1.
	// Returns false while it has no effect: during the delay and after the end, unless the fill mode covers them.
	bool get_progress(double p_time, float &r_progress) const;
	// Eases the way from one keyframe to the next.
	float ease(float p_t) const;
};

// What a font size can be relative to.
struct AstraCSSFontContext {
	float parent_size = 0.0f;
	float viewport_width = 0.0f;
	float viewport_height = 0.0f;
};

// A length in a font-size. Only one of the units is set.
struct AstraCSSFontLength {
	float px = 0.0f;
	float em = 0.0f; // Percentages too: 100% is 1em.
	float vw = 0.0f;
	float vh = 0.0f;

	bool is_relative() const { return em != 0.0f || vw != 0.0f || vh != 0.0f; }
	bool is_negative() const { return px < 0.0f || em < 0.0f || vw < 0.0f || vh < 0.0f; }
	float resolve(const AstraCSSFontContext &p_context) const {
		return px + em * p_context.parent_size + (vw * p_context.viewport_width + vh * p_context.viewport_height) / 100.0f;
	}
};

struct AstraCSSFontSize {
	AstraCSSFontLength size;
	AstraCSSFontLength min; // The bounds of clamp(), if it has them.
	AstraCSSFontLength max;
	bool has_min = false;
	bool has_max = false;

	bool is_relative() const { return size.is_relative() || (has_min && min.is_relative()) || (has_max && max.is_relative()); }
	float resolve(const AstraCSSFontContext &p_context) const {
		float v = size.resolve(p_context);
		if (has_max) {
			v = MIN(v, max.resolve(p_context));
		}
		if (has_min) {
			v = MAX(v, min.resolve(p_context));
		}
		return MAX(v, 0.0f);
	}
};

// Where the value of an inherited property comes from, after the declarations applied so far.
enum class AstraCSSSource : uint8_t {
	NONE, // No declaration.
	UNKNOWN, // Only declarations the parser doesn't understand.
	VALUE,
	PARENT, // "inherit" or "unset".
};

enum AstraCSSCurrentColor : uint32_t {
	ASTRA_CSS_CURRENT_COLOR_BACKGROUND = 1 << 0,
	ASTRA_CSS_CURRENT_COLOR_BACKGROUND_END = 1 << 1,
	ASTRA_CSS_CURRENT_COLOR_BORDER = 1 << 2,
	ASTRA_CSS_CURRENT_COLOR_SHADOW = 1 << 3,
};

// What the declarations of one panel leave open until its parent's style and its own color are known.
struct AstraCSSCascade {
	AstraCSSSource color = AstraCSSSource::NONE;
	AstraCSSSource font_size = AstraCSSSource::NONE;
	AstraCSSSource font_weight = AstraCSSSource::NONE;
	AstraCSSSource font_family = AstraCSSSource::NONE;
	AstraCSSSource text_shadow = AstraCSSSource::NONE;
	AstraCSSFontSize font_size_value; // With font_size == VALUE.
	String font_path; // With font_family == VALUE.
	uint32_t current_color = 0; // AstraCSSCurrentColor: the properties set to currentColor.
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
	Vector<AstraCSSKeyframes> keyframes;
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
			AstraCSSCascade *r_cascade = nullptr,
			AstraGridDef *r_grid = nullptr,
			float *r_backdrop_blur = nullptr,
			String *r_cursor = nullptr,
			AstraCSSAnimation *r_animation = nullptr) const;

	// The last @keyframes with this name that applies at this viewport width, or null.
	const AstraCSSKeyframes *find_keyframes(const String &p_name, float p_viewport_width) const;

	// font-size and font-family go to r_cascade only.
	static bool apply_declaration(const String &p_prop, const String &p_val, const HashMap<String, String> &p_vars, AstraUIStyle &r_style, AstraCSSCascade &r_cascade, String *r_bg_image = nullptr, const HashMap<String, String> *p_var_overrides = nullptr, const HashMap<String, String> *p_fonts = nullptr, AstraGridDef *r_grid = nullptr, float *r_backdrop_blur = nullptr, String *r_cursor = nullptr, AstraCSSAnimation *r_animation = nullptr);
	static bool parse_color(const String &p_val, AstraUIColor &r_color);
	static bool parse_value(const String &p_val, AstraUIValue &r_val);
};
