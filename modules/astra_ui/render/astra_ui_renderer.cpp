#include "astra_ui_renderer.h"

#include "core/config/project_settings.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"
#include "servers/text/text_server.h"

#include <algorithm>
#include <cmath>

namespace {

inline Color to_godot_color(const AstraUIColor &c, float p_opacity) {
	return Color(c.r, c.g, c.b, c.a * p_opacity);
}

// A panel's text, drawn once per shadow and then in its own color.
struct TextDraw {
	const Ref<Font> &font;
	RID ci;
	Vector2 pos;
	const String &text;
	HorizontalAlignment align;
	float width;
	int font_size;
	bool single_line;

	// With an outline size, the glyphs grow outwards by a quarter of it in pixels.
	void draw(const Vector2 &p_offset, const Color &p_color, int p_outline_size = 0) const {
		const Vector2 at = pos + p_offset;
		if (p_outline_size > 0) {
			if (single_line) {
				font->draw_string_outline(ci, at, text, align, width, font_size, p_outline_size, p_color);
			} else {
				font->draw_multiline_string_outline(ci, at, text, align, width, font_size, -1, p_outline_size, p_color);
			}
		} else if (single_line) {
			font->draw_string(ci, at, text, align, width, font_size, p_color);
		} else {
			font->draw_multiline_string(ci, at, text, align, width, font_size, -1, p_color);
		}
	}
};

void draw_text_shadow(const TextDraw &p_text, const Vector2 &p_offset, float p_blur, const Color &p_color) {
	if (p_color.a <= 0.001f) {
		return;
	}
	if (p_blur < 0.5f) {
		p_text.draw(p_offset, p_color);
		return;
	}
	// Bitmap fonts have no outlines; they get copies in a ring instead.
	const TypedArray<RID> rids = p_text.font->get_rids();
	const bool has_outline = !rids.is_empty() && TS->font_get_fixed_size(rids[0]) == 0;

	// Stacked outlines from the widest to the glyph itself. Each adds what is missing to the opacity that a
	// gaussian blur has about that far from the glyph's edge.
	static constexpr int LAYERS = 5;
	static constexpr float RADIUS[LAYERS] = { 1.0f, 0.75f, 0.5f, 0.25f, 0.0f };
	static constexpr float COVERAGE[LAYERS] = { 0.05f, 0.13f, 0.26f, 0.42f, 0.6f };
	float covered = 0.0f;
	for (int i = 0; i < LAYERS; ++i) {
		const float target = COVERAGE[i] * p_color.a;
		Color color = p_color;
		color.a = (target - covered) / (1.0f - covered);
		covered = target;
		const float radius = RADIUS[i] * p_blur;
		if (radius == 0.0f) {
			p_text.draw(p_offset, color);
		} else if (has_outline) {
			p_text.draw(p_offset, color, std::max(1, static_cast<int>(std::lround(radius * 4.0f))));
		} else {
			static constexpr int COPIES = 8;
			color.a *= 0.25f; // About this many copies overlap.
			for (int k = 0; k < COPIES; ++k) {
				p_text.draw(p_offset + Vector2(radius, 0.0f).rotated(k * Math::TAU / COPIES), color);
			}
		}
	}
}

RID get_or_create_ci(uint64_t &r_rid) {
	if (r_rid == 0) {
		r_rid = RenderingServer::get_singleton()->canvas_item_create().get_id();
	}
	return RID::from_uint64(r_rid);
}

// Returns an item for text drawn in full opacity. The group it is in puts p_opacity on the result once, so that
// overlapping shadows and text don't show through each other.
RID begin_text_group(AstraUIPanel *p_panel, RID p_parent_ci, float p_opacity) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const RID group = get_or_create_ci(p_panel->text_group_ci_rid);
	const RID text = get_or_create_ci(p_panel->text_ci_rid);
	// Below the child panels, whose indices start at 0.
	rs->canvas_item_set_parent(group, p_parent_ci);
	rs->canvas_item_set_draw_index(group, -1);
	rs->canvas_item_set_canvas_group_mode(group, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 2.0f, true, 2.0f, false);
	rs->canvas_item_set_self_modulate(group, Color(1.0f, 1.0f, 1.0f, p_opacity));
	rs->canvas_item_set_visible(group, true);
	rs->canvas_item_set_parent(text, group);
	rs->canvas_item_clear(text);
	p_panel->text_group_visible = true;
	return text;
}

// What drawing has come across so far, in drawing order.
struct DrawState {
	// A text group is drawn, and nothing after it has copied the screen yet.
	bool after_text_group = false;
	bool shows_text_groups = false;
};

// Gives an item that reads the screen its own copy of it. The renderer copies the screen once per canvas, for the first
// reader, but text groups are composed in the same buffer, so the next reader after one needs a new copy. The copy has no
// mipmaps, which makes the renderer generate them for the reader if it needs them.
void update_screen_copy(uint64_t &r_copy_rid, bool &r_copies, RID p_reader, bool p_needed) {
	if (r_copies == p_needed) {
		return;
	}
	r_copies = p_needed;
	RenderingServer *rs = RenderingServer::get_singleton();
	const RID copy = get_or_create_ci(r_copy_rid);
	rs->canvas_item_set_parent(copy, p_reader);
	rs->canvas_item_set_draw_behind_parent(copy, true);
	rs->canvas_item_set_draw_index(copy, -3); // Before the glass, which is also behind its panel.
	rs->canvas_item_set_copy_to_backbuffer(copy, p_needed, Rect2());
}

void draw_panel_recursive(AstraUIRootState *p_root, AstraUIPanel *p_panel, RID p_parent_ci, int32_t p_draw_index, float p_parent_opacity, DrawState &r_state, bool p_inside_content_group = false, bool p_clipped = false) {
	if (!p_panel) {
		return;
	}

	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}

	RID draw_ci = p_panel->own_ci_rid != 0 ? RID::from_uint64(p_panel->own_ci_rid) : RID();
	if (!draw_ci.is_valid()) {
		draw_ci = rs->canvas_item_create();
		p_panel->own_ci_rid = draw_ci.get_id();
		p_panel->dirty_paint = true;
	}
	rs->canvas_item_set_parent(draw_ci, p_parent_ci);
	rs->canvas_item_set_draw_index(draw_ci, p_draw_index);

	if (p_panel->style.display == ASTRA_UI_DISPLAY_NONE) {
		rs->canvas_item_set_visible(draw_ci, false);
		return;
	}

	float opacity = p_parent_opacity * std::clamp(p_panel->style.opacity, 0.0f, 1.0f);
	if (opacity <= 0.001f) {
		rs->canvas_item_set_visible(draw_ci, false);
		return;
	}
	const float sc = std::abs(p_panel->style.transform_scale); // A box looks the same mirrored.
	if (p_panel->is_scaled_away()) {
		rs->canvas_item_set_visible(draw_ci, false);
		p_panel->last_paint_w = 0.0f;
		p_panel->last_paint_h = 0.0f;
		p_panel->dirty_paint = true; // For when it is visible again.
		return;
	}
	rs->canvas_item_set_visible(draw_ci, true);

	float w = p_panel->width * sc;
	float h = p_panel->height * sc;
	float x = p_panel->abs_x + p_panel->style.transform_x + (p_panel->width - w) * 0.5f;
	float y = p_panel->abs_y + p_panel->style.transform_y + (p_panel->height - h) * 0.5f;
	Rect2 rect(x, y, w, h);

	bool rect_changed = (std::abs(x - p_panel->last_paint_x) > 0.05f ||
			std::abs(y - p_panel->last_paint_y) > 0.05f ||
			std::abs(w - p_panel->last_paint_w) > 0.05f ||
			std::abs(h - p_panel->last_paint_h) > 0.05f);

	bool clips = (p_panel->style.overflow != ASTRA_UI_OVERFLOW_VISIBLE && rect.size.x > 0.0f && rect.size.y > 0.0f);
	Rect2 clip_rect = rect;
	if (clips && p_panel->style.overflow == ASTRA_UI_OVERFLOW_SCROLL) {
		float bw_l = std::max(0.0f, p_panel->style.border_width[0]);
		float bw_t = std::max(0.0f, p_panel->style.border_width[1]);
		float bw_r = std::max(0.0f, p_panel->style.border_width[2]);
		float bw_b = std::max(0.0f, p_panel->style.border_width[3]);
		if (clip_rect.size.x > bw_l + bw_r + 2.0f && clip_rect.size.y > bw_t + bw_b + 2.0f) {
			clip_rect.position.x += bw_l;
			clip_rect.position.y += bw_t;
			clip_rect.size.x -= (bw_l + bw_r);
			clip_rect.size.y -= (bw_t + bw_b);
		}
	}

	const bool has_glass = p_panel->backdrop_blur > 0.5f && p_panel->material_rid_id == 0 && rect.size.x > 0.0f && rect.size.y > 0.0f;
	// Inside a content warp, glass reads the group it is in.
	const bool copies_screen = has_glass && r_state.after_text_group && !p_inside_content_group;
	update_screen_copy(p_panel->screen_copy_ci_rid, p_panel->copies_screen, draw_ci, copies_screen);
	if (copies_screen && !clips && !p_clipped) { // What is clipped away entirely is skipped, with its copy.
		r_state.after_text_group = false;
	}

	bool use_content_warp = (p_root->content_warp_material_rid != 0 && p_panel->backdrop_blur > 0.5f && !p_inside_content_group && rect.size.x > 0.0f && rect.size.y > 0.0f);
	RID paint_ci = draw_ci;
	if (use_content_warp) {
		RID cci = p_panel->content_ci_rid != 0 ? RID::from_uint64(p_panel->content_ci_rid) : RID();
		if (!cci.is_valid()) {
			cci = rs->canvas_item_create();
			p_panel->content_ci_rid = cci.get_id();
		}
		rs->canvas_item_set_parent(cci, draw_ci);
		rs->canvas_item_set_draw_index(cci, 1);
		rs->canvas_item_set_visible(cci, true);
		rs->canvas_item_set_canvas_group_mode(cci, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 8.0f, false, 8.0f, false);
		rs->canvas_item_set_material(cci, RID::from_uint64(p_root->content_warp_material_rid));
		paint_ci = cci;
	} else if (p_panel->content_ci_rid != 0) {
		RID cci = RID::from_uint64(p_panel->content_ci_rid);
		rs->canvas_item_clear(cci);
		rs->canvas_item_set_canvas_group_mode(cci, RSE::CANVAS_GROUP_MODE_DISABLED);
		rs->canvas_item_set_visible(cci, false);
	}

	// The opacity goes into every color drawn, so a panel also has to follow a change on its parents.
	const bool opacity_changed = std::abs(opacity - p_panel->last_paint_opacity) > 0.001f;

	if (p_panel->dirty_paint || rect_changed || opacity_changed) {
		rs->canvas_item_clear(draw_ci);
		if (use_content_warp) {
			rs->canvas_item_clear(paint_ci);
		}
		rs->canvas_item_set_clip(draw_ci, clips);
		if (clips) {
			rs->canvas_item_set_custom_rect(draw_ci, true, clip_rect);
		}
		RID mat_rid = p_panel->material_rid_id != 0 ? RID::from_uint64(p_panel->material_rid_id) : RID();
		rs->canvas_item_set_material(draw_ci, mat_rid.is_valid() ? mat_rid : RID());

		p_panel->last_paint_x = x;
		p_panel->last_paint_y = y;
		p_panel->last_paint_w = w;
		p_panel->last_paint_h = h;
		p_panel->last_paint_opacity = opacity;
		p_panel->dirty_paint = false;
		if (p_panel->text_group_ci_rid != 0) {
			rs->canvas_item_set_visible(RID::from_uint64(p_panel->text_group_ci_rid), false);
			p_panel->text_group_visible = false;
		}

		if (rect.size.x > 0.0f && rect.size.y > 0.0f) {
		// GPU SDF Glass backdrop-filter: blur(...)
		if (p_panel->backdrop_blur > 0.5f && p_panel->material_rid_id == 0) {
			uint64_t active_glass_mat = p_root->custom_glass_material_rid;
			if (active_glass_mat == 0) {
				if (p_root->glass_shader_rid == 0) {
					RID sh = rs->shader_create();
					rs->shader_set_code(sh, R"(
shader_type canvas_item;
uniform sampler2D screen_tex : hint_screen_texture, filter_linear_mipmap;
uniform int astra_glass_quality = 2;
instance uniform vec2 astra_size = vec2(100.0, 100.0);
instance uniform vec4 astra_radii = vec4(0.0);
instance uniform float astra_blur_lod = 2.5;
float sd_rounded_box(vec2 p, vec2 b, vec4 r) {
	r.xy = (p.x > 0.0) ? r.yz : r.xw;
	r.x  = (p.y > 0.0) ? r.y  : r.x;
	vec2 q = abs(p) - b + r.x;
	return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r.x;
}
void fragment() {
	vec2 half_b = astra_size * 0.5;
	vec2 px = (UV - 0.5) * astra_size;
	float d = sd_rounded_box(px, half_b, astra_radii);
	float alpha = 1.0 - smoothstep(-0.75, 0.75, d);

	if (astra_glass_quality <= 0) {
		vec3 frost = textureLod(screen_tex, SCREEN_UV, astra_blur_lod * 0.8).rgb;
		COLOR = vec4(frost, alpha);
	} else {
		float dx = sd_rounded_box(px + vec2(1.5, 0.0), half_b, astra_radii) - sd_rounded_box(px - vec2(1.5, 0.0), half_b, astra_radii);
		float dy = sd_rounded_box(px + vec2(0.0, 1.5), half_b, astra_radii) - sd_rounded_box(px - vec2(0.0, 1.5), half_b, astra_radii);
		vec2 grad = vec2(dx, dy);
		float gl = length(grad);
		vec2 n2 = gl > 0.001 ? (grad / gl) : vec2(0.0);

		float bezel = smoothstep(-28.0, -1.0, d);
		vec2 refract_uv = n2 * bezel * (astra_glass_quality >= 3 ? 0.020 : 0.015);
		vec3 glass_rgb;
		if (astra_glass_quality == 1) {
			glass_rgb = textureLod(screen_tex, SCREEN_UV - refract_uv, astra_blur_lod).rgb;
		} else {
			float disp = astra_glass_quality >= 3 ? 0.24 : 0.18;
			float r = textureLod(screen_tex, SCREEN_UV - refract_uv * (1.0 + disp), astra_blur_lod).r;
			float g = textureLod(screen_tex, SCREEN_UV - refract_uv, astra_blur_lod).g;
			float b = textureLod(screen_tex, SCREEN_UV - refract_uv * (1.0 - disp), astra_blur_lod).b;
			glass_rgb = vec3(r, g, b);
			if (astra_glass_quality >= 3) {
				vec2 t_off = vec2(-n2.y, n2.x) * 0.004;
				vec3 extra = (textureLod(screen_tex, SCREEN_UV - refract_uv + t_off, astra_blur_lod).rgb
				            + textureLod(screen_tex, SCREEN_UV - refract_uv - t_off, astra_blur_lod).rgb) * 0.5;
				glass_rgb = mix(glass_rgb, extra, 0.30);
			}
		}
		float rim = pow(clamp(1.0 + d * 0.06, 0.0, 1.0), 3.0) * 0.26 * max(0.0, -n2.y * 0.6 + 0.4);
		float gloss = (astra_glass_quality >= 2) ? smoothstep(0.42, 0.0, UV.y) * 0.10 : 0.0;
		float dual_gloss = (astra_glass_quality >= 3) ? smoothstep(0.18, 0.02, abs(UV.y - 0.16)) * 0.06 : 0.0;
		glass_rgb += vec3(0.55, 0.88, 1.0) * rim + vec3(0.82, 0.96, 1.0) * (gloss + dual_gloss);
		COLOR = vec4(glass_rgb, alpha);
	}
}
)");
					RID mat = rs->material_create();
					rs->material_set_shader(mat, sh);
					p_root->glass_shader_rid = sh.get_id();
					p_root->glass_material_rid = mat.get_id();
				}
				int glass_q = 2;
				if (ProjectSettings::get_singleton()) {
					glass_q = static_cast<int>(ProjectSettings::get_singleton()->get_setting("astra_ui/glass_quality_tier", 2));
				}
				rs->material_set_param(RID::from_uint64(p_root->glass_material_rid), "astra_glass_quality", glass_q);
				active_glass_mat = p_root->glass_material_rid;
			}
			RID gci;
			if (p_panel->glass_ci_rid == 0) {
				gci = rs->canvas_item_create();
				rs->canvas_item_set_parent(gci, draw_ci);
				rs->canvas_item_set_draw_index(gci, -2);
				rs->canvas_item_set_draw_behind_parent(gci, true);
				p_panel->glass_ci_rid = gci.get_id();
			} else {
				gci = RID::from_uint64(p_panel->glass_ci_rid);
				rs->canvas_item_clear(gci);
			}
			rs->canvas_item_set_material(gci, RID::from_uint64(active_glass_mat));
			rs->canvas_item_set_visible(gci, true);
			rs->canvas_item_set_instance_shader_parameter(gci, "astra_size", Vector2(w, h));
			rs->canvas_item_set_instance_shader_parameter(gci, "astra_radii", Vector4(
				p_panel->style.border_radius[0],
				p_panel->style.border_radius[1],
				p_panel->style.border_radius[2],
				p_panel->style.border_radius[3]));
			rs->canvas_item_set_instance_shader_parameter(gci, "astra_blur_lod", CLAMP(p_panel->backdrop_blur * 0.22f, 0.5f, 5.0f));
			rs->canvas_item_add_rect(gci, rect, Color(1.0f, 1.0f, 1.0f, opacity));
		} else if (p_panel->glass_ci_rid != 0) {
			RID gci = RID::from_uint64(p_panel->glass_ci_rid);
			rs->canvas_item_clear(gci);
			rs->canvas_item_set_visible(gci, false);
		}

		Color sc_col = to_godot_color(p_panel->style.shadow_color, opacity);
		Color bg = to_godot_color(p_panel->style.background_color, opacity);
		Color bg_end = p_panel->style.has_gradient ? to_godot_color(p_panel->style.background_color_end, opacity) : bg;
		bool has_radius = (p_panel->style.border_radius[0] > 0.5f ||
				p_panel->style.border_radius[1] > 0.5f ||
				p_panel->style.border_radius[2] > 0.5f ||
				p_panel->style.border_radius[3] > 0.5f);
		float bw = p_panel->style.border_width[0];
		Color bc = to_godot_color(p_panel->style.border_color, opacity);
		bool has_shadow = (sc_col.a > 0.001f);
		bool use_sdf = (p_panel->material_rid_id == 0) && (has_radius || has_shadow || p_panel->style.has_gradient);

		if (use_sdf) {
			if (p_root->sdf_shader_rid == 0) {
				RID sh = rs->shader_create();
				rs->shader_set_code(sh, R"(
shader_type canvas_item;
instance uniform vec2 astra_size = vec2(100.0, 100.0);
instance uniform float astra_pad = 0.0;
instance uniform vec4 astra_radii = vec4(0.0);
instance uniform vec4 astra_bg0 = vec4(0.0);
instance uniform vec4 astra_bg1 = vec4(0.0);
instance uniform vec2 astra_grad_dir = vec2(0.0, 1.0);
instance uniform vec4 astra_border_col = vec4(0.0);
instance uniform float astra_border_w = 0.0;
instance uniform vec4 astra_shadow_col = vec4(0.0);
instance uniform vec3 astra_shadow_params = vec3(0.0);
float sd_rounded_box(vec2 p, vec2 b, vec4 r) {
	r.xy = (p.x > 0.0) ? r.yz : r.xw;
	r.x  = (p.y > 0.0) ? r.y  : r.x;
	vec2 q = abs(p) - b + r.x;
	return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r.x;
}
void fragment() {
	vec2 total = astra_size + vec2(astra_pad * 2.0);
	vec2 px = (UV - 0.5) * total;
	vec2 half_b = astra_size * 0.5;
	float d = sd_rounded_box(px, half_b, astra_radii);
	vec4 out_col = vec4(0.0);
	if (astra_shadow_col.a > 0.001) {
		float ds = sd_rounded_box(px - astra_shadow_params.xy, half_b, astra_radii);
		float blur = max(1.0, astra_shadow_params.z);
		float sa = 1.0 - smoothstep(-blur * 0.35, blur * 0.85 + 1.0, ds);
		out_col = vec4(astra_shadow_col.rgb, astra_shadow_col.a * sa);
	}
	float fill_a = 1.0 - smoothstep(-0.75, 0.75, d);
	vec2 norm_p = clamp(px / max(astra_size, vec2(1.0)) + 0.5, 0.0, 1.0);
	float gt = clamp(dot(norm_p - 0.5, astra_grad_dir) + 0.5, 0.0, 1.0);
	vec4 fill_c = mix(astra_bg0, astra_bg1, gt);
	out_col = mix(out_col, vec4(fill_c.rgb, 1.0), fill_a * fill_c.a);
	if (astra_border_w > 0.05 && astra_border_col.a > 0.001) {
		float ba = fill_a * smoothstep(-astra_border_w - 0.75, -astra_border_w + 0.75, d);
		out_col = mix(out_col, vec4(astra_border_col.rgb, 1.0), ba * astra_border_col.a);
	}
	COLOR = out_col;
}
)");
				RID mat = rs->material_create();
				rs->material_set_shader(mat, sh);
				p_root->sdf_shader_rid = sh.get_id();
				p_root->sdf_material_rid = mat.get_id();
			}
			RID sci;
			if (p_panel->sdf_ci_rid == 0) {
				sci = rs->canvas_item_create();
				rs->canvas_item_set_parent(sci, draw_ci);
				rs->canvas_item_set_draw_index(sci, -1);
				rs->canvas_item_set_draw_behind_parent(sci, true);
				rs->canvas_item_set_material(sci, RID::from_uint64(p_root->sdf_material_rid));
				p_panel->sdf_ci_rid = sci.get_id();
			} else {
				sci = RID::from_uint64(p_panel->sdf_ci_rid);
				rs->canvas_item_clear(sci);
			}
			float pad = has_shadow ? (std::max(0.0f, p_panel->style.shadow_blur) + std::max(std::abs(p_panel->style.shadow_offset_x), std::abs(p_panel->style.shadow_offset_y)) + 2.0f) : 1.0f;
			float rad_ang = p_panel->style.background_gradient_angle * (3.14159265f / 180.0f);
			rs->canvas_item_set_visible(sci, true);
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_size", Vector2(w, h));
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_pad", pad);
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_radii", Vector4(
				p_panel->style.border_radius[0],
				p_panel->style.border_radius[1],
				p_panel->style.border_radius[2],
				p_panel->style.border_radius[3]));
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_bg0", bg);
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_bg1", bg_end);
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_grad_dir", Vector2(std::sin(rad_ang), -std::cos(rad_ang)));
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_border_col", bc);
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_border_w", bw);
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_shadow_col", sc_col);
			rs->canvas_item_set_instance_shader_parameter(sci, "astra_shadow_params", Vector3(p_panel->style.shadow_offset_x, p_panel->style.shadow_offset_y, p_panel->style.shadow_blur));
			Rect2 srect(rect.position.x - pad, rect.position.y - pad, rect.size.x + pad * 2.0f, rect.size.y + pad * 2.0f);
			rs->canvas_item_add_rect(sci, srect, Color(1.0f, 1.0f, 1.0f, 1.0f));
		} else {
			if (p_panel->sdf_ci_rid != 0) {
				RID sci = RID::from_uint64(p_panel->sdf_ci_rid);
				rs->canvas_item_clear(sci);
				rs->canvas_item_set_visible(sci, false);
			}
			if (bg.a > 0.001f) {
				rs->canvas_item_add_rect(draw_ci, rect, bg);
			}
		}

		if (p_panel->texture_rid_id != 0) {
			RID tex_rid = RID::from_uint64(p_panel->texture_rid_id);
			if (tex_rid.is_valid()) {
				rs->canvas_item_add_texture_rect(paint_ci, rect, tex_rid, false, Color(1.0f, 1.0f, 1.0f, opacity));
			}
		}

		if (!use_sdf && bw > 0.1f && bc.a > 0.001f) {
			rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x, rect.position.y, rect.size.x, bw), bc);
			rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x, rect.position.y + rect.size.y - bw, rect.size.x, bw), bc);
			rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x, rect.position.y, bw, rect.size.y), bc);
			rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x + rect.size.x - bw, rect.position.y, bw, rect.size.y), bc);
		}

		// Text & Caret/Selection rendering
		bool is_focused_input = (p_panel->state_flags & ASTRA_UI_STATE_FOCUSED) && (p_panel->tag == "input" || p_panel->tag == "textarea");
		if (!p_panel->text.is_empty() || is_focused_input) {
			Ref<Font> font = p_panel->font_ref;
			if (font.is_null() && ThemeDB::get_singleton() && ThemeDB::get_singleton()->get_default_theme().is_valid()) {
				font = ThemeDB::get_singleton()->get_default_theme()->get_default_font();
			}
			if (font.is_valid()) {
				int font_size = static_cast<int>(p_panel->style.font_size > 1.0f ? p_panel->style.font_size : 16.0f);
				Color tc = to_godot_color(p_panel->style.text_color, opacity);
				HorizontalAlignment align = HORIZONTAL_ALIGNMENT_LEFT;
				if (p_panel->style.text_align == ASTRA_UI_TEXT_CENTER) {
					align = HORIZONTAL_ALIGNMENT_CENTER;
				} else if (p_panel->style.text_align == ASTRA_UI_TEXT_RIGHT) {
					align = HORIZONTAL_ALIGNMENT_RIGHT;
				}
				float pad_l = p_panel->style.padding[0].unit == ASTRA_UI_UNIT_PX ? p_panel->style.padding[0].value : 0.0f;
				float pad_t = p_panel->style.padding[1].unit == ASTRA_UI_UNIT_PX ? p_panel->style.padding[1].value : 0.0f;
				float pad_r = p_panel->style.padding[2].unit == ASTRA_UI_UNIT_PX ? p_panel->style.padding[2].value : 0.0f;
				float text_w = std::max(1.0f, (float)(rect.size.x - pad_l - pad_r));
				float ascent = font->get_ascent(font_size);
				Vector2 pos(rect.position.x + pad_l, rect.position.y + pad_t + ascent);

				float line_h = font->get_height(font_size);
				if (is_focused_input && p_panel->sel_start >= 0 && p_panel->sel_start != p_panel->caret_pos && !p_panel->text.is_empty()) {
					int len = p_panel->text.length();
					int s0 = CLAMP(MIN(p_panel->sel_start, p_panel->caret_pos), 0, len);
					int s1 = CLAMP(MAX(p_panel->sel_start, p_panel->caret_pos), 0, len);
					Vector<String> lines = p_panel->text.split("\n", true);
					int off = 0;
					for (int li = 0; li < lines.size(); ++li) {
						int line_end = off + lines[li].length();
						int a = MAX(s0, off);
						int b = MIN(s1, line_end);
						if (a < b) {
							float x0 = font->get_string_size(lines[li].substr(0, a - off), HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size).x;
							float x1 = font->get_string_size(lines[li].substr(0, b - off), HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size).x;
							rs->canvas_item_add_rect(paint_ci, Rect2(rect.position.x + pad_l + x0, rect.position.y + pad_t + li * line_h, std::max(2.0f, x1 - x0), line_h), Color(0.25f, 0.55f, 0.95f, 0.35f * opacity));
						}
						off = line_end + 1;
					}
				}

				if (!p_panel->text.is_empty()) {
					String draw_text = p_panel->text;
					if (p_panel->style.white_space_nowrap && p_panel->style.text_overflow_ellipsis) {
						float full_w = font->get_string_size(draw_text, HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size).x;
						if (full_w > text_w && draw_text.length() > 1) {
							int lo = 0;
							int hi = draw_text.length();
							while (lo < hi) {
								int mid = (lo + hi + 1) / 2;
								String cand = draw_text.substr(0, mid) + "...";
								if (font->get_string_size(cand, HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size).x <= text_w) {
									lo = mid;
								} else {
									hi = mid - 1;
								}
							}
							draw_text = draw_text.substr(0, lo) + "...";
						}
					}
					// Nothing to compose at full opacity. Groups can't be nested, and a panel's own material needs the text in its item.
					const bool group_text = opacity < 0.999f && p_panel->style.text_shadow_count > 0 && !use_content_warp && !p_inside_content_group && p_panel->material_rid_id == 0;
					const float text_opacity = group_text ? 1.0f : opacity;
					const RID text_ci = group_text ? begin_text_group(p_panel, paint_ci, opacity) : paint_ci;
					TextDraw text_draw{ font, text_ci, pos, draw_text, align, text_w, font_size, p_panel->style.white_space_nowrap != 0 };
					for (int i = p_panel->style.text_shadow_count - 1; i >= 0; --i) {
						const AstraUIColor &color = p_panel->style.text_shadow_color[i];
						draw_text_shadow(text_draw, Vector2(p_panel->style.text_shadow_x[i], p_panel->style.text_shadow_y[i]), p_panel->style.text_shadow_blur[i], to_godot_color(color.a < 0.0f ? p_panel->style.text_color : color, text_opacity));
					}
					text_draw.draw(Vector2(), to_godot_color(p_panel->style.text_color, text_opacity));
				}

				if (is_focused_input) {
					int cpos = CLAMP(p_panel->caret_pos, 0, p_panel->text.length());
					int line_idx = 0;
					int line_start = 0;
					for (int ci = 0; ci < cpos; ++ci) {
						if (p_panel->text[ci] == '\n') {
							line_idx++;
							line_start = ci + 1;
						}
					}
					String cur_sub = p_panel->text.substr(line_start, cpos - line_start);
					float caret_x = cur_sub.is_empty() ? 0.0f : font->get_string_size(cur_sub, HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size).x;
					float cx = rect.position.x + pad_l + caret_x + 1.0f;
					float cy = rect.position.y + pad_t + line_idx * line_h;
					rs->canvas_item_add_rect(paint_ci, Rect2(cx, cy, 2.0f, static_cast<float>(font_size) * 1.15f), tc);
				}
			}
		}
		} // end rect > 0

		// Scrollbar thumbs on scrollable containers (drawn on draw_ci when dirty)
		if (p_panel->style.overflow == ASTRA_UI_OVERFLOW_SCROLL && rect.size.x > 8.0f && rect.size.y > 8.0f) {
			Color thumb_col(1.0f, 1.0f, 1.0f, 0.32f * opacity);
			if (p_panel->content_height > p_panel->height + 1.0f) {
				float ratio = p_panel->height / p_panel->content_height;
				float thumb_h = std::max(16.0f, (float)(rect.size.y * ratio));
				float max_scroll = p_panel->content_height - p_panel->height;
				float t = max_scroll > 0.0f ? (p_panel->scroll_y / max_scroll) : 0.0f;
				float thumb_y = rect.position.y + t * (rect.size.y - thumb_h);
				rs->canvas_item_add_rect(paint_ci, Rect2(rect.position.x + rect.size.x - 6.0f, thumb_y, 4.0f, thumb_h), thumb_col);
			}
			if (p_panel->content_width > p_panel->width + 1.0f) {
				float ratio = p_panel->width / p_panel->content_width;
				float thumb_w = std::max(16.0f, (float)(rect.size.x * ratio));
				float max_scroll = p_panel->content_width - p_panel->width;
				float t = max_scroll > 0.0f ? (p_panel->scroll_x / max_scroll) : 0.0f;
				float thumb_x = rect.position.x + t * (rect.size.x - thumb_w);
				rs->canvas_item_add_rect(paint_ci, Rect2(thumb_x, rect.position.y + rect.size.y - 6.0f, thumb_w, 4.0f), thumb_col);
			}
		}
	} // end if dirty_paint || rect_changed || opacity_changed

	if (p_panel->text_group_visible) {
		r_state.after_text_group = true;
		r_state.shows_text_groups = true;
	}

	if (p_panel->children.is_empty()) {
		return;
	}

	Vector<AstraUIPanel *> ordered;
	ordered.resize(p_panel->children.size());
	int count = 0;
	for (int64_t cid : p_panel->children) {
		AstraUIPanel *c = p_root->get_panel(cid);
		if (c) {
			ordered.write[count++] = c;
		}
	}
	ordered.resize(count);
	std::stable_sort(ordered.ptrw(), ordered.ptrw() + count, [](const AstraUIPanel *a, const AstraUIPanel *b) {
		return a->style.z_index < b->style.z_index;
	});

	for (int i = 0; i < count; ++i) {
		AstraUIPanel *child = ordered[i];
		if (clips) {
			Rect2 crect(child->abs_x, child->abs_y, child->width, child->height);
			if (!rect.intersects(crect)) {
				if (child->own_ci_rid != 0) {
					rs->canvas_item_set_visible(RID::from_uint64(child->own_ci_rid), false);
				}
				continue;
			}
		}
		draw_panel_recursive(p_root, child, paint_ci, i, opacity, r_state, p_inside_content_group || use_content_warp, p_clipped || clips);
	}
}

} // namespace

void AstraUIRenderer::render(AstraUIRootState *p_root, bool p_others_show_text_groups) {
	if (!p_root || p_root->canvas_item_rid_id == 0) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	RID ci = RID::from_uint64(p_root->canvas_item_rid_id);
	if (!ci.is_valid()) {
		return;
	}

	AstraUIPanel *root_panel = p_root->get_panel(p_root->root_panel_id);
	if (root_panel) {
		// Another root may be below this one on the same canvas.
		DrawState state;
		state.after_text_group = p_others_show_text_groups;
		draw_panel_recursive(p_root, root_panel, ci, 0, 1.0f, state);
		p_root->shows_text_groups = state.shows_text_groups;
		p_root->cursor_after_text_group = state.after_text_group;
	}

	if (p_root->debug_overlay) {
		RID dci = p_root->debug_ci_rid != 0 ? RID::from_uint64(p_root->debug_ci_rid) : RID();
		if (!dci.is_valid()) {
			dci = rs->canvas_item_create();
			p_root->debug_ci_rid = dci.get_id();
		}
		rs->canvas_item_set_parent(dci, ci);
		rs->canvas_item_set_draw_index(dci, 999999);
		rs->canvas_item_set_visible(dci, true);
		rs->canvas_item_clear(dci);

		const AstraUIPanel *hov = p_root->get_panel(p_root->hovered_panel_id);
		if (hov && hov->width > 0.0f && hov->height > 0.0f) {
			Rect2 r(hov->abs_x, hov->abs_y, hov->width, hov->height);
			rs->canvas_item_add_rect(dci, r, Color(0.22f, 0.74f, 0.97f, 0.22f));
			rs->canvas_item_add_rect(dci, Rect2(r.position.x, r.position.y, r.size.x, 1.5f), Color(0.22f, 0.74f, 0.97f, 0.95f));
			rs->canvas_item_add_rect(dci, Rect2(r.position.x, r.position.y + r.size.y - 1.5f, r.size.x, 1.5f), Color(0.22f, 0.74f, 0.97f, 0.95f));
			if (ThemeDB::get_singleton() && ThemeDB::get_singleton()->get_default_theme().is_valid()) {
				Ref<Font> font = ThemeDB::get_singleton()->get_default_theme()->get_default_font();
				if (font.is_valid()) {
					String label = (hov->tag.is_empty() ? String("panel") : hov->tag) +
							(hov->id_attr.is_empty() ? String() : String("#") + hov->id_attr) +
							" (" + itos(static_cast<int>(hov->width)) + "x" + itos(static_cast<int>(hov->height)) + ")";
					Vector2 tip(r.position.x, std::max(14.0f, (float)(r.position.y - 4.0f)));
					font->draw_string(dci, tip, label, HORIZONTAL_ALIGNMENT_LEFT, -1.0f, 13, Color(0.95f, 0.98f, 1.0f, 1.0f));
				}
			}
		}
	} else if (p_root->debug_ci_rid != 0) {
		rs->canvas_item_set_visible(RID::from_uint64(p_root->debug_ci_rid), false);
	}

	p_root->paint_dirty = false;
	render_cursor(p_root);
}

void AstraUIRenderer::render_cursor(AstraUIRootState *p_root) {
	if (!p_root || p_root->canvas_item_rid_id == 0) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	RID ci = RID::from_uint64(p_root->canvas_item_rid_id);
	if (!ci.is_valid()) {
		return;
	}

	const String active_cursor = p_root->get_hovered_cursor();
	if (!p_root->water_cursor_enabled || !p_root->has_pointer || active_cursor == "none") {
		if (p_root->cursor_ci_rid != 0) {
			rs->canvas_item_set_visible(RID::from_uint64(p_root->cursor_ci_rid), false);
		}
		if (p_root->cursor_prompt_ci_rid != 0) {
			rs->canvas_item_set_visible(RID::from_uint64(p_root->cursor_prompt_ci_rid), false);
		}
		return;
	}

	if (p_root->cursor_shader_rid == 0) {
		RID sh = rs->shader_create();
		rs->shader_set_code(sh, R"(
shader_type canvas_item;
uniform sampler2D screen_tex : hint_screen_texture, filter_linear_mipmap;
uniform int quality_tier = 2;
uniform float cursor_time = 0.0;
uniform float click_pulse = 0.0;
uniform float hover_blend = 0.0;
uniform vec2 velocity = vec2(0.0);
uniform int cursor_mode = 0;

void fragment() {
	vec2 uv = (UV - 0.5) * 2.0;

	// Springy velocity squash-and-stretch + click compression
	float speed = length(velocity);
	vec2 dir = speed > 0.01 ? (velocity / speed) : vec2(0.0, 1.0);
	float stretch = clamp(speed * 0.008, 0.0, 0.24);
	float along = dot(uv, dir);
	vec2 perp = uv - dir * along;
	vec2 warped = perp * (1.0 + stretch * 0.45) + dir * (along / (1.0 + stretch));

	// Subtle organic water wobble
	float wobble = sin(cursor_time * 4.5 + atan(warped.y, warped.x) * 3.0) * (0.018 + 0.012 * hover_blend);
	float base_r = mix(0.28, 0.34, hover_blend) * (1.0 - click_pulse * 0.22) + wobble;

	// Shape morphing for text I-beam vs droplet
	float d = length(warped) - base_r;
	if (cursor_mode == 2) {
		vec2 q = abs(warped) - vec2(0.08, base_r * 1.15);
		d = min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - 0.04;
	}

	float body_alpha = 1.0 - smoothstep(-0.025, 0.025, d);

	// Expanding click ripple ring
	float ripple_r = base_r + (1.0 - click_pulse) * 0.55;
	float ripple_band = exp(-abs(length(uv) - ripple_r) * 26.0) * click_pulse;

	vec3 tint = (cursor_mode == 4)
		? vec3(1.0, 0.42, 0.45)
		: mix(vec3(0.55, 0.88, 1.0), vec3(0.32, 0.96, 0.85), hover_blend);

	if (quality_tier <= 0) {
		vec3 col = mix(tint * 0.75, vec3(0.95, 0.99, 1.0), smoothstep(0.0, -base_r, d) * 0.45);
		float a = clamp(body_alpha * 0.65 + ripple_band * 0.7, 0.0, 1.0);
		COLOR = vec4(col, a);
	} else {
		// Convex dome normal & refraction
		vec2 n2 = length(warped) > 0.001 ? normalize(warped) : vec2(0.0);
		float dome = clamp(-d / max(0.05, base_r), 0.0, 1.0);
		vec2 refract_uv = n2 * (1.0 - dome) * (0.014 + 0.006 * hover_blend);

		vec3 bg;
		if (quality_tier == 1) {
			bg = textureLod(screen_tex, SCREEN_UV - refract_uv, 0.0).rgb;
		} else if (quality_tier == 2) {
			float disp = 0.22;
			bg.r = textureLod(screen_tex, SCREEN_UV - refract_uv * (1.0 + disp), 0.0).r;
			bg.g = textureLod(screen_tex, SCREEN_UV - refract_uv, 0.0).g;
			bg.b = textureLod(screen_tex, SCREEN_UV - refract_uv * (1.0 - disp), 0.0).b;
		} else {
			float disp = 0.30;
			bg.r = textureLod(screen_tex, SCREEN_UV - refract_uv * (1.0 + disp), 0.4).r;
			bg.g = textureLod(screen_tex, SCREEN_UV - refract_uv, 0.4).g;
			bg.b = textureLod(screen_tex, SCREEN_UV - refract_uv * (1.0 - disp), 0.4).b;
		}

		// Y2K upper gloss crescent + Fresnel aqua rim
		float fresnel = pow(clamp(1.0 - dome, 0.0, 1.0), 2.2);
		float gloss = smoothstep(0.12, -0.18, warped.y + 0.06) * smoothstep(0.0, -0.10, d) * 0.55;
		float micro_bubble = 0.0;
		if (quality_tier >= 3) {
			vec2 bpos = warped - vec2(cos(cursor_time * 2.2), sin(cursor_time * 2.7)) * (base_r * 0.36);
			micro_bubble = (1.0 - smoothstep(0.03, 0.055, length(bpos))) * 0.65;
		}

		vec3 water_col = mix(bg, tint, 0.18 + 0.25 * fresnel) + vec3(0.92, 0.98, 1.0) * (gloss + fresnel * 0.45 + micro_bubble);
		vec3 final_rgb = mix(tint, water_col, body_alpha) + vec3(0.85, 0.97, 1.0) * ripple_band * 0.9;
		float final_a = clamp(body_alpha * 0.94 + ripple_band * 0.85, 0.0, 1.0);
		COLOR = vec4(final_rgb, final_a);
	}
}
)");
		p_root->cursor_shader_rid = sh.get_id();
	}

	if (p_root->cursor_material_rid == 0 && p_root->cursor_shader_rid != 0) {
		RID mat = rs->material_create();
		rs->material_set_shader(mat, RID::from_uint64(p_root->cursor_shader_rid));
		p_root->cursor_material_rid = mat.get_id();
	}

	RID cci = p_root->cursor_ci_rid != 0 ? RID::from_uint64(p_root->cursor_ci_rid) : RID();
	if (!cci.is_valid()) {
		cci = rs->canvas_item_create();
		p_root->cursor_ci_rid = cci.get_id();
	}
	rs->canvas_item_set_parent(cci, ci);
	rs->canvas_item_set_draw_index(cci, 1000000);
	rs->canvas_item_set_visible(cci, true);
	rs->canvas_item_clear(cci);
	update_screen_copy(p_root->cursor_screen_copy_ci_rid, p_root->cursor_copies_screen, cci, p_root->cursor_after_text_group);

	if (p_root->cursor_material_rid != 0) {
		RID mat = RID::from_uint64(p_root->cursor_material_rid);
		int32_t mode_int = 0;
		if (active_cursor == "pointer") {
			mode_int = 1;
		} else if (active_cursor == "text") {
			mode_int = 2;
		} else if (active_cursor == "grab" || active_cursor == "grabbing") {
			mode_int = 3;
		} else if (active_cursor == "not-allowed") {
			mode_int = 4;
		}
		rs->material_set_param(mat, "quality_tier", p_root->water_cursor_quality);
		rs->material_set_param(mat, "cursor_time", p_root->cursor_time);
		rs->material_set_param(mat, "click_pulse", p_root->click_pulse);
		rs->material_set_param(mat, "hover_blend", p_root->hover_blend);
		rs->material_set_param(mat, "velocity", Vector2(p_root->pointer_vx, p_root->pointer_vy));
		rs->material_set_param(mat, "cursor_mode", mode_int);
		rs->canvas_item_set_material(cci, mat);
	}

	const float box = 72.0f;
	Rect2 c_rect(p_root->pointer_x - box * 0.5f, p_root->pointer_y - box * 0.5f, box, box);
	rs->canvas_item_add_rect(cci, c_rect, Color(1.0f, 1.0f, 1.0f, 1.0f));

	// Contextual prompt pill next to cursor
	const String prompt = p_root->get_hovered_prompt();
	if (!prompt.is_empty() && ThemeDB::get_singleton() && ThemeDB::get_singleton()->get_default_theme().is_valid()) {
		Ref<Font> font = ThemeDB::get_singleton()->get_default_theme()->get_default_font();
		if (font.is_valid()) {
			RID pci = p_root->cursor_prompt_ci_rid != 0 ? RID::from_uint64(p_root->cursor_prompt_ci_rid) : RID();
			if (!pci.is_valid()) {
				pci = rs->canvas_item_create();
				p_root->cursor_prompt_ci_rid = pci.get_id();
			}
			rs->canvas_item_set_parent(pci, ci);
			rs->canvas_item_set_draw_index(pci, 1000001);
			rs->canvas_item_set_visible(pci, true);
			rs->canvas_item_clear(pci);

			const int font_size = 13;
			Size2 text_sz = font->get_string_size(prompt, HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size);
			const float pad_x = 10.0f;
			const float pad_y = 5.0f;
			const float pill_w = text_sz.x + pad_x * 2.0f;
			const float pill_h = std::max(24.0f, (float)(text_sz.y + pad_y * 2.0f));
			float px = std::min(p_root->pointer_x + 20.0f, std::max(4.0f, p_root->viewport_width - pill_w - 6.0f));
			float py = std::min(p_root->pointer_y + 18.0f, std::max(4.0f, p_root->viewport_height - pill_h - 6.0f));

			// Rounded aqua glass pill background + border
			Rect2 pill_rect(px, py, pill_w, pill_h);
			rs->canvas_item_add_rect(pci, pill_rect, Color(0.06f, 0.14f, 0.24f, 0.84f));
			rs->canvas_item_add_rect(pci, Rect2(px, py, pill_w, 1.5f), Color(0.55f, 0.90f, 1.0f, 0.78f));
			rs->canvas_item_add_rect(pci, Rect2(px, py + pill_h - 1.5f, pill_w, 1.5f), Color(0.32f, 0.78f, 0.96f, 0.55f));
			Vector2 text_pos(px + pad_x, py + pad_y + font->get_ascent(font_size));
			font->draw_string(pci, text_pos, prompt, HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size, Color(0.94f, 0.98f, 1.0f, 1.0f));
			return;
		}
	}
	if (p_root->cursor_prompt_ci_rid != 0) {
		rs->canvas_item_set_visible(RID::from_uint64(p_root->cursor_prompt_ci_rid), false);
	}
}
