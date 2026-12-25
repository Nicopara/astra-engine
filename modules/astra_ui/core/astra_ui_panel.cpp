#include "astra_ui_panel.h"

#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

#include <algorithm>
#include <cmath>

namespace {

YGEdge edge_from_index(int i) {
	switch (i) {
		case 0:
			return YGEdgeLeft;
		case 1:
			return YGEdgeTop;
		case 2:
			return YGEdgeRight;
		default:
			return YGEdgeBottom;
	}
}

static float resolve_vp_px(const AstraUIValue &v, float vw, float vh) {
	switch (v.unit) {
		case ASTRA_UI_UNIT_VW: return (v.value * 0.01f) * vw;
		case ASTRA_UI_UNIT_VH: return (v.value * 0.01f) * vh;
		case ASTRA_UI_UNIT_VMIN: return (v.value * 0.01f) * std::min(vw, vh);
		case ASTRA_UI_UNIT_VMAX: return (v.value * 0.01f) * std::max(vw, vh);
		default: return v.value;
	}
}

void apply_dim(YGNodeRef node, void (*set_px)(YGNodeRef, float), void (*set_pct)(YGNodeRef, float), void (*set_auto)(YGNodeRef), const AstraUIValue &v, float vw, float vh) {
	switch (v.unit) {
		case ASTRA_UI_UNIT_PX:
		case ASTRA_UI_UNIT_VW:
		case ASTRA_UI_UNIT_VH:
		case ASTRA_UI_UNIT_VMIN:
		case ASTRA_UI_UNIT_VMAX:
			set_px(node, resolve_vp_px(v, vw, vh));
			break;
		case ASTRA_UI_UNIT_PERCENT:
			set_pct(node, v.value);
			break;
		case ASTRA_UI_UNIT_AUTO:
			if (set_auto) {
				set_auto(node);
			} else {
				set_px(node, YGUndefined);
			}
			break;
		default:
			set_px(node, YGUndefined);
			break;
	}
}

void apply_edge_dim(YGNodeRef node, YGEdge edge, void (*set_px)(YGNodeRef, YGEdge, float), void (*set_pct)(YGNodeRef, YGEdge, float), void (*set_auto)(YGNodeRef, YGEdge), const AstraUIValue &v, float vw, float vh) {
	switch (v.unit) {
		case ASTRA_UI_UNIT_PX:
		case ASTRA_UI_UNIT_VW:
		case ASTRA_UI_UNIT_VH:
		case ASTRA_UI_UNIT_VMIN:
		case ASTRA_UI_UNIT_VMAX:
			set_px(node, edge, resolve_vp_px(v, vw, vh));
			break;
		case ASTRA_UI_UNIT_PERCENT:
			set_pct(node, edge, v.value);
			break;
		case ASTRA_UI_UNIT_AUTO:
			if (set_auto) {
				set_auto(node, edge);
			} else {
				set_px(node, edge, YGUndefined);
			}
			break;
		default:
			set_px(node, edge, YGUndefined);
			break;
	}
}

YGSize measure_panel_text(YGNodeConstRef p_node, float p_width, YGMeasureMode p_width_mode, float p_height, YGMeasureMode p_height_mode) {
	const AstraUIPanel *panel = static_cast<const AstraUIPanel *>(YGNodeGetContext(p_node));
	if (!panel || panel->text.is_empty()) {
		return YGSize{ 0.0f, 0.0f };
	}

	Ref<Font> font = panel->font_ref;
	if (font.is_null() && ThemeDB::get_singleton() && ThemeDB::get_singleton()->get_default_theme().is_valid()) {
		font = ThemeDB::get_singleton()->get_default_theme()->get_default_font();
	}

	int font_size = static_cast<int>(panel->style.font_size > 1.0f ? panel->style.font_size : 16.0f);
	float max_w = -1.0f;
	if (!panel->style.white_space_nowrap && p_width_mode != YGMeasureModeUndefined && !std::isnan(p_width)) {
		max_w = p_width;
	}

	Size2 measured;
	if (font.is_valid()) {
		if (max_w > 0.0f) {
			measured = font->get_multiline_string_size(panel->text, HORIZONTAL_ALIGNMENT_LEFT, max_w, font_size);
		} else {
			measured = font->get_string_size(panel->text, HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size);
		}
	} else {
		// Headless / no-theme fallback for unit tests
		float char_w = font_size * 0.55f;
		float line_h = font_size * 1.25f;
		measured = Size2(panel->text.length() * char_w, line_h);
	}

	float out_w = (p_width_mode == YGMeasureModeExactly) ? p_width : std::ceil(measured.x);
	float out_h = (p_height_mode == YGMeasureModeExactly) ? p_height : std::ceil(measured.y);
	return YGSize{ out_w, out_h };
}

bool same_color(const AstraUIColor &p_a, const AstraUIColor &p_b) {
	return p_a.r == p_b.r && p_a.g == p_b.g && p_a.b == p_b.b && p_a.a == p_b.a;
}

bool same_text_shadows(const AstraUIStyle &p_a, const AstraUIStyle &p_b) {
	if (p_a.text_shadow_count != p_b.text_shadow_count) {
		return false;
	}
	for (int i = 0; i < p_a.text_shadow_count; ++i) {
		if (p_a.text_shadow_x[i] != p_b.text_shadow_x[i] || p_a.text_shadow_y[i] != p_b.text_shadow_y[i] || p_a.text_shadow_blur[i] != p_b.text_shadow_blur[i] ||
				!same_color(p_a.text_shadow_color[i], p_b.text_shadow_color[i])) {
			return false;
		}
	}
	return true;
}

void copy_text_shadows(const AstraUIStyle &p_from, AstraUIStyle &r_to) {
	r_to.text_shadow_count = p_from.text_shadow_count;
	for (int i = 0; i < p_from.text_shadow_count; ++i) {
		r_to.text_shadow_x[i] = p_from.text_shadow_x[i];
		r_to.text_shadow_y[i] = p_from.text_shadow_y[i];
		r_to.text_shadow_blur[i] = p_from.text_shadow_blur[i];
		r_to.text_shadow_color[i] = p_from.text_shadow_color[i];
	}
}

enum AstraUIAnimatedProp : uint32_t {
	ANIMATED_COLOR = 1 << 0, // First, because the others can be currentColor.
	ANIMATED_BACKGROUND_COLOR = 1 << 1,
	ANIMATED_BORDER_COLOR = 1 << 2,
	ANIMATED_BACKGROUND_COLOR_END = 1 << 3, // This and the next only follow an animated text color.
	ANIMATED_SHADOW_COLOR = 1 << 4,
	ANIMATED_OPACITY = 1 << 5,
	ANIMATED_TRANSFORM = 1 << 6,
	ANIMATED_WIDTH = 1 << 7,
	ANIMATED_HEIGHT = 1 << 8,
	ANIMATED_MIN_WIDTH = 1 << 9,
	ANIMATED_MIN_HEIGHT = 1 << 10,
	ANIMATED_MAX_WIDTH = 1 << 11,
	ANIMATED_MAX_HEIGHT = 1 << 12,
	ANIMATED_END = 1 << 13,
	ANIMATED_SIZES = ANIMATED_END - ANIMATED_WIDTH,
};

uint32_t animated_prop_from_css(const String &p_name) {
	if (p_name == "background-color" || p_name == "background") return ANIMATED_BACKGROUND_COLOR;
	if (p_name == "border-color") return ANIMATED_BORDER_COLOR;
	if (p_name == "color") return ANIMATED_COLOR;
	if (p_name == "opacity") return ANIMATED_OPACITY;
	if (p_name == "transform") return ANIMATED_TRANSFORM;
	if (p_name == "width") return ANIMATED_WIDTH;
	if (p_name == "height") return ANIMATED_HEIGHT;
	if (p_name == "min-width") return ANIMATED_MIN_WIDTH;
	if (p_name == "min-height") return ANIMATED_MIN_HEIGHT;
	if (p_name == "max-width") return ANIMATED_MAX_WIDTH;
	if (p_name == "max-height") return ANIMATED_MAX_HEIGHT;
	return 0;
}

float mix(float p_from, float p_to, float p_t) {
	return p_from + (p_to - p_from) * p_t;
}

AstraUIColor mix(const AstraUIColor &p_from, const AstraUIColor &p_to, float p_t) {
	return { mix(p_from.r, p_to.r, p_t), mix(p_from.g, p_to.g, p_t), mix(p_from.b, p_to.b, p_t), mix(p_from.a, p_to.a, p_t) };
}

bool is_length(const AstraUIValue &p_value) {
	return p_value.unit != ASTRA_UI_UNIT_AUTO && p_value.unit != ASTRA_UI_UNIT_UNDEFINED;
}

// What lengths in different units are converted to pixels with.
struct SizeContext {
	float vw = 0.0f;
	float vh = 0.0f;
	float percent_width = NAN; // What 100% is, or NaN if that isn't known.
	float percent_height = NAN;
};

AstraUIValue mix_size(const AstraUIValue &p_from, const AstraUIValue &p_to, float p_t, const SizeContext &p_context, float p_percent) {
	if (p_from.unit == p_to.unit) {
		return { mix(p_from.value, p_to.value, p_t), p_from.unit };
	}
	if (p_t <= 0.0f) {
		return p_from;
	}
	if (p_t >= 1.0f) {
		return p_to;
	}
	if (is_length(p_from) && is_length(p_to)) {
		// 0 is the same in every unit.
		if (p_from.value == 0.0f) {
			return { p_to.value * p_t, p_to.unit };
		}
		if (p_to.value == 0.0f) {
			return { p_from.value * (1.0f - p_t), p_from.unit };
		}
		auto to_px = [&](const AstraUIValue &p_value) {
			return p_value.unit == ASTRA_UI_UNIT_PERCENT ? p_value.value * 0.01f * p_percent : resolve_vp_px(p_value, p_context.vw, p_context.vh);
		};
		const float px = mix(to_px(p_from), to_px(p_to), p_t);
		if (!std::isnan(px)) {
			return { px, ASTRA_UI_UNIT_PX };
		}
	}
	return p_t < 0.5f ? p_from : p_to;
}

void mix_prop(uint32_t p_prop, const AstraUIStyle &p_from, const AstraUIStyle &p_to, float p_t, const SizeContext &p_context, AstraUIStyle &r_style) {
	switch (p_prop) {
		case ANIMATED_BACKGROUND_COLOR:
			r_style.background_color = mix(p_from.background_color, p_to.background_color, p_t);
			break;
		case ANIMATED_BORDER_COLOR:
			r_style.border_color = mix(p_from.border_color, p_to.border_color, p_t);
			break;
		case ANIMATED_COLOR:
			r_style.text_color = mix(p_from.text_color, p_to.text_color, p_t);
			break;
		case ANIMATED_BACKGROUND_COLOR_END:
			r_style.background_color_end = mix(p_from.background_color_end, p_to.background_color_end, p_t);
			break;
		case ANIMATED_SHADOW_COLOR:
			r_style.shadow_color = mix(p_from.shadow_color, p_to.shadow_color, p_t);
			break;
		case ANIMATED_OPACITY:
			r_style.opacity = mix(p_from.opacity, p_to.opacity, p_t);
			break;
		case ANIMATED_TRANSFORM:
			r_style.transform_x = mix(p_from.transform_x, p_to.transform_x, p_t);
			r_style.transform_y = mix(p_from.transform_y, p_to.transform_y, p_t);
			r_style.transform_scale = mix(p_from.transform_scale, p_to.transform_scale, p_t);
			break;
		case ANIMATED_WIDTH:
			r_style.width = mix_size(p_from.width, p_to.width, p_t, p_context, p_context.percent_width);
			break;
		case ANIMATED_HEIGHT:
			r_style.height = mix_size(p_from.height, p_to.height, p_t, p_context, p_context.percent_height);
			break;
		case ANIMATED_MIN_WIDTH:
			r_style.min_width = mix_size(p_from.min_width, p_to.min_width, p_t, p_context, p_context.percent_width);
			break;
		case ANIMATED_MIN_HEIGHT:
			r_style.min_height = mix_size(p_from.min_height, p_to.min_height, p_t, p_context, p_context.percent_height);
			break;
		case ANIMATED_MAX_WIDTH:
			r_style.max_width = mix_size(p_from.max_width, p_to.max_width, p_t, p_context, p_context.percent_width);
			break;
		case ANIMATED_MAX_HEIGHT:
			r_style.max_height = mix_size(p_from.max_height, p_to.max_height, p_t, p_context, p_context.percent_height);
			break;
	}
}

// Whether a node's width is set or comes from its parent, and not from its content.
bool has_own_width(YGNodeConstRef p_node) {
	auto is_set = [](YGValue p_value) { return p_value.unit == YGUnitPoint || p_value.unit == YGUnitPercent; };
	const YGValue width = YGNodeStyleGetWidth(p_node);
	YGNodeConstRef parent = YGNodeGetParent(const_cast<YGNodeRef>(p_node));
	if (width.unit == YGUnitPoint || !parent) {
		return true;
	}
	if (width.unit == YGUnitPercent) {
		return has_own_width(parent);
	}
	if (YGNodeStyleGetPositionType(p_node) == YGPositionTypeAbsolute) {
		return is_set(YGNodeStyleGetPosition(p_node, YGEdgeLeft)) && is_set(YGNodeStyleGetPosition(p_node, YGEdgeRight)) && has_own_width(parent);
	}
	const YGFlexDirection direction = YGNodeStyleGetFlexDirection(parent);
	const YGAlign align_self = YGNodeStyleGetAlignSelf(p_node);
	const YGAlign align = align_self == YGAlignAuto ? YGNodeStyleGetAlignItems(parent) : align_self;
	if (direction == YGFlexDirectionColumn || direction == YGFlexDirectionColumnReverse) {
		return align == YGAlignStretch && has_own_width(parent);
	}
	// In a row, a panel with a flex-basis has that width, and a growing one takes the space that is left as well.
	const bool grows = YGNodeStyleGetFlexGrow(p_node) > 0.0f;
	const YGValue basis = YGNodeStyleGetFlexBasis(p_node);
	if (is_set(basis)) {
		return (basis.unit == YGUnitPoint && !grows) || has_own_width(parent);
	}
	// Without one it starts from its content, which can widen it unless it shrinks back. In a scrolling row it doesn't:
	// sync_yoga_style() sets flex-shrink to 0 there. In a wrapping row it can move to a line of its own instead.
	const bool shrinks = YGNodeStyleGetFlexShrink(p_node) > 0.0f && YGNodeStyleGetFlexWrap(parent) == YGWrapNoWrap;
	return grows && shrinks && has_own_width(parent);
}

// Percentages count from the parent's inside, as of the last layout.
SizeContext get_size_context(const AstraUIPanel *p_panel, const AstraUIPanel *p_parent, float p_vw, float p_vh) {
	SizeContext context;
	context.vw = p_vw;
	context.vh = p_vh;
	if (!p_parent || p_parent->grid.is_grid) {
		return context;
	}
	YGNodeConstRef node = p_parent->yg_node;
	auto inside = [&](float p_size, YGEdge p_a, YGEdge p_b) {
		float size = p_size - YGNodeLayoutGetBorder(node, p_a) - YGNodeLayoutGetBorder(node, p_b);
		if (p_panel->style.position_type != ASTRA_UI_POSITION_ABSOLUTE) {
			size -= YGNodeLayoutGetPadding(node, p_a) + YGNodeLayoutGetPadding(node, p_b);
		}
		return size > 0.0f ? size : NAN;
	};
	// Otherwise the parent's size may come from this very panel.
	if (has_own_width(node)) {
		context.percent_width = inside(YGNodeLayoutGetWidth(node), YGEdgeLeft, YGEdgeRight);
	} else if (YGNodeStyleGetMinWidth(node).unit == YGUnitPoint) {
		// The laid-out width can be more than this, but then it comes from the content.
		context.percent_width = inside(YGNodeStyleGetMinWidth(node).value, YGEdgeLeft, YGEdgeRight);
	}
	if (is_length(p_parent->style.height)) {
		context.percent_height = inside(YGNodeLayoutGetHeight(node), YGEdgeTop, YGEdgeBottom);
	}
	return context;
}

void copy_animated_props(uint32_t p_props, const AstraUIStyle &p_from, AstraUIStyle &r_to) {
	for (uint32_t prop = 1; prop < ANIMATED_END; prop <<= 1) {
		if (p_props & prop) {
			mix_prop(prop, p_from, p_from, 0.0f, SizeContext(), r_to);
		}
	}
}

// The animated properties behind AstraCSSCurrentColor bits.
uint32_t animated_props_from_current_color(uint32_t p_current_color) {
	uint32_t props = 0;
	if (p_current_color & ASTRA_CSS_CURRENT_COLOR_BACKGROUND) props |= ANIMATED_BACKGROUND_COLOR;
	if (p_current_color & ASTRA_CSS_CURRENT_COLOR_BACKGROUND_END) props |= ANIMATED_BACKGROUND_COLOR_END;
	if (p_current_color & ASTRA_CSS_CURRENT_COLOR_BORDER) props |= ANIMATED_BORDER_COLOR;
	if (p_current_color & ASTRA_CSS_CURRENT_COLOR_SHADOW) props |= ANIMATED_SHADOW_COLOR;
	return props;
}

void set_animated_color(uint32_t p_prop, const AstraUIColor &p_color, AstraUIStyle &r_style) {
	switch (p_prop) {
		case ANIMATED_COLOR: r_style.text_color = p_color; break;
		case ANIMATED_BACKGROUND_COLOR: r_style.background_color = p_color; break;
		case ANIMATED_BORDER_COLOR: r_style.border_color = p_color; break;
		case ANIMATED_BACKGROUND_COLOR_END: r_style.background_color_end = p_color; break;
		case ANIMATED_SHADOW_COLOR: r_style.shadow_color = p_color; break;
		default: break;
	}
}

bool same_value(const AstraUIValue &p_a, const AstraUIValue &p_b) {
	return p_a.value == p_b.value && p_a.unit == p_b.unit;
}

bool same_animated_look(const AstraUIStyle &p_a, const AstraUIStyle &p_b) {
	return same_color(p_a.background_color, p_b.background_color) && same_color(p_a.border_color, p_b.border_color) &&
			same_color(p_a.background_color_end, p_b.background_color_end) && same_color(p_a.shadow_color, p_b.shadow_color) &&
			same_color(p_a.text_color, p_b.text_color) && p_a.opacity == p_b.opacity && p_a.transform_x == p_b.transform_x &&
			p_a.transform_y == p_b.transform_y && p_a.transform_scale == p_b.transform_scale;
}

bool same_animated_sizes(const AstraUIStyle &p_a, const AstraUIStyle &p_b) {
	return same_value(p_a.width, p_b.width) && same_value(p_a.height, p_b.height) && same_value(p_a.min_width, p_b.min_width) &&
			same_value(p_a.min_height, p_b.min_height) && same_value(p_a.max_width, p_b.max_width) && same_value(p_a.max_height, p_b.max_height);
}

void free_canvas_items(AstraUIPanel *p_panel) {
	RenderingServer *rs = RenderingServer::get_singleton();
	for (uint64_t *rid : { &p_panel->glass_ci_rid, &p_panel->sdf_ci_rid, &p_panel->text_ci_rid, &p_panel->text_group_ci_rid, &p_panel->screen_copy_ci_rid, &p_panel->content_ci_rid, &p_panel->own_ci_rid }) {
		if (*rid != 0 && rs) {
			rs->free_rid(RID::from_uint64(*rid));
			*rid = 0;
		}
	}
}

} // namespace

AstraUIRootState::AstraUIRootState(uint64_t p_canvas_item_rid_id) :
		canvas_item_rid_id(p_canvas_item_rid_id) {
	yg_config = YGConfigNew();
	YGConfigSetPointScaleFactor(yg_config, 1.0f);
	YGConfigSetUseWebDefaults(yg_config, true);

	root_panel_id = create_panel();
	AstraUIPanel *root = get_panel(root_panel_id);
	if (root) {
		astra_ui_style_default(&root->style);
		root->style.width = { viewport_width, ASTRA_UI_UNIT_PX };
		root->style.height = { viewport_height, ASTRA_UI_UNIT_PX };
		root->style.flex_direction = ASTRA_UI_FLEX_COLUMN;
		sync_yoga_style(root);
	}
}

AstraUIRootState::~AstraUIRootState() {
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (kv.value) {
			free_canvas_items(kv.value);
			if (kv.value->yg_node) {
				YGNodeFree(kv.value->yg_node);
			}
			memdelete(kv.value);
		}
	}
	panels.clear();
	if (debug_ci_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(debug_ci_rid));
		debug_ci_rid = 0;
	}
	if (glass_material_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(glass_material_rid));
		glass_material_rid = 0;
	}
	if (glass_shader_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(glass_shader_rid));
		glass_shader_rid = 0;
	}
	if (sdf_material_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(sdf_material_rid));
		sdf_material_rid = 0;
	}
	if (sdf_shader_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(sdf_shader_rid));
		sdf_shader_rid = 0;
	}
	if (cursor_screen_copy_ci_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(cursor_screen_copy_ci_rid));
		cursor_screen_copy_ci_rid = 0;
	}
	if (cursor_ci_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(cursor_ci_rid));
		cursor_ci_rid = 0;
	}
	if (cursor_prompt_ci_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(cursor_prompt_ci_rid));
		cursor_prompt_ci_rid = 0;
	}
	if (cursor_material_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(cursor_material_rid));
		cursor_material_rid = 0;
	}
	if (cursor_shader_rid != 0 && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(RID::from_uint64(cursor_shader_rid));
		cursor_shader_rid = 0;
	}
	if (yg_config) {
		YGConfigFree(yg_config);
		yg_config = nullptr;
	}
}

AstraUIPanel *AstraUIRootState::get_panel(int64_t p_id) const {
	const HashMap<int64_t, AstraUIPanel *>::ConstIterator it = panels.find(p_id);
	return it ? it->value : nullptr;
}

int64_t AstraUIRootState::create_panel() {
	AstraUIPanel *panel = memnew(AstraUIPanel);
	panel->id = next_panel_id++;
	panel->yg_node = YGNodeNewWithConfig(yg_config);
	YGNodeSetContext(panel->yg_node, panel);
	astra_ui_style_default(&panel->style);
	sync_yoga_style(panel);
	panels.insert(panel->id, panel);
	layout_dirty = true;
	paint_dirty = true;
	return panel->id;
}

void AstraUIRootState::destroy_panel(int64_t p_id) {
	if (p_id == root_panel_id) {
		return;
	}
	AstraUIPanel *panel = get_panel(p_id);
	if (!panel) {
		return;
	}

	if (panel->parent_id != 0) {
		remove_child(panel->parent_id, p_id);
	}

	Vector<int64_t> children_copy = panel->children;
	for (int64_t child_id : children_copy) {
		destroy_panel(child_id);
	}

	if (hovered_panel_id == p_id) {
		hovered_panel_id = 0;
	}
	if (active_panel_id == p_id) {
		active_panel_id = 0;
	}
	if (focused_panel_id == p_id) {
		focused_panel_id = 0;
	}

	free_canvas_items(panel);
	if (panel->yg_node) {
		YGNodeFree(panel->yg_node);
	}
	panels.erase(p_id);
	memdelete(panel);
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::append_child(int64_t p_parent_id, int64_t p_child_id) {
	AstraUIPanel *parent = get_panel(p_parent_id);
	insert_child(p_parent_id, p_child_id, parent ? static_cast<int32_t>(parent->children.size()) : 0);
}

void AstraUIRootState::insert_child(int64_t p_parent_id, int64_t p_child_id, int32_t p_index) {
	AstraUIPanel *parent = get_panel(p_parent_id);
	AstraUIPanel *child = get_panel(p_child_id);
	if (!parent || !child || p_parent_id == p_child_id) {
		return;
	}

	if (child->parent_id != 0) {
		remove_child(child->parent_id, p_child_id);
	}

	int32_t idx = std::clamp(p_index, int32_t(0), static_cast<int32_t>(parent->children.size()));
	parent->children.insert(idx, p_child_id);
	child->parent_id = p_parent_id;

	if (YGNodeHasMeasureFunc(parent->yg_node)) {
		YGNodeSetMeasureFunc(parent->yg_node, nullptr);
	}
	YGNodeInsertChild(parent->yg_node, child->yg_node, static_cast<size_t>(idx));
	restart_animations(child);
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::remove_child(int64_t p_parent_id, int64_t p_child_id) {
	AstraUIPanel *parent = get_panel(p_parent_id);
	AstraUIPanel *child = get_panel(p_child_id);
	if (!parent || !child || child->parent_id != p_parent_id) {
		return;
	}

	int64_t pos = parent->children.find(p_child_id);
	if (pos >= 0) {
		parent->children.remove_at(pos);
	}
	child->parent_id = 0;
	YGNodeRemoveChild(parent->yg_node, child->yg_node);

	if (parent->children.is_empty() && !parent->text.is_empty()) {
		YGNodeSetMeasureFunc(parent->yg_node, measure_panel_text);
	}

	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::set_viewport_size(float p_width, float p_height) {
	const float width = std::max(1.0f, p_width);
	const float height = std::max(1.0f, p_height);
	if (viewport_width == width && viewport_height == height) {
		return;
	}
	viewport_width = width;
	viewport_height = height;
	const bool media_changed = stylesheet.update_media(width, height);
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (!kv.value) {
			continue;
		}
		if (media_changed) {
			update_font_ref(kv.value); // Another bold face may apply now.
		}
		if (kv.key == root_panel_id) {
			continue;
		}
		if (!kv.value->has_inline_style) {
			kv.value->dirty_style = true;
		} else {
			set_style(kv.key, kv.value->style);
		}
	}
	layout_dirty = true;
	paint_dirty = true;
	if (const AstraUIPanel *root_panel = get_panel(root_panel_id)) {
		AstraUIStyle s = root_panel->style;
		s.width = { viewport_width, ASTRA_UI_UNIT_PX };
		s.height = { viewport_height, ASTRA_UI_UNIT_PX };
		set_style(root_panel_id, s);
	}
}

void AstraUIRootState::set_stylesheet(const String &p_css) {
	stylesheet.parse(p_css, viewport_width, viewport_height);
	emboldened_fonts.clear();
	Vector<String> failed_fonts;
	for (const KeyValue<String, Ref<Font>> &kv : font_cache) {
		if (kv.value.is_null()) {
			failed_fonts.push_back(kv.key);
		}
	}
	for (const String &path : failed_fonts) {
		font_cache.erase(path); // Try again: the file may have been added since.
	}
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (kv.value) {
			update_font_ref(kv.value); // The new sheet may name other bold faces.
		}
	}
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (kv.value && !kv.value->has_inline_style && kv.key != root_panel_id) {
			kv.value->dirty_style = true;
		}
	}
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::set_css_var(const String &p_name, const String &p_value) {
	css_var_overrides[p_name] = p_value;
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (kv.value && !kv.value->has_inline_style && kv.key != root_panel_id) {
			kv.value->dirty_style = true;
		}
	}
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::clear_css_vars() {
	css_var_overrides.clear();
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (kv.value && !kv.value->has_inline_style && kv.key != root_panel_id) {
			kv.value->dirty_style = true;
		}
	}
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::set_glass_material(uint64_t p_material_rid_id) {
	if (custom_glass_material_rid == p_material_rid_id) {
		return;
	}
	custom_glass_material_rid = p_material_rid_id;
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (kv.value) {
			kv.value->dirty_paint = true;
		}
	}
	paint_dirty = true;
}

void AstraUIRootState::set_content_warp_material(uint64_t p_material_rid_id) {
	if (content_warp_material_rid == p_material_rid_id) {
		return;
	}
	content_warp_material_rid = p_material_rid_id;
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (kv.value) {
			kv.value->dirty_paint = true;
		}
	}
	paint_dirty = true;
}

void AstraUIRootState::set_panel_meta(int64_t p_panel_id, const String &p_tag, const String &p_id_attr, const String &p_classes) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel) {
		return;
	}
	// Once renamed, the panel may no longer match the rule that styles its descendants by its state.
	const bool restyle_descendants = state_affects_descendants(panel, panel->state_flags);
	panel->tag = p_tag.to_lower();
	panel->id_attr = p_id_attr;
	panel->classes.clear();
	for (const String &cls : p_classes.split(" ", false)) {
		panel->classes.push_back(cls);
	}
	if (restyle_descendants || state_affects_descendants(panel, panel->state_flags)) {
		mark_subtree_style_dirty(panel);
	} else if (!panel->has_inline_style) {
		panel->dirty_style = true;
	}
}

void AstraUIRootState::set_style(int64_t p_panel_id, const AstraUIStyle &p_style) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel) {
		return;
	}
	panel->has_inline_style = true;
	panel->dirty_style = false;
	panel->clear_animation();
	if (panel->style.font_size != p_style.font_size || panel->style.white_space_nowrap != p_style.white_space_nowrap) {
		mark_text_metrics_dirty(panel);
	}
	panel->style = p_style;
	panel->style.text_shadow_count = std::clamp(p_style.text_shadow_count, 0, ASTRA_UI_MAX_TEXT_SHADOWS);
	panel->target_style = panel->style;
	// A style struct sets every property it has. The font family is not one of them.
	panel->inherited_props &= ASTRA_UI_INHERIT_FONT_FAMILY;
	panel->current_color = 0;
	update_font_ref(panel);
	sync_yoga_style(panel);
	panel->dirty_paint = true;
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::set_inline_css(int64_t p_panel_id, const String &p_css) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel || panel->inline_css == p_css) {
		return;
	}
	panel->inline_css = p_css;
	panel->has_inline_style = false;
	panel->dirty_style = true;
}

void AstraUIRootState::clear_inline_style(int64_t p_panel_id) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel || !panel->has_inline_style) {
		return;
	}
	panel->has_inline_style = false;
	panel->dirty_style = true;
}

void AstraUIRootState::step_transitions(float p_dt) {
	if (water_cursor_enabled) {
		cursor_time += p_dt;
		const float decay = std::exp(-p_dt * 12.0f);
		pointer_vx *= decay;
		pointer_vy *= decay;
		click_pulse = std::max(0.0f, click_pulse - p_dt * 3.5f);
		const String cur = get_hovered_cursor();
		const float target_hover = (cur == "pointer" || cur == "text" || cur == "grab" || cur == "grabbing") ? 1.0f : 0.0f;
		hover_blend += (target_hover - hover_blend) * std::min(1.0f, p_dt * 14.0f);
	}
	refresh_emboldened_fonts();
	if (AstraUIPanel *root = get_panel(root_panel_id)) {
		for (int64_t child_id : root->children) {
			step_panel(get_panel(child_id), p_dt, false);
		}
	}
}

// Parents go first, because children inherit from the parent's style of this frame.
void AstraUIRootState::step_panel(AstraUIPanel *p, float p_dt, bool p_parent_hidden) {
	if (!p) {
		return;
	}
	// Rules, inheritance and transitions work on the panel's own values; the animated ones go on top at the end.
	if (AstraUIAnimation *animation = p->animation) {
		animation->shown = p->style;
		if (animation->applied) {
			copy_animated_props(animation->applied, animation->base, p->style);
			animation->applied = 0;
		}
	}
	const bool restyle = p->dirty_style && !p->has_inline_style;
	if (restyle) {
		resolve_panel_style(p);
	}
	inherit_from_parent(p);
	apply_current_color(p);

	auto lerp_f = [](float a, float b, float t) { return a + (b - a) * t; };
	auto lerp_c = [&](const AstraUIColor &a, const AstraUIColor &b, float t, bool &r_changed) {
		if (std::abs(a.r - b.r) < 0.002f && std::abs(a.g - b.g) < 0.002f && std::abs(a.b - b.b) < 0.002f && std::abs(a.a - b.a) < 0.002f) {
			return b;
		}
		r_changed = true;
		return AstraUIColor{ lerp_f(a.r, b.r, t), lerp_f(a.g, b.g, t), lerp_f(a.b, b.b, t), lerp_f(a.a, b.a, t) };
	};

	if (p->target_style.transition_duration > 0.001f && p_dt > 0.0f) {
		float t = std::clamp(p_dt / p->target_style.transition_duration, 0.0f, 1.0f);
		bool changed = false;
		p->style.background_color = lerp_c(p->style.background_color, p->target_style.background_color, t, changed);
		p->style.border_color = lerp_c(p->style.border_color, p->target_style.border_color, t, changed);
		p->style.text_color = lerp_c(p->style.text_color, p->target_style.text_color, t, changed);
		if (std::abs(p->style.opacity - p->target_style.opacity) > 0.002f) {
			p->style.opacity = lerp_f(p->style.opacity, p->target_style.opacity, t);
			changed = true;
		} else {
			p->style.opacity = p->target_style.opacity;
		}
		if (std::abs(p->style.transform_scale - p->target_style.transform_scale) > 0.002f) {
			p->style.transform_scale = lerp_f(p->style.transform_scale, p->target_style.transform_scale, t);
			changed = true;
		} else {
			p->style.transform_scale = p->target_style.transform_scale;
		}
		if (std::abs(p->style.transform_x - p->target_style.transform_x) > 0.05f || std::abs(p->style.transform_y - p->target_style.transform_y) > 0.05f) {
			p->style.transform_x = lerp_f(p->style.transform_x, p->target_style.transform_x, t);
			p->style.transform_y = lerp_f(p->style.transform_y, p->target_style.transform_y, t);
			changed = true;
		} else {
			p->style.transform_x = p->target_style.transform_x;
			p->style.transform_y = p->target_style.transform_y;
		}
		if (changed) {
			p->dirty_paint = true;
			paint_dirty = true;
		}
	}

	const bool hidden = p_parent_hidden || p->style.display == ASTRA_UI_DISPLAY_NONE;
	if (p->animation) {
		if (hidden) {
			suspend_animation(p);
		} else {
			step_animation(p, p_dt, restyle);
		}
	}

	// Smooth scroll inertia decay
	if (p->style.overflow == ASTRA_UI_OVERFLOW_SCROLL && (std::abs(p->scroll_vel_x) > 0.5f || std::abs(p->scroll_vel_y) > 0.5f) && p_dt > 0.0f) {
		set_scroll(p->id, p->scroll_x + p->scroll_vel_x * p_dt, p->scroll_y + p->scroll_vel_y * p_dt);
		float damping = std::exp(-10.0f * p_dt);
		p->scroll_vel_x *= damping;
		p->scroll_vel_y *= damping;
		if (std::abs(p->scroll_vel_x) <= 0.5f) p->scroll_vel_x = 0.0f;
		if (std::abs(p->scroll_vel_y) <= 0.5f) p->scroll_vel_y = 0.0f;
	}

	for (int64_t child_id : p->children) {
		step_panel(get_panel(child_id), p_dt, hidden);
	}
}

void AstraUIRootState::resolve_panel_style(AstraUIPanel *p) {
	p->dirty_style = false;
	AstraUIStyle resolved{};
	astra_ui_style_default(&resolved);
	const bool is_text_tag = p->tag == "p" || p->tag == "span" || p->tag == "b" || p->tag == "strong" || p->tag == "em";
	if (is_text_tag) {
		if (p->tag == "span" || !p->children.is_empty()) {
			resolved.flex_direction = ASTRA_UI_FLEX_ROW;
			resolved.flex_wrap = ASTRA_UI_WRAP_WRAP;
			resolved.align_items = ASTRA_UI_ALIGN_BASELINE;
		}
	}
	AstraCSSCascade cascade;
	if (p->tag == "b" || p->tag == "strong") {
		resolved.font_weight = 700;
		cascade.font_weight = AstraCSSSource::VALUE;
	}
	Vector<AstraCSSPanelNode> ancestors;
	const AstraUIPanel *cur_p = p;
	while (cur_p) {
		ancestors.push_back({ cur_p->tag, cur_p->id_attr, cur_p->classes, cur_p->state_flags });
		cur_p = cur_p->parent_id != 0 ? get_panel(cur_p->parent_id) : nullptr;
	}
	String bg_image;
	String cursor_str;
	AstraGridDef grid_def;
	float blur = 0.0f;
	AstraCSSAnimation animation;
	stylesheet.resolve_style(ancestors, resolved, &bg_image, css_var_overrides.is_empty() ? nullptr : &css_var_overrides, &cascade, &grid_def, &blur, &cursor_str, &animation);
	if (!p->inline_css.is_empty()) {
		Vector<String> decls = p->inline_css.split(";");
		const HashMap<String, String> *var_ovr = css_var_overrides.is_empty() ? nullptr : &css_var_overrides;
		for (int di = 0; di < decls.size(); ++di) {
			String decl = decls[di].strip_edges();
			int colon = decl.find(":");
			if (colon <= 0) {
				continue;
			}
			String prop = decl.substr(0, colon).strip_edges().to_lower();
			String val = decl.substr(colon + 1).strip_edges();
			AstraUIStyleSheet::apply_declaration(prop, val, stylesheet.variables, resolved, cascade, &bg_image, var_ovr, &stylesheet.font_faces, &grid_def, &blur, &cursor_str, &animation);
		}
	}
	p->grid = grid_def;
	p->css_cursor = cursor_str;
	if (p->backdrop_blur != blur) {
		p->backdrop_blur = blur;
		p->dirty_paint = true;
		paint_dirty = true;
	}
	if (!bg_image.is_empty()) {
		const uint64_t own_texture = p->has_css_texture ? p->own_texture_rid_id : p->texture_rid_id;
		set_texture_path(p->id, bg_image);
		p->has_css_texture = true;
		p->own_texture_rid_id = own_texture;
	} else if (p->has_css_texture) {
		set_texture(p->id, p->own_texture_rid_id);
	}
	p->current_color = cascade.current_color;
	// Inherited properties keep their current value here; inherit_from_parent() runs next and re-measures only on a change.
	p->inherited_props = 0;
	// With only unknown values, the default stays, as it did before these properties were inherited. The text tags always
	// inherited them.
	auto inherits = [&](AstraCSSSource p_source) {
		return p_source == AstraCSSSource::NONE || p_source == AstraCSSSource::PARENT || (p_source == AstraCSSSource::UNKNOWN && is_text_tag);
	};
	if (inherits(cascade.color)) {
		p->inherited_props |= ASTRA_UI_INHERIT_COLOR;
		resolved.text_color = p->style.text_color;
	}
	const bool own_font_size = cascade.font_size == AstraCSSSource::VALUE;
	if (own_font_size && !cascade.font_size_value.is_relative()) {
		resolved.font_size = cascade.font_size_value.resolve(AstraCSSFontContext());
	} else if (own_font_size || inherits(cascade.font_size)) {
		p->inherited_props |= ASTRA_UI_INHERIT_FONT_SIZE;
		p->font_size = own_font_size ? cascade.font_size_value : AstraCSSFontSize();
		resolved.font_size = p->style.font_size;
	}
	if (cascade.font_weight != AstraCSSSource::VALUE) {
		p->inherited_props |= ASTRA_UI_INHERIT_FONT_WEIGHT;
		resolved.font_weight = p->style.font_weight;
	}
	// An invalid list is dropped as a whole, so it doesn't stop the inheritance.
	if (cascade.text_shadow != AstraCSSSource::VALUE) {
		p->inherited_props |= ASTRA_UI_INHERIT_TEXT_SHADOW;
		copy_text_shadows(p->style, resolved);
	}
	const String font_path = cascade.font_family == AstraCSSSource::VALUE ? cascade.font_path : p->api_font_path;
	if (font_path.is_empty() && inherits(cascade.font_family)) {
		p->inherited_props |= ASTRA_UI_INHERIT_FONT_FAMILY;
	} else {
		apply_font_path(p, font_path);
	}
	if (p->style.font_size != resolved.font_size || p->style.white_space_nowrap != resolved.white_space_nowrap) {
		mark_text_metrics_dirty(p);
	}
	p->target_style = resolved;
	if (resolved.transition_duration <= 0.001f) {
		p->style = resolved;
	} else {
		// Apply non-interpolated layout/structural properties immediately
		AstraUIStyle cur = p->style;
		AstraUIColor prev_bg = cur.background_color;
		AstraUIColor prev_bc = cur.border_color;
		AstraUIColor prev_tc = cur.text_color;
		float prev_op = cur.opacity;
		float prev_tx = cur.transform_x;
		float prev_ty = cur.transform_y;
		float prev_ts = cur.transform_scale;
		p->style = resolved;
		p->style.background_color = prev_bg;
		p->style.border_color = prev_bc;
		p->style.text_color = prev_tc;
		p->style.opacity = prev_op;
		p->style.transform_x = prev_tx;
		p->style.transform_y = prev_ty;
		p->style.transform_scale = prev_ts;
	}
	update_animation(p, animation);
	update_font_ref(p);
	sync_yoga_style(p);
	p->dirty_paint = true;
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::update_animation(AstraUIPanel *p, const AstraCSSAnimation &p_css) {
	const AstraCSSKeyframes *keyframes = p_css.name.is_empty() ? nullptr : stylesheet.find_keyframes(p_css.name);
	if (!keyframes) {
		p->clear_animation();
		return;
	}
	// Only another name starts it again. Other changes apply to the running animation.
	if (p->animation && p->animation->css.name != p_css.name) {
		p->clear_animation();
	}
	if (!p->animation) {
		p->animation = memnew(AstraUIAnimation);
	}
	AstraUIAnimation *animation = p->animation;
	animation->css = p_css;
	animation->props = 0;
	animation->frames.clear();
	const HashMap<String, String> *overrides = css_var_overrides.is_empty() ? nullptr : &css_var_overrides;
	for (const AstraCSSKeyframe &keyframe : keyframes->frames) {
		AstraUIAnimation::Frame frame;
		frame.offset = keyframe.offset;
		astra_ui_style_default(&frame.style);
		AstraCSSCascade cascade;
		for (const AstraCSSDecl &decl : keyframe.declarations) {
			const uint32_t prop = animated_prop_from_css(decl.property);
			if (prop != 0 && AstraUIStyleSheet::apply_declaration(decl.property, decl.value, stylesheet.variables, frame.style, cascade, nullptr, overrides)) {
				frame.props |= prop;
			}
		}
		frame.current_color = frame.props & animated_props_from_current_color(cascade.current_color);
		if (cascade.color == AstraCSSSource::PARENT) {
			frame.current_color |= ANIMATED_COLOR;
		}
		animation->props |= frame.props;
		animation->frames.push_back(frame);
	}
}

void AstraUIRootState::step_animation(AstraUIPanel *p, float p_dt, bool p_restyled) {
	AstraUIAnimation *animation = p->animation;
	animation->time = animation->started ? animation->time + p_dt : 0.0;
	animation->started = true;

	float progress = 0.0f;
	if (animation->css.get_progress(animation->time, progress)) {
		uint32_t props = animation->props;
		// What the panel sets to currentColor follows an animated color.
		const uint32_t follows = (props & ANIMATED_COLOR) ? animated_props_from_current_color(p->current_color) : 0;
		props |= follows;
		copy_animated_props(props, p->style, animation->base);
		animation->applied = props;
		SizeContext context;
		if (animation->props & ANIMATED_SIZES) {
			context = get_size_context(p, get_panel(p->parent_id), viewport_width, viewport_height);
		}
		for (uint32_t prop = 1; prop < ANIMATED_END; prop <<= 1) {
			if (!(props & prop)) {
				continue;
			}
			const AstraUIColor current = prop == ANIMATED_COLOR ? get_inherited_style(p).text_color : p->style.text_color;
			if (!(animation->props & prop)) {
				set_animated_color(prop, current, p->style);
				continue;
			}
			for (AstraUIAnimation::Frame &frame : animation->frames) {
				if (frame.current_color & prop) {
					set_animated_color(prop, current, frame.style);
				}
			}
			// Between the nearest keyframes that set this property. The panel's own value stands in for a missing 0% or 100%.
			const AstraUIStyle *own = &animation->base;
			AstraUIStyle own_now;
			if (follows & prop) {
				set_animated_color(prop, current, own_now);
				own = &own_now;
			}
			const AstraUIStyle *from = own;
			const AstraUIStyle *to = own;
			float from_offset = 0.0f;
			float to_offset = 1.0f;
			for (const AstraUIAnimation::Frame &frame : animation->frames) {
				if (!(frame.props & prop)) {
					continue;
				}
				if (frame.offset > progress) {
					to = &frame.style;
					to_offset = frame.offset;
					break;
				}
				from = &frame.style;
				from_offset = frame.offset;
			}
			const float span = to_offset - from_offset;
			mix_prop(prop, *from, *to, span > 0.0f ? animation->css.ease((progress - from_offset) / span) : 0.0f, context, p->style);
		}
	}

	if (p_restyled) {
		// resolve_panel_style() marked everything dirty, but gave Yoga the panel's own sizes.
		if (animation->applied && (animation->props & ANIMATED_SIZES)) {
			sync_yoga_style(p);
		}
		return;
	}
	const bool resized = !same_animated_sizes(animation->shown, p->style);
	if (resized) {
		sync_yoga_style(p);
		layout_dirty = true;
	}
	if (resized || !same_animated_look(animation->shown, p->style)) {
		p->dirty_paint = true;
		paint_dirty = true;
	}
}

void AstraUIRootState::restart_animations(AstraUIPanel *p) {
	if (p->animation) {
		p->animation->started = false;
	}
	for (int64_t child_id : p->children) {
		if (AstraUIPanel *child = get_panel(child_id)) {
			restart_animations(child);
		}
	}
}

// For a panel that isn't displayed, itself or through a parent. The animation starts again once it is.
void AstraUIRootState::suspend_animation(AstraUIPanel *p) {
	if (!p->animation->started) {
		return;
	}
	p->animation->started = false;
	// step_panel() has put the panel's own values back. Yoga and the canvas need them by the time it is displayed,
	// and displaying it again makes the root dirty anyway.
	sync_yoga_style(p);
	p->dirty_paint = true;
}

// The style a panel inherits from: its parent's, or the defaults below the root panel.
const AstraUIStyle &AstraUIRootState::get_inherited_style(const AstraUIPanel *p) const {
	static const AstraUIStyle initial = [] {
		AstraUIStyle style;
		astra_ui_style_default(&style);
		return style;
	}();
	const AstraUIPanel *parent = p->parent_id != root_panel_id ? get_panel(p->parent_id) : nullptr;
	return parent ? parent->style : initial;
}

void AstraUIRootState::inherit_from_parent(AstraUIPanel *p) {
	const AstraUIPanel *parent = p->parent_id != root_panel_id ? get_panel(p->parent_id) : nullptr;
	const AstraUIStyle &from = get_inherited_style(p);

	if (p->inherited_props & ASTRA_UI_INHERIT_COLOR) {
		const AstraUIColor &color = from.text_color;
		p->target_style.text_color = color;
		const AstraUIColor &cur = p->style.text_color;
		// With a transition of its own, the panel eases towards the inherited color instead.
		if (p->target_style.transition_duration <= 0.001f && (cur.r != color.r || cur.g != color.g || cur.b != color.b || cur.a != color.a)) {
			p->style.text_color = color;
			p->dirty_paint = true;
			paint_dirty = true;
		}
	}
	const float font_size = p->font_size.resolve({ from.font_size, viewport_width, viewport_height });
	if ((p->inherited_props & ASTRA_UI_INHERIT_FONT_SIZE) && p->style.font_size != font_size) {
		p->style.font_size = font_size;
		p->target_style.font_size = font_size;
		mark_text_metrics_dirty(p);
	}
	if ((p->inherited_props & ASTRA_UI_INHERIT_FONT_WEIGHT) && p->style.font_weight != from.font_weight) {
		p->style.font_weight = from.font_weight;
		p->target_style.font_weight = from.font_weight;
		update_font_ref(p);
	}
	if ((p->inherited_props & ASTRA_UI_INHERIT_TEXT_SHADOW) && !same_text_shadows(p->style, from)) {
		copy_text_shadows(from, p->style);
		copy_text_shadows(from, p->target_style);
		p->dirty_paint = true;
		paint_dirty = true;
	}
	if (p->inherited_props & ASTRA_UI_INHERIT_FONT_FAMILY) {
		apply_font_path(p, parent ? parent->font_path : String());
	}
}

void AstraUIRootState::apply_current_color(AstraUIPanel *p) {
	if (p->current_color == 0) {
		return;
	}
	auto follow = [&](uint32_t p_bit, AstraUIColor AstraUIStyle::*p_field, bool p_eased) {
		if (!(p->current_color & p_bit)) {
			return;
		}
		// An eased color shares the text color's target, so that the two ease together.
		const AstraUIColor &color = p_eased ? p->target_style.text_color : p->style.text_color;
		p->target_style.*p_field = color;
		AstraUIColor &cur = p->style.*p_field;
		if (!p_eased && (cur.r != color.r || cur.g != color.g || cur.b != color.b || cur.a != color.a)) {
			cur = color;
			p->dirty_paint = true;
			paint_dirty = true;
		}
	};
	// The background and border colors have transitions, the other two don't.
	const bool eased = p->target_style.transition_duration > 0.001f;
	follow(ASTRA_CSS_CURRENT_COLOR_BACKGROUND, &AstraUIStyle::background_color, eased);
	follow(ASTRA_CSS_CURRENT_COLOR_BORDER, &AstraUIStyle::border_color, eased);
	follow(ASTRA_CSS_CURRENT_COLOR_BACKGROUND_END, &AstraUIStyle::background_color_end, false);
	follow(ASTRA_CSS_CURRENT_COLOR_SHADOW, &AstraUIStyle::shadow_color, false);
}

void AstraUIRootState::mark_text_metrics_dirty(AstraUIPanel *p_panel) {
	// Yoga caches measured sizes, and only a node with a measure function may be marked.
	if (YGNodeHasMeasureFunc(p_panel->yg_node)) {
		YGNodeMarkDirty(p_panel->yg_node);
	}
	p_panel->dirty_paint = true;
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::set_text(int64_t p_panel_id, const String &p_text) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel || panel->text == p_text) {
		return;
	}
	panel->text = p_text;
	if (panel->children.is_empty() && !panel->text.is_empty()) {
		YGNodeSetMeasureFunc(panel->yg_node, measure_panel_text);
		YGNodeMarkDirty(panel->yg_node);
	} else if (panel->text.is_empty() && YGNodeHasMeasureFunc(panel->yg_node)) {
		YGNodeSetMeasureFunc(panel->yg_node, nullptr);
	}
	panel->dirty_paint = true;
	layout_dirty = true;
	paint_dirty = true;
}

void AstraUIRootState::set_texture(int64_t p_panel_id, uint64_t p_texture_rid_id) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel) {
		return;
	}
	panel->has_css_texture = false;
	if (panel->texture_rid_id == p_texture_rid_id) {
		return;
	}
	panel->texture_rid_id = p_texture_rid_id;
	panel->dirty_paint = true;
	paint_dirty = true;
}

void AstraUIRootState::set_texture_path(int64_t p_panel_id, const String &p_res_path) {
	if (p_res_path.is_empty()) {
		set_texture(p_panel_id, 0);
		return;
	}
	Ref<Texture2D> tex;
	if (HashMap<String, Ref<Texture2D>>::Iterator it = texture_cache.find(p_res_path)) {
		tex = it->value;
	} else {
		Ref<Resource> res = ResourceLoader::load(p_res_path);
		tex = res;
		if (tex.is_valid()) {
			texture_cache.insert(p_res_path, tex);
		}
	}
	set_texture(p_panel_id, tex.is_valid() ? tex->get_rid().get_id() : 0);
}

void AstraUIRootState::set_font_path(int64_t p_panel_id, const String &p_res_path) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel) {
		return;
	}
	panel->api_font_path = p_res_path;
	if (p_res_path.is_empty()) {
		// Fall back to what the rules set or the parent has.
		panel->inherited_props |= ASTRA_UI_INHERIT_FONT_FAMILY;
		panel->dirty_style = true;
	} else {
		panel->inherited_props &= ~ASTRA_UI_INHERIT_FONT_FAMILY;
	}
	apply_font_path(panel, p_res_path);
}

void AstraUIRootState::apply_font_path(AstraUIPanel *p_panel, const String &p_res_path) {
	if (p_panel->font_path != p_res_path) {
		p_panel->font_path = p_res_path;
		update_font_ref(p_panel);
	}
}

Ref<Font> AstraUIRootState::load_font(const String &p_res_path) {
	if (p_res_path.is_empty()) {
		return Ref<Font>();
	}
	if (const HashMap<String, Ref<Font>>::ConstIterator it = font_cache.find(p_res_path)) {
		return it->value;
	}
	Ref<Font> font = ResourceLoader::load(p_res_path);
	font_cache.insert(p_res_path, font); // A failed load too, so that it isn't tried again on every restyle.
	return font;
}

void AstraUIRootState::update_font_ref(AstraUIPanel *p_panel) {
	Ref<Font> font;
	const bool bold = p_panel->style.font_weight >= AstraUIStyleSheet::BOLD_WEIGHT;
	if (bold) {
		if (const HashMap<String, String>::ConstIterator it = stylesheet.bold_faces.find(p_panel->font_path)) {
			font = load_font(it->value);
		}
	}
	if (font.is_null()) {
		font = load_font(p_panel->font_path);
		if (bold) {
			font = embolden(p_panel->font_path, font);
		}
	}
	if (p_panel->font_ref != font) {
		p_panel->font_ref = font;
		mark_text_metrics_dirty(p_panel);
	}
}

void AstraUIRootState::refresh_emboldened_fonts() {
	Vector<String> stale;
	for (const KeyValue<String, AstraUIEmboldenedFont> &kv : emboldened_fonts) {
		if (kv.value.watcher.is_valid() && kv.value.watcher->changed) {
			stale.push_back(kv.key);
		}
	}
	if (stale.is_empty()) {
		return;
	}
	for (const String &path : stale) {
		emboldened_fonts.erase(path);
	}
	for (KeyValue<int64_t, AstraUIPanel *> &kv : panels) {
		if (kv.value) {
			update_font_ref(kv.value);
		}
	}
}

Ref<Font> AstraUIRootState::embolden(const String &p_res_path, const Ref<Font> &p_font) {
	Ref<Font> base = p_font;
	if (base.is_null() && ThemeDB::get_singleton() && ThemeDB::get_singleton()->get_default_theme().is_valid()) {
		base = ThemeDB::get_singleton()->get_default_theme()->get_default_font();
	}
	if (base.is_null()) {
		return base;
	}
	AstraUIEmboldenedFont &bold = emboldened_fonts[p_res_path];
	if (bold.source != base) {
		bold = AstraUIEmboldenedFont();
		bold.source = base;
		// A variation around another variation ignores the inner one's spacing and axes, so change a copy of it instead.
		const Ref<FontVariation> base_variation = base;
		if (base_variation.is_valid()) {
			bold.font = base_variation->duplicate();
			bold.watcher.instantiate();
			base->connect_changed(callable_mp(bold.watcher.ptr(), &AstraUIFontWatcher::on_changed));
		} else {
			bold.font.instantiate();
			bold.font->set_base_font(base);
		}
		// 0.8 is the editor's strength for fonts that need a clear difference.
		bold.font->set_variation_embolden(bold.font->get_variation_embolden() + 0.8f);
	}
	return bold.font;
}

void AstraUIRootState::set_material(int64_t p_panel_id, uint64_t p_material_rid_id) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel || panel->material_rid_id == p_material_rid_id) {
		return;
	}
	panel->material_rid_id = p_material_rid_id;
	panel->dirty_paint = true;
	paint_dirty = true;
}

void AstraUIRootState::set_scroll(int64_t p_panel_id, float p_scroll_x, float p_scroll_y) {
	AstraUIPanel *panel = get_panel(p_panel_id);
	if (!panel) {
		return;
	}
	float max_sx = std::max(0.0f, panel->content_width - panel->width);
	float max_sy = std::max(0.0f, panel->content_height - panel->height);
	panel->scroll_x = std::clamp(p_scroll_x, 0.0f, max_sx);
	panel->scroll_y = std::clamp(p_scroll_y, 0.0f, max_sy);
	layout_dirty = true;
	paint_dirty = true;
}

static YGFlexDirection to_yg_flex_direction(int p_dir) {
	switch (p_dir) {
		case ASTRA_UI_FLEX_ROW:
			return YGFlexDirectionRow;
		case ASTRA_UI_FLEX_COLUMN_REVERSE:
			return YGFlexDirectionColumnReverse;
		case ASTRA_UI_FLEX_ROW_REVERSE:
			return YGFlexDirectionRowReverse;
		case ASTRA_UI_FLEX_COLUMN:
		default:
			return YGFlexDirectionColumn;
	}
}

void AstraUIRootState::sync_yoga_style(AstraUIPanel *p_panel) {
	YGNodeRef n = p_panel->yg_node;
	const AstraUIStyle &s = p_panel->style;

	YGNodeStyleSetDisplay(n, s.display == ASTRA_UI_DISPLAY_NONE ? YGDisplayNone : YGDisplayFlex);
	YGNodeStyleSetPositionType(n, s.position_type == ASTRA_UI_POSITION_ABSOLUTE ? YGPositionTypeAbsolute : YGPositionTypeRelative);
	YGNodeStyleSetFlexDirection(n, to_yg_flex_direction(s.flex_direction));
	YGNodeStyleSetFlexWrap(n, static_cast<YGWrap>(s.flex_wrap));
	YGNodeStyleSetJustifyContent(n, static_cast<YGJustify>(s.justify_content));
	YGNodeStyleSetAlignItems(n, static_cast<YGAlign>(s.align_items));
	YGNodeStyleSetAlignSelf(n, static_cast<YGAlign>(s.align_self));
	YGNodeStyleSetAlignContent(n, static_cast<YGAlign>(s.align_content));

	YGNodeStyleSetFlexGrow(n, s.flex_grow);
	// Prevent children of scrollable containers from being crushed below their intrinsic size
	AstraUIPanel *parent_panel = p_panel->parent_id != 0 ? get_panel(p_panel->parent_id) : nullptr;
	float eff_shrink = (parent_panel && parent_panel->style.overflow == ASTRA_UI_OVERFLOW_SCROLL) ? 0.0f : s.flex_shrink;
	YGNodeStyleSetFlexShrink(n, eff_shrink);
	apply_dim(n, YGNodeStyleSetFlexBasis, YGNodeStyleSetFlexBasisPercent, YGNodeStyleSetFlexBasisAuto, s.flex_basis, viewport_width, viewport_height);

	apply_dim(n, YGNodeStyleSetWidth, YGNodeStyleSetWidthPercent, YGNodeStyleSetWidthAuto, s.width, viewport_width, viewport_height);
	apply_dim(n, YGNodeStyleSetHeight, YGNodeStyleSetHeightPercent, YGNodeStyleSetHeightAuto, s.height, viewport_width, viewport_height);
	apply_dim(n, YGNodeStyleSetMinWidth, YGNodeStyleSetMinWidthPercent, nullptr, s.min_width, viewport_width, viewport_height);
	apply_dim(n, YGNodeStyleSetMinHeight, YGNodeStyleSetMinHeightPercent, nullptr, s.min_height, viewport_width, viewport_height);
	apply_dim(n, YGNodeStyleSetMaxWidth, YGNodeStyleSetMaxWidthPercent, nullptr, s.max_width, viewport_width, viewport_height);
	apply_dim(n, YGNodeStyleSetMaxHeight, YGNodeStyleSetMaxHeightPercent, nullptr, s.max_height, viewport_width, viewport_height);

	apply_edge_dim(n, YGEdgeLeft, YGNodeStyleSetPosition, YGNodeStyleSetPositionPercent, nullptr, s.left, viewport_width, viewport_height);
	apply_edge_dim(n, YGEdgeTop, YGNodeStyleSetPosition, YGNodeStyleSetPositionPercent, nullptr, s.top, viewport_width, viewport_height);
	apply_edge_dim(n, YGEdgeRight, YGNodeStyleSetPosition, YGNodeStyleSetPositionPercent, nullptr, s.right, viewport_width, viewport_height);
	apply_edge_dim(n, YGEdgeBottom, YGNodeStyleSetPosition, YGNodeStyleSetPositionPercent, nullptr, s.bottom, viewport_width, viewport_height);

	for (int i = 0; i < 4; ++i) {
		YGEdge e = edge_from_index(i);
		apply_edge_dim(n, e, YGNodeStyleSetMargin, YGNodeStyleSetMarginPercent, YGNodeStyleSetMarginAuto, s.margin[i], viewport_width, viewport_height);
		apply_edge_dim(n, e, YGNodeStyleSetPadding, YGNodeStyleSetPaddingPercent, nullptr, s.padding[i], viewport_width, viewport_height);
		YGNodeStyleSetBorder(n, e, s.border_width[i]);
	}

	YGNodeStyleSetGap(n, YGGutterRow, s.gap_row);
	YGNodeStyleSetGap(n, YGGutterColumn, s.gap_column);
	YGNodeStyleSetAspectRatio(n, s.aspect_ratio > 0.0f ? s.aspect_ratio : YGUndefined);
	YGNodeStyleSetOverflow(n, static_cast<YGOverflow>(s.overflow));
}

void AstraUIRootState::step_layout() {
	if (!layout_dirty) {
		return;
	}
	AstraUIPanel *root = get_panel(root_panel_id);
	if (!root) {
		return;
	}
	YGNodeCalculateLayout(root->yg_node, viewport_width, viewport_height, YGDirectionLTR);
	compute_abs_rects(root, 0.0f, 0.0f, 0.0f, 0.0f);
	layout_dirty = false;
}

void AstraUIRootState::compute_abs_rects(AstraUIPanel *p_panel, float p_parent_x, float p_parent_y, float p_scroll_ox, float p_scroll_oy) {
	p_panel->abs_x = p_parent_x + YGNodeLayoutGetLeft(p_panel->yg_node) - p_scroll_ox;
	p_panel->abs_y = p_parent_y + YGNodeLayoutGetTop(p_panel->yg_node) - p_scroll_oy;
	p_panel->width = YGNodeLayoutGetWidth(p_panel->yg_node);
	p_panel->height = YGNodeLayoutGetHeight(p_panel->yg_node);

	float max_right = p_panel->width;
	float max_bottom = p_panel->height;

	float child_sx = (p_panel->style.overflow == ASTRA_UI_OVERFLOW_SCROLL) ? p_panel->scroll_x : 0.0f;
	float child_sy = (p_panel->style.overflow == ASTRA_UI_OVERFLOW_SCROLL) ? p_panel->scroll_y : 0.0f;

	if (p_panel->grid.is_grid && !p_panel->grid.columns.is_empty()) {
		float pad_l = (p_panel->style.padding[0].unit == ASTRA_UI_UNIT_PX) ? p_panel->style.padding[0].value : 0.0f;
		float pad_t = (p_panel->style.padding[1].unit == ASTRA_UI_UNIT_PX) ? p_panel->style.padding[1].value : 0.0f;
		float pad_r = (p_panel->style.padding[2].unit == ASTRA_UI_UNIT_PX) ? p_panel->style.padding[2].value : 0.0f;
		int cols = p_panel->grid.columns.size();
		float gx = p_panel->grid.gap_x;
		float gy = p_panel->grid.gap_y;
		float avail_w = std::max(0.0f, p_panel->width - pad_l - pad_r - gx * static_cast<float>(MAX(0, cols - 1)));

		Vector<float> col_widths;
		col_widths.resize(cols);
		float used_w = 0.0f;
		float total_fr = 0.0f;
		Vector<float> fr_vals;
		fr_vals.resize(cols);
		for (int c = 0; c < cols; ++c) {
			String tr = p_panel->grid.columns[c].strip_edges().to_lower();
			fr_vals.write[c] = 0.0f;
			if (tr.ends_with("fr")) {
				fr_vals.write[c] = MAX(0.01f, static_cast<float>(tr.substr(0, tr.length() - 2).to_float()));
				total_fr += fr_vals[c];
				col_widths.write[c] = 0.0f;
			} else if (tr.ends_with("%")) {
				col_widths.write[c] = avail_w * (static_cast<float>(tr.substr(0, tr.length() - 1).to_float()) / 100.0f);
				used_w += col_widths[c];
			} else if (tr.ends_with("px")) {
				col_widths.write[c] = static_cast<float>(tr.substr(0, tr.length() - 2).to_float());
				used_w += col_widths[c];
			} else {
				fr_vals.write[c] = 1.0f;
				total_fr += 1.0f;
				col_widths.write[c] = 0.0f;
			}
		}
		float rem_w = std::max(0.0f, avail_w - used_w);
		if (total_fr > 0.0f) {
			for (int c = 0; c < cols; ++c) {
				if (fr_vals[c] > 0.0f) {
					col_widths.write[c] = rem_w * (fr_vals[c] / total_fr);
				}
			}
		}

		Vector<AstraUIPanel *> vis_children;
		for (int64_t child_id : p_panel->children) {
			AstraUIPanel *child = get_panel(child_id);
			if (child && child->style.display != ASTRA_UI_DISPLAY_NONE) {
				vis_children.push_back(child);
			}
		}

		int rows = (vis_children.size() + cols - 1) / cols;
		Vector<float> row_heights;
		row_heights.resize(rows);
		for (int r = 0; r < rows; ++r) {
			float rh = 0.0f;
			if (r < p_panel->grid.rows.size()) {
				String rt = p_panel->grid.rows[r].strip_edges().to_lower();
				if (rt.ends_with("px")) {
					rh = static_cast<float>(rt.substr(0, rt.length() - 2).to_float());
				}
			}
			for (int c = 0; c < cols; ++c) {
				int idx = r * cols + c;
				if (idx >= vis_children.size()) break;
				AstraUIPanel *ch = vis_children[idx];
				YGNodeCalculateLayout(ch->yg_node, col_widths[c], YGUndefined, YGDirectionLTR);
				rh = std::max(rh, YGNodeLayoutGetHeight(ch->yg_node));
			}
			row_heights.write[r] = rh;
		}

		float cur_y = pad_t;
		for (int r = 0; r < rows; ++r) {
			float cur_x = pad_l;
			for (int c = 0; c < cols; ++c) {
				int idx = r * cols + c;
				if (idx >= vis_children.size()) break;
				AstraUIPanel *ch = vis_children[idx];
				YGNodeCalculateLayout(ch->yg_node, col_widths[c], row_heights[r], YGDirectionLTR);
				compute_abs_rects(ch, p_panel->abs_x + cur_x - YGNodeLayoutGetLeft(ch->yg_node), p_panel->abs_y + cur_y - YGNodeLayoutGetTop(ch->yg_node), child_sx, child_sy);
				ch->width = col_widths[c];
				ch->height = std::max(ch->height, row_heights[r]);
				max_right = std::max(max_right, cur_x + ch->width);
				max_bottom = std::max(max_bottom, cur_y + ch->height);
				cur_x += col_widths[c] + gx;
			}
			cur_y += row_heights[r] + gy;
		}
	} else {
		for (int64_t child_id : p_panel->children) {
			AstraUIPanel *child = get_panel(child_id);
			if (!child || child->style.display == ASTRA_UI_DISPLAY_NONE) {
				continue;
			}
			compute_abs_rects(child, p_panel->abs_x, p_panel->abs_y, child_sx, child_sy);
			float cr = YGNodeLayoutGetLeft(child->yg_node) + child->width;
			float cb = YGNodeLayoutGetTop(child->yg_node) + child->height;
			max_right = std::max(max_right, cr);
			max_bottom = std::max(max_bottom, cb);
		}
	}

	p_panel->content_width = max_right;
	p_panel->content_height = max_bottom;
	if (p_panel->style.overflow == ASTRA_UI_OVERFLOW_SCROLL) {
		p_panel->scroll_x = std::clamp(p_panel->scroll_x, 0.0f, std::max(0.0f, p_panel->content_width - p_panel->width));
		p_panel->scroll_y = std::clamp(p_panel->scroll_y, 0.0f, std::max(0.0f, p_panel->content_height - p_panel->height));
		p_panel->dirty_paint = true;
	}
}

int64_t AstraUIRootState::hit_test(float p_x, float p_y) const {
	const AstraUIPanel *root = get_panel(root_panel_id);
	if (!root) {
		return 0;
	}
	return hit_test_recursive(root, p_x, p_y, 0.0f, 0.0f, viewport_width, viewport_height);
}

int64_t AstraUIRootState::hit_test_recursive(const AstraUIPanel *p_panel, float p_x, float p_y, float p_clip_x, float p_clip_y, float p_clip_w, float p_clip_h) const {
	if (!p_panel || p_panel->style.display == ASTRA_UI_DISPLAY_NONE || p_panel->is_scaled_away()) {
		return 0;
	}

	bool clips = (p_panel->style.overflow != ASTRA_UI_OVERFLOW_VISIBLE);
	float nx = p_clip_x;
	float ny = p_clip_y;
	float nw = p_clip_w;
	float nh = p_clip_h;
	if (clips) {
		float rx = std::max(p_clip_x, p_panel->abs_x);
		float ry = std::max(p_clip_y, p_panel->abs_y);
		float rr = std::min(p_clip_x + p_clip_w, p_panel->abs_x + p_panel->width);
		float rb = std::min(p_clip_y + p_clip_h, p_panel->abs_y + p_panel->height);
		nx = rx;
		ny = ry;
		nw = std::max(0.0f, rr - rx);
		nh = std::max(0.0f, rb - ry);
		if (p_x < nx || p_x >= nx + nw || p_y < ny || p_y >= ny + nh) {
			return 0;
		}
	}

	// Sort children by z_index descending (reverse paint order)
	Vector<const AstraUIPanel *> ordered;
	ordered.resize(p_panel->children.size());
	int count = 0;
	for (int64_t cid : p_panel->children) {
		const AstraUIPanel *c = get_panel(cid);
		if (c) {
			ordered.write[count++] = c;
		}
	}
	ordered.resize(count);
	std::stable_sort(ordered.ptrw(), ordered.ptrw() + count, [](const AstraUIPanel *a, const AstraUIPanel *b) {
		return a->style.z_index < b->style.z_index;
	});
	for (int i = count - 1; i >= 0; --i) {
		int64_t hit = hit_test_recursive(ordered[i], p_x, p_y, nx, ny, nw, nh);
		if (hit != 0) {
			return hit;
		}
	}

	if (p_panel->style.pointer_events == ASTRA_UI_POINTER_NONE) {
		return 0;
	}
	if (p_x >= p_panel->abs_x && p_x < p_panel->abs_x + p_panel->width &&
			p_y >= p_panel->abs_y && p_y < p_panel->abs_y + p_panel->height) {
		return p_panel->id;
	}
	return 0;
}

void AstraUIRootState::push_event(int32_t p_type, int64_t p_target_id, float p_x, float p_y, int32_t p_button, int32_t p_keycode, uint32_t p_unicode, int32_t p_modifiers, float p_dx, float p_dy) {
	AstraUIEvent ev{};
	ev.type = p_type;
	ev.target_panel_id = p_target_id;
	ev.x = p_x;
	ev.y = p_y;
	ev.button = p_button;
	ev.keycode = p_keycode;
	ev.unicode = p_unicode;
	ev.modifiers = p_modifiers;
	ev.delta_x = p_dx;
	ev.delta_y = p_dy;
	event_queue.push_back(ev);
}

void AstraUIRootState::mark_subtree_style_dirty(AstraUIPanel *p_panel) {
	p_panel->dirty_style = true;
	for (int64_t child_id : p_panel->children) {
		if (AstraUIPanel *child = get_panel(child_id)) {
			mark_subtree_style_dirty(child);
		}
	}
}

bool AstraUIRootState::state_affects_descendants(const AstraUIPanel *p_panel, uint32_t p_flags) const {
	return p_flags != 0 && stylesheet.state_affects_descendants({ p_panel->tag, p_panel->id_attr, p_panel->classes, 0 }, p_flags);
}

void AstraUIRootState::set_panel_state(AstraUIPanel *p_panel, uint32_t p_flag, bool p_enabled) {
	const uint32_t flags = p_enabled ? (p_panel->state_flags | p_flag) : (p_panel->state_flags & ~p_flag);
	if (flags == p_panel->state_flags) {
		return;
	}
	p_panel->state_flags = flags;
	if (state_affects_descendants(p_panel, p_flag)) {
		mark_subtree_style_dirty(p_panel);
	} else {
		p_panel->dirty_style = true;
	}
}

void AstraUIRootState::set_state_chain(Vector<int64_t> &r_chain, int64_t p_panel_id, uint32_t p_flag) {
	Vector<int64_t> next;
	for (const AstraUIPanel *p = get_panel(p_panel_id); p; p = get_panel(p->parent_id)) {
		next.push_back(p->id);
	}
	for (int64_t id : r_chain) {
		AstraUIPanel *p = next.has(id) ? nullptr : get_panel(id);
		if (p) {
			set_panel_state(p, p_flag, false);
		}
	}
	for (int64_t id : next) {
		set_panel_state(get_panel(id), p_flag, true);
	}
	r_chain = next;
}

void AstraUIRootState::set_hovered_panel(int64_t p_new_id, float p_x, float p_y, int32_t p_modifiers) {
	// Not only when the innermost panel changes: destroying or moving it changes which ancestors are hovered.
	set_state_chain(hovered_chain, p_new_id, ASTRA_UI_STATE_HOVERED);
	if (hovered_panel_id == p_new_id) {
		return;
	}
	if (hovered_panel_id != 0) {
		push_event(ASTRA_UI_EVENT_POINTER_LEAVE, hovered_panel_id, p_x, p_y, 0, 0, 0, p_modifiers);
	}
	hovered_panel_id = p_new_id;
	if (hovered_panel_id != 0) {
		push_event(ASTRA_UI_EVENT_POINTER_ENTER, hovered_panel_id, p_x, p_y, 0, 0, 0, p_modifiers);
	}
}

void AstraUIRootState::set_focused_panel(int64_t p_new_id) {
	if (focused_panel_id == p_new_id) {
		return;
	}
	if (focused_panel_id != 0) {
		if (AstraUIPanel *old_p = get_panel(focused_panel_id)) {
			set_panel_state(old_p, ASTRA_UI_STATE_FOCUSED, false);
		}
		push_event(ASTRA_UI_EVENT_BLUR, focused_panel_id);
	}
	focused_panel_id = p_new_id;
	if (focused_panel_id != 0) {
		if (AstraUIPanel *new_p = get_panel(focused_panel_id)) {
			set_panel_state(new_p, ASTRA_UI_STATE_FOCUSED, true);
			if (tts_on_focus) {
				if (DisplayServer *ds = DisplayServer::get_singleton()) {
					String spoken = !new_p->aria_label.is_empty() ? new_p->aria_label : new_p->text;
					if (!spoken.is_empty()) {
						if (!new_p->role.is_empty()) {
							spoken = new_p->role + ", " + spoken;
						}
						PackedStringArray voices = ds->tts_get_voices_for_language("en");
						if (!voices.is_empty()) {
							ds->tts_speak(spoken, voices[0], 60, 1.0f, 1.0f, 0, true);
						}
					}
				}
			}
		}
		push_event(ASTRA_UI_EVENT_FOCUS, focused_panel_id);
	}
}

void AstraUIRootState::feed_mouse_move(float p_x, float p_y, int32_t p_modifiers) {
	if (has_pointer) {
		pointer_vx = std::clamp(pointer_vx * 0.4f + (p_x - pointer_x) * 0.6f, -60.0f, 60.0f);
		pointer_vy = std::clamp(pointer_vy * 0.4f + (p_y - pointer_y) * 0.6f, -60.0f, 60.0f);
	}
	pointer_x = p_x;
	pointer_y = p_y;
	has_pointer = true;
	step_layout();
	if (dragging_scroll_panel_id != 0) {
		if (AstraUIPanel *sp = get_panel(dragging_scroll_panel_id)) {
			float track_h = std::max(1.0f, sp->height);
			float delta_ratio = (p_y - drag_scroll_start_y) / track_h;
			set_scroll(sp->id, sp->scroll_x, drag_scroll_start_offset_y + delta_ratio * sp->content_height);
			sp->scroll_vel_y = 0.0f;
			return;
		}
		dragging_scroll_panel_id = 0;
	}
	if (pointer_pressed && touch_scroll_panel_id != 0) {
		if (AstraUIPanel *sp = get_panel(touch_scroll_panel_id)) {
			if (!touch_scroll_moved) {
				float dx = p_x - touch_scroll_start_x;
				float dy = p_y - touch_scroll_start_y;
				if (std::abs(dy) > 14.0f && std::abs(dy) > std::abs(dx) * 1.15f) {
					touch_scroll_moved = true;
					touch_scroll_last_y = touch_scroll_start_y;
				}
			}
			if (touch_scroll_moved) {
				float delta_y = p_y - touch_scroll_last_y;
				touch_scroll_last_y = p_y;
				float old_sy = sp->scroll_y;
				set_scroll(sp->id, sp->scroll_x, sp->scroll_y - delta_y);
				if (sp->scroll_y != old_sy) {
					push_event(ASTRA_UI_EVENT_SCROLL, sp->id, p_x, p_y, 0, 0, 0, p_modifiers, sp->scroll_x, sp->scroll_y);
				}
				return;
			}
		} else {
			touch_scroll_panel_id = 0;
			touch_scroll_moved = false;
		}
	}
	int64_t hit = hit_test(p_x, p_y);
	set_hovered_panel(hit, p_x, p_y, p_modifiers);
}

void AstraUIRootState::feed_mouse_button(float p_x, float p_y, int32_t p_button, bool p_pressed, int32_t p_modifiers) {
	pointer_x = p_x;
	pointer_y = p_y;
	has_pointer = true;
	if (p_button == 1) {
		pointer_pressed = p_pressed;
		if (p_pressed) {
			click_pulse = 1.0f;
		}
	}
	step_layout();
	bool was_touch_scroll = touch_scroll_moved;
	if (!p_pressed && dragging_scroll_panel_id != 0) {
		dragging_scroll_panel_id = 0;
	}
	if (p_pressed) {
		touch_scroll_panel_id = 0;
		touch_scroll_moved = false;
	} else {
		touch_scroll_panel_id = 0;
		touch_scroll_moved = false;
	}
	int64_t hit = hit_test(p_x, p_y);
	set_hovered_panel(hit, p_x, p_y, p_modifiers);

	if (p_pressed) {
		// Check if clicking the right-edge vertical scrollbar thumb of a scrollable ancestor
		int64_t cur = hit;
		while (cur != 0) {
			AstraUIPanel *sp = get_panel(cur);
			if (!sp) break;
			if (sp->style.overflow == ASTRA_UI_OVERFLOW_SCROLL && sp->content_height > sp->height + 1.0f && p_button == 1) {
				if (p_x >= sp->abs_x + sp->width - 12.0f && p_x <= sp->abs_x + sp->width) {
					dragging_scroll_panel_id = sp->id;
					drag_scroll_start_y = p_y;
					drag_scroll_start_offset_y = sp->scroll_y;
					return;
				}
			}
			cur = sp->parent_id;
		}
		if (p_button == 1) {
			int64_t cur_scroll = hit;
			while (cur_scroll != 0) {
				AstraUIPanel *sp = get_panel(cur_scroll);
				if (!sp) break;
				if (sp->style.overflow == ASTRA_UI_OVERFLOW_SCROLL && sp->content_height > sp->height + 1.0f) {
					touch_scroll_panel_id = sp->id;
					touch_scroll_start_x = p_x;
					touch_scroll_start_y = p_y;
					touch_scroll_last_y = p_y;
					break;
				}
				cur_scroll = sp->parent_id;
			}
		}
		active_panel_id = hit;
		set_state_chain(active_chain, hit, ASTRA_UI_STATE_ACTIVE);
		if (AstraUIPanel *p = get_panel(hit)) {
			if (p->style.focusable) {
				set_focused_panel(hit);
			}
		}
		if (hit != 0) {
			push_event(ASTRA_UI_EVENT_POINTER_DOWN, hit, p_x, p_y, p_button, 0, 0, p_modifiers);
		}
	} else {
		int64_t prev_active = active_panel_id;
		active_panel_id = 0;
		set_state_chain(active_chain, 0, ASTRA_UI_STATE_ACTIVE);
		if (hit != 0) {
			push_event(ASTRA_UI_EVENT_POINTER_UP, hit, p_x, p_y, p_button, 0, 0, p_modifiers);
			if (hit == prev_active && p_button == 1 && !was_touch_scroll) {
				push_event(ASTRA_UI_EVENT_CLICK, hit, p_x, p_y, p_button, 0, 0, p_modifiers);
			}
		}
	}
}

void AstraUIRootState::feed_mouse_wheel(float p_x, float p_y, float p_dx, float p_dy, int32_t p_modifiers) {
	step_layout();
	int64_t cur = hit_test(p_x, p_y);
	while (cur != 0) {
		AstraUIPanel *p = get_panel(cur);
		if (!p) {
			break;
		}
		if (p->style.overflow == ASTRA_UI_OVERFLOW_SCROLL) {
			float old_sx = p->scroll_x;
			float old_sy = p->scroll_y;
			set_scroll(cur, old_sx - p_dx * 24.0f, old_sy - p_dy * 24.0f);
			p->scroll_vel_x -= p_dx * 160.0f;
			p->scroll_vel_y -= p_dy * 160.0f;
			if (p->scroll_x != old_sx || p->scroll_y != old_sy) {
				push_event(ASTRA_UI_EVENT_SCROLL, cur, p_x, p_y, 0, 0, 0, p_modifiers, p->scroll_x, p->scroll_y);
				break;
			}
		}
		cur = p->parent_id;
	}
}

void AstraUIRootState::collect_focusable_panels(const AstraUIPanel *p_panel, Vector<const AstraUIPanel *> &r_out) const {
	if (!p_panel || p_panel->style.display == ASTRA_UI_DISPLAY_NONE) {
		return;
	}
	if (p_panel->style.focusable) {
		r_out.push_back(p_panel);
	}
	for (int64_t cid : p_panel->children) {
		collect_focusable_panels(get_panel(cid), r_out);
	}
}

void AstraUIRootState::move_focus_linear(int p_step) {
	step_layout();
	Vector<const AstraUIPanel *> list;
	collect_focusable_panels(get_panel(root_panel_id), list);
	if (list.is_empty()) {
		return;
	}
	int cur_idx = -1;
	for (int i = 0; i < list.size(); ++i) {
		if (list[i]->id == focused_panel_id) {
			cur_idx = i;
			break;
		}
	}
	int next_idx = (cur_idx < 0)
			? (p_step >= 0 ? 0 : list.size() - 1)
			: ((cur_idx + p_step + list.size()) % list.size());
	set_focused_panel(list[next_idx]->id);
}

void AstraUIRootState::move_focus_directional(float p_dir_x, float p_dir_y) {
	step_layout();
	Vector<const AstraUIPanel *> list;
	collect_focusable_panels(get_panel(root_panel_id), list);
	if (list.is_empty()) {
		return;
	}
	const AstraUIPanel *cur = get_panel(focused_panel_id);
	if (!cur) {
		set_focused_panel(list[0]->id);
		return;
	}
	float cx = cur->abs_x + cur->width * 0.5f;
	float cy = cur->abs_y + cur->height * 0.5f;
	int64_t best_id = 0;
	float best_score = 1e30f;

	for (const AstraUIPanel *cand : list) {
		if (cand->id == cur->id) {
			continue;
		}
		float tx = cand->abs_x + cand->width * 0.5f;
		float ty = cand->abs_y + cand->height * 0.5f;
		float dx = tx - cx;
		float dy = ty - cy;
		float dot = dx * p_dir_x + dy * p_dir_y;
		if (dot <= 1.0f) {
			continue;
		}
		float perp = std::abs(dx * (-p_dir_y) + dy * p_dir_x);
		float score = dot + perp * 2.5f;
		if (score < best_score) {
			best_score = score;
			best_id = cand->id;
		}
	}
	if (best_id != 0) {
		set_focused_panel(best_id);
	}
}

void AstraUIRootState::feed_key(int32_t p_keycode, uint32_t p_unicode, bool p_pressed, int32_t p_modifiers) {
	AstraUIPanel *focused = focused_panel_id != 0 ? get_panel(focused_panel_id) : nullptr;
	bool is_text = focused && (focused->tag == "input" || focused->tag == "textarea");
	bool is_multiline = focused && focused->tag == "textarea";
	if (p_pressed) {
		// Godot Key::TAB = 4194306, ASCII '\t' = 9
		if (p_keycode == 4194306 || p_keycode == 9) {
			move_focus_linear((p_modifiers & 1) ? -1 : 1);
			return;
		}
		// Godot Key::LEFT=4194319, UP=4194320, RIGHT=4194321, DOWN=4194322
		if (!is_text && p_keycode == 4194319) {
			move_focus_directional(-1.0f, 0.0f);
			return;
		}
		if (!is_multiline && p_keycode == 4194320) {
			move_focus_directional(0.0f, -1.0f);
			return;
		}
		if (!is_text && p_keycode == 4194321) {
			move_focus_directional(1.0f, 0.0f);
			return;
		}
		if (!is_multiline && p_keycode == 4194322) {
			move_focus_directional(0.0f, 1.0f);
			return;
		}
		// Enter (4194309) activates focused panel (unless multiline textarea)
		if (!is_multiline && p_keycode == 4194309 && focused_panel_id != 0) {
			push_event(ASTRA_UI_EVENT_CLICK, focused_panel_id, 0.0f, 0.0f, 1, p_keycode, p_unicode, p_modifiers);
		}
	}
	if (focused_panel_id == 0) {
		return;
	}
	push_event(p_pressed ? ASTRA_UI_EVENT_KEY_DOWN : ASTRA_UI_EVENT_KEY_UP, focused_panel_id, 0.0f, 0.0f, 0, p_keycode, p_unicode, p_modifiers);
}

void AstraUIRootState::set_cursor_prompt(int64_t p_panel_id, const String &p_prompt) {
	if (AstraUIPanel *p = get_panel(p_panel_id)) {
		p->cursor_prompt = p_prompt;
	}
}

String AstraUIRootState::resolve_panel_cursor(const AstraUIPanel *p_panel) const {
	const AstraUIPanel *cur = p_panel;
	while (cur) {
		if (!cur->css_cursor.is_empty() && cur->css_cursor != "auto") {
			return cur->css_cursor;
		}
		if (cur->tag == "button" || cur->tag == "checkbox" || cur->tag == "select" || cur->tag == "a") {
			return "pointer";
		}
		if (cur->tag == "input" || cur->tag == "textarea") {
			return "text";
		}
		if (cur->tag == "slider") {
			return (cur->state_flags & ASTRA_UI_STATE_ACTIVE) ? "grabbing" : "grab";
		}
		cur = cur->parent_id != 0 ? get_panel(cur->parent_id) : nullptr;
	}
	return "default";
}

String AstraUIRootState::resolve_panel_prompt(const AstraUIPanel *p_panel) const {
	const AstraUIPanel *cur = p_panel;
	while (cur) {
		if (!cur->cursor_prompt.is_empty()) {
			return cur->cursor_prompt;
		}
		if (cur->tag == "button" || cur->tag == "a") {
			return "Click";
		}
		if (cur->tag == "checkbox") {
			return "Toggle";
		}
		if (cur->tag == "select") {
			return "Select";
		}
		if (cur->tag == "input" || cur->tag == "textarea") {
			return "Edit";
		}
		if (cur->tag == "slider") {
			return "Drag";
		}
		cur = cur->parent_id != 0 ? get_panel(cur->parent_id) : nullptr;
	}
	return String();
}

String AstraUIRootState::get_hovered_cursor() const {
	if (hovered_panel_id == 0) {
		return "default";
	}
	return resolve_panel_cursor(get_panel(hovered_panel_id));
}

String AstraUIRootState::get_hovered_prompt() const {
	if (hovered_panel_id == 0) {
		return String();
	}
	return resolve_panel_prompt(get_panel(hovered_panel_id));
}

void AstraUIRootState::set_water_cursor_enabled(bool p_enabled) {
	water_cursor_enabled = p_enabled;
	if (!p_enabled && RenderingServer::get_singleton()) {
		if (cursor_ci_rid != 0) {
			RenderingServer::get_singleton()->canvas_item_clear(RID::from_uint64(cursor_ci_rid));
		}
		if (cursor_prompt_ci_rid != 0) {
			RenderingServer::get_singleton()->canvas_item_clear(RID::from_uint64(cursor_prompt_ci_rid));
		}
	}
}

void AstraUIRootState::set_water_cursor_quality(int32_t p_quality) {
	water_cursor_quality = std::clamp(p_quality, 0, 3);
}
