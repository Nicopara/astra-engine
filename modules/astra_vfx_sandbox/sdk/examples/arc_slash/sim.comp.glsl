#version 450

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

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

layout(set = 1, binding = 0, std430) buffer ParticleBuffer {
	AstraVfxParticle particles[];
} b_particles;

layout(set = 1, binding = 1, std430) buffer IndirectBuffer {
	uint vertex_count;
	uint instance_count;
	uint first_vertex;
	uint first_instance;
} b_indirect;

float hash11(uint n) {
	n = (n << 13u) ^ n;
	n = n * (n * n * 15731u + 789221u) + 1376312589u;
	return float(n & 0x7fffffffu) / float(0x7fffffffu);
}

void main() {
	uint gid = gl_GlobalInvocationID.x;
	uint total = uint(b_particles.particles.length());
	if (gid == 0u) {
		b_indirect.vertex_count = 6u;
		b_indirect.instance_count = total;
		b_indirect.first_vertex = 0u;
		b_indirect.first_instance = 0u;
	}
	if (gid >= total) {
		return;
	}

	float t_norm = float(gid) / float(max(total, 1u));
	float sim_time = u_frame.wind_and_time.w;
	float radius = max(0.1, u_frame.user_params[0].x);
	float speed = max(0.1, u_frame.user_params[0].y);
	float hdr_gain = max(0.1, u_frame.user_params[0].z);

	float cycle = fract(sim_time * speed * 0.45);
	float head_angle = mix(-2.1, 2.1, cycle);
	float trail_span = 1.65;

	AstraVfxParticle p;
	p.seed = gid * 747796405u + 2891336453u;
	float h0 = hash11(p.seed);
	float h1 = hash11(p.seed ^ 0x9e3779b9u);

	if (gid < (total * 3u) / 4u) {
		float ribbon_t = float(gid) / float(max((total * 3u) / 4u, 1u));
		float angle = head_angle - ribbon_t * trail_span;
		float radial_jitter = (h0 - 0.5) * 0.14;
		float r = radius + radial_jitter;
		p.pos = vec3(sin(angle) * r, cos(angle * 0.7) * 0.25 + (h1 - 0.5) * 0.08, cos(angle) * r - radius * 0.4);
		p.vel = vec3(cos(angle), 0.1, -sin(angle)) * speed;
		p.age = ribbon_t;
		p.lifetime = 1.0;
		float fade = smoothstep(1.0, 0.05, ribbon_t) * smoothstep(0.0, 0.12, cycle) * smoothstep(1.0, 0.82, cycle);
		vec3 core_col = u_frame.user_params[1].rgb;
		vec3 edge_col = u_frame.user_params[2].rgb;
		vec3 col = mix(core_col, edge_col, ribbon_t) * hdr_gain;
		p.color = vec4(col, fade * 0.9);
		p.size = mix(u_frame.user_params[3].y, u_frame.user_params[3].x, ribbon_t);
		p.rotation = angle;
		p.alive = (fade > 0.01) ? 1u : 0u;
	} else {
		float spark_t = fract(cycle * 1.4 + h0);
		float angle = head_angle - h1 * trail_span * 0.75;
		float r = radius + spark_t * (0.4 + h0 * 0.6);
		p.pos = vec3(sin(angle) * r, (h1 - 0.5) * 0.45 + spark_t * 0.35, cos(angle) * r - radius * 0.4);
		p.pos += u_frame.wind_and_time.xyz * (spark_t * 0.12);
		p.vel = vec3(0.0);
		p.age = spark_t;
		p.lifetime = 1.0;
		float fade = (1.0 - spark_t) * (1.0 - spark_t);
		p.color = vec4(u_frame.user_params[2].rgb * hdr_gain * 1.35, fade);
		p.size = u_frame.user_params[3].x * (1.0 - 0.5 * spark_t);
		p.rotation = h0 * 6.28318;
		p.alive = (fade > 0.02) ? 1u : 0u;
	}

	b_particles.particles[gid] = p;
}
