/**************************************************************************/
/*  editor_ps3_overlay.cpp                                                */
/**************************************************************************/

#include "editor_ps3_overlay.h"

#include "core/object/callable_mp.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/subviewport_container.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"

static const char *PS3_PARTICLES_SHADER_CODE = R"GD_SHADER(
shader_type canvas_item;
render_mode blend_add, unshaded;

// Scalability tier: 0 = Low, 1 = Medium, 2 = High, 3 = Epic
uniform int u_quality_tier : hint_range(0, 3) = 2;
uniform float u_aspect : hint_range(0.2, 5.0) = 1.7778;
uniform float u_intensity : hint_range(0.0, 1.5) = 0.28;
uniform int u_exclude_count : hint_range(0, 8) = 0;
uniform vec4 u_exclude_rects[8];

vec2 hash22(vec2 p) {
	p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
	return fract(sin(p) * 43758.5453123);
}

// Crisp twinkling glitter speck floating gently up-right, with occasional bright PS3 XMB sparkle peaks.
float glitter_layer(vec2 uv, vec2 drift_dir, float grid_scale, float time, float seed_offset) {
	vec2 gv = (uv - drift_dir * time) * grid_scale;
	vec2 cell = floor(gv);
	vec2 local = fract(gv) - 0.5;

	vec2 rnd = hash22(cell + seed_offset);
	float active = step(0.18, rnd.x);
	vec2 wobble = vec2(
		sin(time * (0.6 + rnd.y * 0.8) + rnd.x * 6.2831),
		cos(time * (0.5 + rnd.x * 0.7) + rnd.y * 6.2831)
	) * 0.12;
	vec2 center = (rnd - 0.5) * 0.62 + wobble;
	vec2 delta = local - center;
	float d = length(delta);

	float twinkle_speed = mix(0.65, 1.75, rnd.y);
	float phase = time * twinkle_speed + rnd.x * 6.2831853 + rnd.y * 9.42;
	float base_twinkle = 0.18 + 0.82 * pow(0.5 - 0.5 * cos(phase), 2.4);

	float can_flash = step(0.68, fract(rnd.x * 19.7 + rnd.y * 7.3));
	float flash_phase = time * mix(0.28, 0.58, fract(rnd.x * 11.1)) + rnd.y * 23.1;
	float flash = can_flash * pow(max(0.0, sin(flash_phase)), 18.0);

	float r = mix(0.025, 0.068, fract(rnd.x * 13.7)) * (1.0 + flash * 0.65);
	float core = smoothstep(r, r * 0.06, d);
	float halo = smoothstep(r * 2.8, r * 0.15, d) * flash * 0.9;

	float glint = exp(-abs(delta.x) * 70.0) * exp(-abs(delta.y) * 12.0)
	            + exp(-abs(delta.y) * 70.0) * exp(-abs(delta.x) * 12.0);
	float glint_envelope = clamp(smoothstep(0.65, 1.0, base_twinkle) * 0.35 + flash * 2.2, 0.0, 2.5);
	glint *= glint_envelope * smoothstep(0.32, 0.0, d);

	return active * (core * base_twinkle * (1.0 + flash * 3.6) + halo + glint);
}

// Soft out-of-focus bokeh circle with subtle PS3 rim sheen.
float bokeh_layer(vec2 uv, vec2 drift_dir, float grid_scale, float time, float seed_offset) {
	vec2 gv = (uv - drift_dir * time) * grid_scale;
	vec2 cell = floor(gv);
	vec2 local = fract(gv) - 0.5;

	vec2 rnd = hash22(cell + seed_offset);
	float active = step(0.38, rnd.x);
	vec2 center = (rnd - 0.5) * 0.46;
	float d = length(local - center);

	float pulse = 0.55 + 0.45 * sin(time * mix(0.25, 0.65, rnd.y) + rnd.x * 6.2831853);
	float radius = mix(0.11, 0.24, fract(rnd.y * 19.3));
	float disc = smoothstep(radius, radius * 0.35, d);
	float rim = smoothstep(radius, radius * 0.72, d) * (1.0 - smoothstep(radius * 0.72, radius * 0.45, d));
	return active * pulse * (disc * 0.32 + rim * 0.28);
}

void fragment() {
	for (int i = 0; i < 8; i++) {
		if (i >= u_exclude_count) {
			break;
		}
		vec4 ex = u_exclude_rects[i];
		if (UV.x >= ex.x && UV.x <= ex.z && UV.y >= ex.y && UV.y <= ex.w) {
			discard;
		}
	}

	vec2 uv_aspect = vec2(UV.x * u_aspect, UV.y);

	vec3 accum = vec3(0.0);
	float glow = 0.0;

	float g0 = glitter_layer(uv_aspect, vec2(0.011, -0.008), 22.5, TIME, 13.3);
	accum += vec3(0.96, 0.98, 1.0) * g0 * 0.90;
	glow = max(glow, g0 * 0.90);

	if (u_quality_tier >= 1) {
		float b1 = bokeh_layer(uv_aspect, vec2(0.016, -0.011), 11.0, TIME, 41.7);
		accum += vec3(0.86, 0.91, 1.0) * b1 * 0.42;
		glow = max(glow, b1 * 0.42);
	}

	if (u_quality_tier >= 2) {
		float g2 = glitter_layer(uv_aspect, vec2(0.019, -0.013), 15.0, TIME, 79.1);
		accum += vec3(1.0, 0.97, 0.92) * g2 * 1.05;
		glow = max(glow, g2 * 1.05);
	}

	if (u_quality_tier >= 3) {
		float b3 = bokeh_layer(uv_aspect, vec2(0.007, -0.005), 7.0, TIME, 113.9);
		float g3 = glitter_layer(uv_aspect, vec2(0.014, -0.010), 36.0, TIME, 151.4);
		accum += vec3(0.90, 0.95, 1.0) * (b3 * 0.30 + g3 * 0.65);
		glow = max(glow, b3 * 0.30 + g3 * 0.65);
	}

	COLOR = vec4(accum, clamp(glow * u_intensity, 0.0, 1.0));
}
)GD_SHADER";

EditorPs3Overlay::EditorPs3Overlay(bool p_scan_viewports) :
		scan_viewports(p_scan_viewports) {
	set_name("ArchPs3ParticlesOverlay");
	set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	set_z_index(256);
	set_process_mode(Node::PROCESS_MODE_ALWAYS);
	set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);

	ps3_shader.instantiate();
	ps3_shader->set_code(PS3_PARTICLES_SHADER_CODE);

	ps3_material.instantiate();
	ps3_material->set_shader(ps3_shader);
	set_material(ps3_material);
}

void EditorPs3Overlay::attach_to(Control *p_host, bool p_scan_viewports) {
	ERR_FAIL_NULL(p_host);
	if (p_host->get_node_or_null(NodePath("ArchPs3ParticlesOverlay")) != nullptr) {
		return;
	}
	EditorPs3Overlay *overlay = memnew(EditorPs3Overlay(p_scan_viewports));
	p_host->add_child(overlay);
}

void EditorPs3Overlay::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (EditorSettings::get_singleton() && !EditorSettings::get_singleton()->is_connected("settings_changed", callable_mp(this, &EditorPs3Overlay::_sync_settings))) {
				EditorSettings::get_singleton()->connect("settings_changed", callable_mp(this, &EditorPs3Overlay::_sync_settings));
			}
			_sync_settings();
			_sync_layout_and_exclusions();
			set_process(scan_viewports);
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (EditorSettings::get_singleton() && EditorSettings::get_singleton()->is_connected("settings_changed", callable_mp(this, &EditorPs3Overlay::_sync_settings))) {
				EditorSettings::get_singleton()->disconnect("settings_changed", callable_mp(this, &EditorPs3Overlay::_sync_settings));
			}
		} break;

		case NOTIFICATION_RESIZED: {
			_sync_layout_and_exclusions();
		} break;

		case NOTIFICATION_PROCESS: {
			if (!scan_viewports || !is_visible_in_tree()) {
				return;
			}
			sync_accum += get_process_delta_time();
			if (sync_accum >= 0.5) {
				sync_accum = 0.0;
				_sync_layout_and_exclusions();
			}
		} break;
	}
}

void EditorPs3Overlay::_sync_settings() {
	bool enabled = true;
	double intensity = 0.28;
	int quality_tier = 2;

	if (EditorSettings::get_singleton()) {
		if (EditorSettings::get_singleton()->has_setting("interface/editor/ps3_particles_enabled")) {
			enabled = bool(EDITOR_GET("interface/editor/ps3_particles_enabled"));
		}
		if (EditorSettings::get_singleton()->has_setting("interface/editor/ps3_particles_intensity")) {
			intensity = double(EDITOR_GET("interface/editor/ps3_particles_intensity"));
		}
		if (EditorSettings::get_singleton()->has_setting("interface/editor/ps3_particles_quality_tier")) {
			quality_tier = int(EDITOR_GET("interface/editor/ps3_particles_quality_tier"));
		}
	}

	set_visible(enabled);
	if (ps3_material.is_valid()) {
		ps3_material->set_shader_parameter("u_intensity", CLAMP((float)intensity, 0.0f, 1.5f));
		ps3_material->set_shader_parameter("u_quality_tier", CLAMP(quality_tier, 0, 3));
	}
}

void EditorPs3Overlay::_sync_layout_and_exclusions() {
	if (ps3_material.is_null()) {
		return;
	}
	Control *host = Object::cast_to<Control>(get_parent());
	if (host && host->get_child_count() > 0 && get_index() != host->get_child_count() - 1) {
		host->call_deferred(SNAME("move_child"), this, -1);
	}

	Size2 sz = get_size();
	if ((sz.x <= 1.0f || sz.y <= 1.0f) && get_viewport()) {
		sz = get_viewport()->get_visible_rect().size;
	}
	float aspect = sz.y > 1.0f ? CLAMP(sz.x / sz.y, 0.25f, 4.5f) : 1.7778f;
	ps3_material->set_shader_parameter("u_aspect", aspect);

	Array exclude_rects;
	if (scan_viewports && host) {
		Rect2 host_rect(host->get_global_position(), host->get_size().x > 1.0f && host->get_size().y > 1.0f ? host->get_size() : sz);
		_collect_excluded_viewports(host, host_rect, exclude_rects);
	}
	ps3_material->set_shader_parameter("u_exclude_count", exclude_rects.size());
	while (exclude_rects.size() < 8) {
		exclude_rects.push_back(Vector4(0, 0, 0, 0));
	}
	ps3_material->set_shader_parameter("u_exclude_rects", exclude_rects);
}

void EditorPs3Overlay::_collect_excluded_viewports(Node *p_node, const Rect2 &p_host_rect, Array &r_rects) {
	if (r_rects.size() >= 8 || p_host_rect.size.x <= 1.0f || p_host_rect.size.y <= 1.0f) {
		return;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		if (r_rects.size() >= 8) {
			break;
		}
		Node *child = p_node->get_child(i);
		if (child == this || Object::cast_to<Window>(child) != nullptr) {
			continue;
		}
		if (SubViewportContainer *svc = Object::cast_to<SubViewportContainer>(child)) {
			if (svc->is_visible_in_tree()) {
				Rect2 r = svc->get_global_rect();
				if (r.size.x >= 64.0f && r.size.y >= 64.0f) {
					float x0 = CLAMP((r.position.x - p_host_rect.position.x) / p_host_rect.size.x, 0.0f, 1.0f);
					float y0 = CLAMP((r.position.y - p_host_rect.position.y) / p_host_rect.size.y, 0.0f, 1.0f);
					float x1 = CLAMP((r.get_end().x - p_host_rect.position.x) / p_host_rect.size.x, 0.0f, 1.0f);
					float y1 = CLAMP((r.get_end().y - p_host_rect.position.y) / p_host_rect.size.y, 0.0f, 1.0f);
					if (x1 > x0 && y1 > y0) {
						r_rects.push_back(Vector4(x0, y0, x1, y1));
					}
					continue;
				}
			}
		}
		_collect_excluded_viewports(child, p_host_rect, r_rects);
	}
}
