#[compute]
#version 450

// Shifts the 2D ripple state grid by integer cells (shift_x, shift_z) during
// sliding-window / floating-origin recentering so wakes and ripples survive
// movement cleanly without blowing away GPU memory or stalling on CPU readback.

layout(local_size_x = 8, local_size_y = 8) in;

layout(set = 0, binding = 0, std140) uniform Params {
	ivec4 info; // x = n, y = shift_x, z = shift_z, w = floatBitsToInt(water_level)
};
layout(set = 0, binding = 1, std430) restrict readonly buffer StateIn {
	vec4 state_in[];
};
layout(set = 0, binding = 2, std430) restrict writeonly buffer StateOut {
	vec4 state_out[];
};
layout(set = 0, binding = 3, std430) restrict writeonly buffer HeightOut {
	float height_out[];
};

void main() {
	ivec2 c = ivec2(gl_GlobalInvocationID.xy);
	int n = info.x;
	if (c.x >= n || c.y >= n) {
		return;
	}
	int sx = c.x + info.y;
	int sz = c.y + info.z;
	float water_level = intBitsToFloat(info.w);
	int dst_idx = c.y * n + c.x;
	if (sx >= 0 && sx < n && sz >= 0 && sz < n) {
		vec4 v = state_in[sz * n + sx];
		state_out[dst_idx] = v;
		height_out[dst_idx] = water_level + v.x;
	} else {
		state_out[dst_idx] = vec4(0.0);
		height_out[dst_idx] = water_level;
	}
}
