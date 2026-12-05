#include "astra_ui_renderer.h"

#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"

#include <algorithm>
#include <cmath>

namespace {

inline Color to_godot_color(const AstraUIColor &c, float p_opacity) {
	return Color(c.r, c.g, c.b, c.a * p_opacity);
}

void build_rounded_rect_points(const Rect2 &p_rect, const float p_radii[4], Vector<Vector2> &r_pts) {
	r_pts.clear();
	float x = p_rect.position.x;
	float y = p_rect.position.y;
	float w = p_rect.size.x;
	float h = p_rect.size.y;
	float max_r = std::min(w, h) * 0.5f;

	float rtl = std::clamp(p_radii[0], 0.0f, max_r);
	float rtr = std::clamp(p_radii[1], 0.0f, max_r);
	float rbr = std::clamp(p_radii[2], 0.0f, max_r);
	float rbl = std::clamp(p_radii[3], 0.0f, max_r);

	const int segs = 6;
	auto add_arc = [&](float cx, float cy, float r, float start_ang, float end_ang) {
		if (r <= 0.5f) {
			r_pts.push_back(Vector2(cx, cy));
			return;
		}
		for (int i = 0; i <= segs; ++i) {
			float t = static_cast<float>(i) / static_cast<float>(segs);
			float a = start_ang + (end_ang - start_ang) * t;
			r_pts.push_back(Vector2(cx + std::cos(a) * r, cy + std::sin(a) * r));
		}
	};

	constexpr float PI_F = 3.14159265358979323846f;
	add_arc(x + rtl, y + rtl, rtl, PI_F, PI_F * 1.5f);
	add_arc(x + w - rtr, y + rtr, rtr, -PI_F * 0.5f, 0.0f);
	add_arc(x + w - rbr, y + h - rbr, rbr, 0.0f, PI_F * 0.5f);
	add_arc(x + rbl, y + h - rbl, rbl, PI_F * 0.5f, PI_F);
}

void draw_panel_recursive(AstraUIRootState *p_root, AstraUIPanel *p_panel, RID p_ci, float p_parent_opacity) {
	if (!p_panel || p_panel->style.display == ASTRA_UI_DISPLAY_NONE) {
		return;
	}

	float opacity = p_parent_opacity * std::clamp(p_panel->style.opacity, 0.0f, 1.0f);
	if (opacity <= 0.001f) {
		return;
	}

	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}

	float sc = p_panel->style.transform_scale > 0.01f ? p_panel->style.transform_scale : 1.0f;
	float w = p_panel->width * sc;
	float h = p_panel->height * sc;
	float x = p_panel->abs_x + p_panel->style.transform_x + (p_panel->width - w) * 0.5f;
	float y = p_panel->abs_y + p_panel->style.transform_y + (p_panel->height - h) * 0.5f;
	Rect2 rect(x, y, w, h);

	RID draw_ci = p_ci;
	if (p_panel->material_rid_id != 0) {
		RID mat_rid = RID::from_uint64(p_panel->material_rid_id);
		if (mat_rid.is_valid()) {
			RID mci = p_panel->mat_ci_rid != 0 ? RID::from_uint64(p_panel->mat_ci_rid) : RID();
			if (!mci.is_valid()) {
				mci = rs->canvas_item_create();
				p_panel->mat_ci_rid = mci.get_id();
			}
			rs->canvas_item_set_parent(mci, p_ci);
			rs->canvas_item_clear(mci);
			rs->canvas_item_set_material(mci, mat_rid);
			draw_ci = mci;
		}
	}

	if (rect.size.x > 0.0f && rect.size.y > 0.0f) {
		// Box shadow (3 soft concentric passes)
		Color sc_col = to_godot_color(p_panel->style.shadow_color, opacity);
		if (sc_col.a > 0.001f) {
			float blur = std::max(0.0f, p_panel->style.shadow_blur);
			for (int pass = 2; pass >= 0; --pass) {
				float expand = blur * (static_cast<float>(pass + 1) / 3.0f);
				Rect2 srect(
						rect.position.x + p_panel->style.shadow_offset_x - expand * 0.5f,
						rect.position.y + p_panel->style.shadow_offset_y - expand * 0.5f,
						rect.size.x + expand,
						rect.size.y + expand);
				Color pass_col = sc_col;
				pass_col.a *= (1.0f - static_cast<float>(pass) * 0.28f) * 0.45f;
				Vector<Vector2> spts;
				build_rounded_rect_points(srect, p_panel->style.border_radius, spts);
				Vector<Color> scols;
				scols.push_back(pass_col);
				rs->canvas_item_add_polygon(p_ci, spts, scols);
			}
		}

		Color bg = to_godot_color(p_panel->style.background_color, opacity);
		Color bg_end = p_panel->style.has_gradient ? to_godot_color(p_panel->style.background_color_end, opacity) : bg;
		bool has_radius = (p_panel->style.border_radius[0] > 0.5f ||
				p_panel->style.border_radius[1] > 0.5f ||
				p_panel->style.border_radius[2] > 0.5f ||
				p_panel->style.border_radius[3] > 0.5f);

		if (bg.a > 0.001f || bg_end.a > 0.001f) {
			if (!has_radius && !p_panel->style.has_gradient) {
				rs->canvas_item_add_rect(draw_ci, rect, bg);
			} else {
				Vector<Vector2> pts;
				build_rounded_rect_points(rect, p_panel->style.border_radius, pts);
				Vector<Color> cols;
				if (!p_panel->style.has_gradient) {
					cols.push_back(bg);
				} else {
					bool horiz = std::abs(p_panel->style.background_gradient_angle - 90.0f) < 45.0f ||
							std::abs(p_panel->style.background_gradient_angle - 270.0f) < 45.0f;
					cols.resize(pts.size());
					for (int i = 0; i < pts.size(); ++i) {
						float t = horiz
								? std::clamp((pts[i].x - rect.position.x) / std::max(1.0f, rect.size.x), 0.0f, 1.0f)
								: std::clamp((pts[i].y - rect.position.y) / std::max(1.0f, rect.size.y), 0.0f, 1.0f);
						cols.write[i] = bg.lerp(bg_end, t);
					}
				}
				rs->canvas_item_add_polygon(draw_ci, pts, cols);
			}
		}

		if (p_panel->texture_rid_id != 0) {
			RID tex_rid = RID::from_uint64(p_panel->texture_rid_id);
			if (tex_rid.is_valid()) {
				rs->canvas_item_add_texture_rect(draw_ci, rect, tex_rid, false, Color(1.0f, 1.0f, 1.0f, opacity));
			}
		}

		// Uniform border support (top/left/right/bottom)
		float bw = p_panel->style.border_width[0];
		Color bc = to_godot_color(p_panel->style.border_color, opacity);
		if (bw > 0.1f && bc.a > 0.001f) {
			if (!has_radius) {
				rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x, rect.position.y, rect.size.x, bw), bc);
				rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x, rect.position.y + rect.size.y - bw, rect.size.x, bw), bc);
				rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x, rect.position.y, bw, rect.size.y), bc);
				rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x + rect.size.x - bw, rect.position.y, bw, rect.size.y), bc);
			} else {
				Vector<Vector2> pts;
				build_rounded_rect_points(rect, p_panel->style.border_radius, pts);
				if (!pts.is_empty()) {
					pts.push_back(pts[0]);
					Vector<Color> cols;
					cols.push_back(bc);
					rs->canvas_item_add_polyline(draw_ci, pts, cols, bw, true);
				}
			}
		}

		// Text rendering
		if (!p_panel->text.is_empty()) {
			Ref<Font> font;
			if (ThemeDB::get_singleton() && ThemeDB::get_singleton()->get_default_theme().is_valid()) {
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
				float text_w = std::max(1.0f, rect.size.x - pad_l - pad_r);
				float ascent = font->get_ascent(font_size);
				Vector2 pos(rect.position.x + pad_l, rect.position.y + pad_t + ascent);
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
				if (p_panel->style.white_space_nowrap) {
					font->draw_string(draw_ci, pos, draw_text, align, text_w, font_size, tc);
				} else {
					font->draw_multiline_string(draw_ci, pos, draw_text, align, text_w, font_size, -1, tc);
				}
				if (p_panel->style.focusable && (p_panel->state_flags & ASTRA_UI_STATE_FOCUSED)) {
					Size2 sz = font->get_string_size(p_panel->text, HORIZONTAL_ALIGNMENT_LEFT, -1.0f, font_size);
					float cx = rect.position.x + pad_l + sz.x + 1.0f;
					float cy = rect.position.y + pad_t;
					rs->canvas_item_add_rect(draw_ci, Rect2(cx, cy, 2.0f, static_cast<float>(font_size) * 1.15f), tc);
				}
			}
		}
	}

	if (p_panel->children.is_empty()) {
		return;
	}

	RID child_ci = p_ci;
	if (p_panel->style.overflow != ASTRA_UI_OVERFLOW_VISIBLE && rect.size.x > 0.0f && rect.size.y > 0.0f) {
		RID clip_rid = p_panel->clip_ci_rid != 0 ? RID::from_uint64(p_panel->clip_ci_rid) : RID();
		if (!clip_rid.is_valid()) {
			clip_rid = rs->canvas_item_create();
			p_panel->clip_ci_rid = clip_rid.get_id();
		}
		rs->canvas_item_set_parent(clip_rid, p_ci);
		rs->canvas_item_clear(clip_rid);
		rs->canvas_item_set_clip(clip_rid, true);
		rs->canvas_item_set_custom_rect(clip_rid, true, rect);
		child_ci = clip_rid;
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
		draw_panel_recursive(p_root, ordered[i], child_ci, opacity);
	}

	// Scrollbar thumbs on scrollable containers
	if (p_panel->style.overflow == ASTRA_UI_OVERFLOW_SCROLL && rect.size.x > 8.0f && rect.size.y > 8.0f) {
		Color thumb_col(1.0f, 1.0f, 1.0f, 0.32f * opacity);
		if (p_panel->content_height > p_panel->height + 1.0f) {
			float ratio = p_panel->height / p_panel->content_height;
			float thumb_h = std::max(16.0f, rect.size.y * ratio);
			float max_scroll = p_panel->content_height - p_panel->height;
			float t = max_scroll > 0.0f ? (p_panel->scroll_y / max_scroll) : 0.0f;
			float thumb_y = rect.position.y + t * (rect.size.y - thumb_h);
			rs->canvas_item_add_rect(draw_ci, Rect2(rect.position.x + rect.size.x - 6.0f, thumb_y, 4.0f, thumb_h), thumb_col);
		}
		if (p_panel->content_width > p_panel->width + 1.0f) {
			float ratio = p_panel->width / p_panel->content_width;
			float thumb_w = std::max(16.0f, rect.size.x * ratio);
			float max_scroll = p_panel->content_width - p_panel->width;
			float t = max_scroll > 0.0f ? (p_panel->scroll_x / max_scroll) : 0.0f;
			float thumb_x = rect.position.x + t * (rect.size.x - thumb_w);
			rs->canvas_item_add_rect(draw_ci, Rect2(thumb_x, rect.position.y + rect.size.y - 6.0f, thumb_w, 4.0f), thumb_col);
		}
	}
}

} // namespace

void AstraUIRenderer::render(AstraUIRootState *p_root) {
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

	rs->canvas_item_clear(ci);
	AstraUIPanel *root_panel = p_root->get_panel(p_root->root_panel_id);
	if (root_panel) {
		draw_panel_recursive(p_root, root_panel, ci, 1.0f);
	}
	p_root->paint_dirty = false;
}
