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

// One "(feature: value)" of a media query.
struct AstraCSSMediaCondition {
	enum Feature : uint8_t {
		PORTRAIT,
		LANDSCAPE,
		MIN_WIDTH,
		MAX_WIDTH,
		MIN_HEIGHT,
		MAX_HEIGHT,
		MIN_ASPECT_RATIO,
		MAX_ASPECT_RATIO,
	};
	Feature feature = PORTRAIT;
	float value = 0.0f; // Pixels, or the width of an aspect ratio.
	float ratio_height = 1.0f;

	bool matches(float p_viewport_width, float p_viewport_height) const;
};

// One @media block. It applies when its parent block does and all conditions of at least one of its queries hold.
struct AstraCSSMedia {
	Vector<Vector<AstraCSSMediaCondition>> queries;
	int32_t parent = -1; // The @media around this one in AstraUIStyleSheet::media, always at a lower index. -1 for none.
	bool applies = false; // At the viewport size last given to the stylesheet.
};

struct AstraCSSRule {
	Vector<AstraCSSRuleSegment> chain; // [0..N-1], last element is target
	int32_t specificity = 0;
	int32_t order = 0;
	int32_t media = -1; // The @media it is in, in AstraUIStyleSheet::media. -1 for none.
	Vector<AstraCSSDecl> declarations;
};

struct AstraCSSKeyframe {
	float offset = 0.0f; // 0 is 'from', 1 is 'to'.
	Vector<AstraCSSDecl> declarations;
};

struct AstraCSSKeyframes {
	String name;
	int32_t media = -1;
	Vector<AstraCSSKeyframe> frames; // By ascending offset, each offset once.
};

struct AstraCSSVariable {
	String name;
	String value;
	int32_t media = -1;
};

struct AstraCSSFontFace {
	String family;
	String path;
	bool bold = false;
	int32_t media = -1;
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

// A font-size value: lengths, and min() or max() of them. clamp(a, b, c) is max(a, min(b, c)).
struct AstraCSSFontSize {
	enum Op : uint8_t {
		PX, // Factors of what the length is relative to.
		EM, // Percentages too: 100% is 1em.
		VW,
		VH,
		VMIN,
		VMAX,
		MIN_OF, // Of the operands that follow.
		MAX_OF,
	};
	struct Node {
		Op op = PX;
		float value = 0.0f;
		int32_t operands = 0; // Of MIN_OF and MAX_OF.
	};
	Vector<Node> nodes; // Each function before its operands. Empty means the parent's size.

	bool is_relative() const;
	float resolve(const AstraCSSFontContext &p_context) const; // Never negative.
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

	// These three hold what applies at the current viewport size.
	HashMap<String, String> variables;
	HashMap<String, String> font_faces; // Family to its regular face, or its only one.
	HashMap<String, String> bold_faces; // Path in font_faces to the same family's bold face. A family with only a bold face maps to itself.
	Vector<AstraCSSRule> rules;
	Vector<AstraCSSKeyframes> keyframes;
	Vector<AstraCSSMedia> media;
	Vector<AstraCSSVariable> declared_variables; // In source order, like the faces.
	Vector<AstraCSSFontFace> declared_font_faces;
	// The parts of rules that require a state of an ancestor (.btn:hover in ".btn:hover .label").
	Vector<AstraCSSSimpleSelector> ancestor_state_selectors;

	void parse(const String &p_css, float p_viewport_width, float p_viewport_height);
	void clear();
	// Evaluates every @media for a new viewport size. Returns whether one of them started or stopped applying.
	bool update_media(float p_viewport_width, float p_viewport_height);
	bool media_applies(int32_t p_media) const { return p_media < 0 || media[p_media].applies; }
	// Whether some rule styles descendants of p_node by one of its p_flags states.
	bool state_affects_descendants(AstraCSSPanelNode p_node, uint32_t p_flags) const;

	// p_ancestors[0] is the target panel, p_ancestors[1] is its parent, etc.
	void resolve_style(
			const Vector<AstraCSSPanelNode> &p_ancestors,
			AstraUIStyle &r_style,
			String *r_bg_image = nullptr,
			const HashMap<String, String> *p_var_overrides = nullptr,
			AstraCSSCascade *r_cascade = nullptr,
			AstraGridDef *r_grid = nullptr,
			float *r_backdrop_blur = nullptr,
			String *r_cursor = nullptr,
			AstraCSSAnimation *r_animation = nullptr) const;

	// The last @keyframes with this name that applies at the current viewport size, or null.
	const AstraCSSKeyframes *find_keyframes(const String &p_name) const;

	// font-size and font-family go to r_cascade only.
	static bool apply_declaration(const String &p_prop, const String &p_val, const HashMap<String, String> &p_vars, AstraUIStyle &r_style, AstraCSSCascade &r_cascade, String *r_bg_image = nullptr, const HashMap<String, String> *p_var_overrides = nullptr, const HashMap<String, String> *p_fonts = nullptr, AstraGridDef *r_grid = nullptr, float *r_backdrop_blur = nullptr, String *r_cursor = nullptr, AstraCSSAnimation *r_animation = nullptr);
	static bool parse_color(const String &p_val, AstraUIColor &r_color);
	static bool parse_value(const String &p_val, AstraUIValue &r_val);

private:
	void collect_variables_and_faces();
};
