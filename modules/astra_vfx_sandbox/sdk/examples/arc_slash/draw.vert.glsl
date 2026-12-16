#version 450

struct AstraVfxParticle {
	vec3 pos;
	float age;
	vec3 vel;
	float lifetime;
	vec4 color;
	float size;
	float rotation;
	uint alive;
	uint seed;
};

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

layout(set = 1, binding = 0, std430) readonly buffer ParticleBuffer {
	AstraVfxParticle particles[];
} b_particles;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out vec3 v_world_pos;

const vec2 QUAD_OFFSETS[6] = vec2[](
	vec2(-1.0, -1.0),
	vec2( 1.0, -1.0),
	vec2( 1.0,  1.0),
	vec2(-1.0, -1.0),
	vec2( 1.0,  1.0),
	vec2(-1.0,  1.0)
);

void main() {
	AstraVfxParticle p = b_particles.particles[gl_InstanceIndex];
	if (p.alive == 0u || p.size <= 0.0) {
		gl_Position = vec4(0.0, 0.0, -2.0, 1.0);
		v_uv = vec2(0.0);
		v_color = vec4(0.0);
		v_world_pos = vec3(0.0);
		return;
	}

	vec2 q = QUAD_OFFSETS[gl_VertexIndex % 6];
	float c = cos(p.rotation);
	float s = sin(p.rotation);
	vec2 rq = vec2(q.x * c - q.y * s, q.x * s + q.y * c);

	vec4 lp = vec4(p.pos, 1.0);
	vec3 world_center = vec3(
		dot(u_frame.instance_xform[0], lp),
		dot(u_frame.instance_xform[1], lp),
		dot(u_frame.instance_xform[2], lp)
	);

	vec3 world_pos = world_center + (u_frame.camera_right.xyz * rq.x + u_frame.camera_up.xyz * rq.y) * p.size;
	gl_Position = u_frame.view_proj * vec4(world_pos, 1.0);
	v_uv = q;
	v_color = p.color;
	v_world_pos = world_pos;
}
