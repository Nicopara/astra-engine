#[compute]
#version 450

#include "mpm_fluid_inc.glsl"

layout(local_size_x = GROUP) in;

// Pack particle transforms (plus optional INSTANCE_CUSTOM damage/plasticity data)
// straight into the MultiMesh instance buffer on the GPU (12 or 16 floats / instance)
// so the render path never round-trips through the CPU.
void main() {
	uint id = gl_GlobalInvocationID.x;
	if (id >= uint(PCOUNT)) {
		return;
	}
	Particle p = particles[id];
	vec3 x = p.x_d.xyz;
	int rflags = DMM_RENDER_FLAGS;
	bool use_rot = (rflags & 1) != 0;
	bool use_custom = (rflags & 2) != 0;
	uint stride = use_custom ? 16u : 12u;
	uint o = id * stride;

	if (use_rot) {
		mat3 F = mat3(p.f0.xyz, p.f1.xyz, p.f2.xyz);
		mat3 R = dmm_polar_rotation(F);
		// Godot MultiMesh TRANSFORM_3D is row-major (R[col][row]).
		mm[o + 0] = R[0][0];
		mm[o + 1] = R[1][0];
		mm[o + 2] = R[2][0];
		mm[o + 3] = x.x;
		mm[o + 4] = R[0][1];
		mm[o + 5] = R[1][1];
		mm[o + 6] = R[2][1];
		mm[o + 7] = x.y;
		mm[o + 8] = R[0][2];
		mm[o + 9] = R[1][2];
		mm[o + 10] = R[2][2];
		mm[o + 11] = x.z;
	} else {
		mm[o + 0] = 1.0;
		mm[o + 1] = 0.0;
		mm[o + 2] = 0.0;
		mm[o + 3] = x.x;
		mm[o + 4] = 0.0;
		mm[o + 5] = 1.0;
		mm[o + 6] = 0.0;
		mm[o + 7] = x.y;
		mm[o + 8] = 0.0;
		mm[o + 9] = 0.0;
		mm[o + 10] = 1.0;
		mm[o + 11] = x.z;
	}

	if (use_custom) {
		float rho = max(p.x_d.w, 1e-4);
		float J_est = clamp(RHO0 / rho, 0.1, 4.0);
		mm[o + 12] = p.v.w; // primary damage (d or d_perp)
		mm[o + 13] = p.c0.w; // metal plastic strain alpha_p or wood fiber damage d_par
		mm[o + 14] = clamp(J_est - 1.0, -1.0, 1.0); // volumetric change
		mm[o + 15] = p.c2.w; // fracture event tag
	}
}
