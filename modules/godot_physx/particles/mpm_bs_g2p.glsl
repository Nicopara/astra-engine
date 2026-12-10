#[compute]
#version 450

#include "mpm_block_inc.glsl"

layout(local_size_x = GROUP) in;

void main() {
	uint id = gl_GlobalInvocationID.x;
	if (id >= uint(PCOUNT)) {
		return;
	}
	if (particles[id].f0.w <= 0.5) {
		return; // absorbed / inactive
	}

	Particle p = particles[id];
	vec3 x = p.x_d.xyz;

	ivec3 base;
	vec3 fx;
	grid_local(x, base, fx);
	vec3 wx = bspline(fx.x), wy = bspline(fx.y), wz = bspline(fx.z);

	ivec3 base_bc = base >> 2;
	int bs[8];
	resolve_blocks(base_bc, (base + 2) >> 2, bs);

	vec3 new_v = vec3(0.0);
	mat3 new_C = mat3(0.0);
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++) {
			for (int k = 0; k < 3; k++) {
				ivec3 node = base + ivec3(i, j, k);
				int idx = cell_slot(node, base_bc, bs);
				if (idx < 0) {
					continue;
				}
				float w = wx[i] * wy[j] * wz[k];
				vec3 gv = grid_v[idx].xyz;
				vec3 dpos = (ORIGIN + vec3(node) * DX) - x;
				new_v += w * gv;
				new_C += (4.0 / (DX * DX)) * w * outerProduct(gv, dpos);
			}
		}
	}

	new_v *= clamp(1.0 - 0.15 * DT, 0.985, 1.0);

	float sp = length(new_v);
	if (sp > 35.0) {
		new_v *= 35.0 / sp;
	}

	// Blob attractors: pull droplets onto the nearest blob's inner shell and
	// carry them along its velocity. Inactive (count 0) costs one branch.
	if (blob_meta.x > 0) {
		int best_i = -1;
		float best_d = 1e20;
		int blob_n = min(blob_meta.x, MAX_BLOB_ATTRACTORS);
		for (int bi = 0; bi < blob_n; bi++) {
			float d = length(x - blob_centers[bi].xyz) / max(blob_centers[bi].w, 0.15);
			if (d < best_d) {
				best_d = d;
				best_i = bi;
			}
		}
		if (best_i >= 0) {
			vec3 center = blob_centers[best_i].xyz;
			float radius = max(blob_centers[best_i].w, 0.15);
			vec3 target_vel = blob_vels[best_i].xyz;
			float pull = max(blob_vels[best_i].w, 0.0);
			vec3 to_c = center - x;
			float dist = length(to_c);
			vec3 dir_in = dist > 1e-5 ? to_c / dist : vec3(0.0);
			float target_r = radius * 0.62;

			// Cohesive shell: strong inward spring outside target_r, mild outward
			// bounce toward the core so the volume cannot collapse to a point.
			if (dist > target_r) {
				float over = min((dist - target_r) / max(radius, 1e-3), 4.0);
				new_v += dir_in * (over * pull * DT * 12.0);
			} else if (dist < radius * 0.28) {
				float under = 1.0 - dist / max(radius * 0.28, 1e-3);
				new_v -= dir_in * (under * pull * DT * 4.0);
			}

			// Viscoelastic matching: relax toward the blob's carried velocity.
			new_v += (target_vel - new_v) * clamp(DT * pull, 0.0, 1.0);

			// Stray droplet ripped far off the blob: tether it back so split and
			// merge filaments stay crisp instead of spraying away.
			if (dist > max(radius * 3.6, 4.5)) {
				vec3 home = center + normalize(-to_c) * radius * 0.85;
				new_v += (home - x) * clamp(DT * pull * 2.0, 0.0, 0.5);
				x = mix(x, home, clamp(DT * pull, 0.0, 0.1));
			}
		}
	}

	x += DT * new_v;

	for (int ci = 0; ci < NCOL; ci++) {
		float sd = collider_sdf(ci, x);
		if (sd < 0.0) {
			vec3 nh = collider_normal(ci, x);
			x += nh * (-sd + 1e-4);
			float vn = dot(new_v - colliders[ci].c2.xyz, nh);
			if (vn < 0.0) {
				new_v -= vn * nh;
			}
		}
	}

	float age = p.f1.w + DT;
	float settled = p.f2.w;

	float groundY;
	float waterY;
	vec2 slopeXZ;
	if (sample_absorb_field(x.xz, groundY, waterY, slopeXZ)) {
		vec2 gp = (x.xz - absorb_meta0.xy) / max(absorb_meta0.z, 0.05);
		ivec2 acell = ivec2(clamp(ivec2(round(gp)), ivec2(0), ivec2(absorb_dims.x - 1, absorb_dims.y - 1)));

		// Trigger A: reached a pool surface -> the droplet merges into it.
		if (waterY > -1e9 && x.y <= waterY + max(absorb_meta1.x, abs(new_v.y) * DT * 1.5)) {
			record_absorb(acell, uint(absorb_dims.x), uint(absorb_dims.y), waterY, new_v, 1u);
			particles[id].f0.w = 0.0;
			particles[id].v = vec4(0.0);
			particles[id].x_d = vec4(x.x, waterY, x.z, 0.0);
			particles[id].c0 = vec4(0.0);
			particles[id].c1 = vec4(0.0);
			particles[id].c2 = vec4(0.0);
			return;
		}

		// Terrain floor: keep the droplet on the surface, removing the incoming
		// normal velocity with a small restitution-free bounce.
		if (x.y < groundY + 0.03) {
			x.y = groundY + 0.03;
			vec3 nh = normalize(vec3(-slopeXZ.x, 1.0, -slopeXZ.y));
			float vn = dot(new_v, nh);
			if (vn < 0.0) {
				new_v -= vn * 1.15 * nh;
			}
		}

		// Trigger B: resting slow on dry ground -> settle out after a delay.
		if (x.y <= groundY + absorb_meta1.w && age >= 0.35) {
			if (length(new_v) < absorb_meta1.y) {
				settled += DT;
			} else {
				settled = 0.0;
			}
			if (settled >= absorb_meta1.z) {
				record_absorb(acell, uint(absorb_dims.x), uint(absorb_dims.y), groundY, new_v, 2u);
				particles[id].f0.w = 0.0;
				particles[id].v = vec4(0.0);
				particles[id].x_d = vec4(x.x, groundY, x.z, 0.0);
				particles[id].c0 = vec4(0.0);
				particles[id].c1 = vec4(0.0);
				particles[id].c2 = vec4(0.0);
				return;
			}
		} else {
			settled = 0.0;
		}
	} else {
		// Boundless: implicit floor at the anchor (matches the grid BC), no walls.
		float floor_y = ORIGIN.y + DX * 1.5;
		if (x.y < floor_y) {
			x.y = floor_y;
			new_v.y *= -0.2;
		}
	}

	// Sanitize a diverged particle and keep it inside the packed-key range
	// (+-500 blocks = +-2000 cells) so a runaway can't wrap a key onto occupied
	// space far away.
	vec3 far = vec3(1950.0) * DX;
	if (!all(equal(x, x)) || any(greaterThan(abs(x - ORIGIN), far))) {
		x = clamp(x, ORIGIN - far, ORIGIN + far);
		if (!all(equal(x, x))) {
			x = ORIGIN;
		}
		new_v = vec3(0.0);
	}

	particles[id].x_d = vec4(x, p.x_d.w);
	particles[id].v = vec4(new_v, 0.0);
	particles[id].c0 = vec4(new_C[0], 0.0);
	particles[id].c1 = vec4(new_C[1], 0.0);
	particles[id].c2 = vec4(new_C[2], 0.0);
	particles[id].f0.w = 1.0; // still alive
	particles[id].f1.w = age;
	particles[id].f2.w = settled;
}
