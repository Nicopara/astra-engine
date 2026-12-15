#version 450

layout(set = 0, binding = 0, std140) uniform FrameUniforms {
	mat4 view_proj;
	mat4 inv_view_proj;
	vec4 camera_pos;
	vec4 camera_right;
	vec4 camera_up;
	vec4 instance_xform[3];
	vec4 wind_and_time;
	vec4 delta_and_res;
	vec4 user_params[4];
} u_frame;

layout(set = 0, binding = 1) uniform sampler2D u_scene_depth;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in vec3 v_world_pos;

layout(location = 0) out vec4 out_color;

void main() {
	float r2 = dot(v_uv, v_uv);
	if (r2 >= 1.0 || v_color.a <= 0.001) {
		discard;
	}

	float radial = (1.0 - r2);
	float glow = radial * radial;

	vec2 screen_uv = gl_FragCoord.xy * u_frame.delta_and_res.yz;
	float scene_depth = textureLod(u_scene_depth, screen_uv, 0.0).r;

	// Reverse-Z occlusion & soft depth fade (1.0 = near, 0.0 = far).
	float soft_fade = 1.0;
	if (scene_depth > 0.00001) {
		if (gl_FragCoord.z < scene_depth) {
			discard;
		}
		float fade_dist = max(u_frame.camera_up.w, 0.0);
		if (fade_dist > 0.001) {
			vec2 ndc_xy = screen_uv * 2.0 - 1.0;
			vec4 scene_w = u_frame.inv_view_proj * vec4(ndc_xy, scene_depth, 1.0);
			vec3 scene_pos = scene_w.xyz / max(abs(scene_w.w), 1e-5);
			float world_gap = distance(v_world_pos, scene_pos);
			soft_fade = clamp(world_gap / fade_dist, 0.0, 1.0);
		}
	}

	float alpha = clamp(v_color.a * glow * soft_fade, 0.0, 1.0);
	out_color = vec4(v_color.rgb * glow * soft_fade * v_color.a, alpha);
}
