#include "astra_animation_abi.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

static inline AstraAnimationQuaternion abp_q_norm(AstraAnimationQuaternion q) {
	float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
	if (l < 1e-6f) return { 0.0f, 0.0f, 0.0f, 1.0f };
	return { q.x / l, q.y / l, q.z / l, q.w / l };
}

static inline AstraAnimationQuaternion abp_q_nlerp(AstraAnimationQuaternion a, AstraAnimationQuaternion b, float t) {
	a = abp_q_norm(a);
	b = abp_q_norm(b);
	float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
	if (dot < 0.0f) {
		b = { -b.x, -b.y, -b.z, -b.w };
	}
	return abp_q_norm({
		a.x + (b.x - a.x) * t,
		a.y + (b.y - a.y) * t,
		a.z + (b.z - a.z) * t,
		a.w + (b.w - a.w) * t
	});
}

} // namespace

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_blend_poses(
		const AstraAnimationVector3 *pos_a,
		const AstraAnimationQuaternion *rot_a,
		const AstraAnimationVector3 *pos_b,
		const AstraAnimationQuaternion *rot_b,
		float alpha,
		int32_t bone_count,
		AstraAnimationVector3 *out_pos,
		AstraAnimationQuaternion *out_rot) {
	if (!pos_a || !rot_a || !pos_b || !rot_b || !out_pos || !out_rot || bone_count <= 0) return;
	float t = std::clamp(alpha, 0.0f, 1.0f);
	for (int32_t i = 0; i < bone_count; ++i) {
		out_pos[i] = {
			pos_a[i].x + (pos_b[i].x - pos_a[i].x) * t,
			pos_a[i].y + (pos_b[i].y - pos_a[i].y) * t,
			pos_a[i].z + (pos_b[i].z - pos_a[i].z) * t
		};
		out_rot[i] = abp_q_nlerp(rot_a[i], rot_b[i], t);
	}
}

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_layered_blend_per_bone(
		const AstraAnimationVector3 *base_pos,
		const AstraAnimationQuaternion *base_rot,
		const AstraAnimationVector3 *overlay_pos,
		const AstraAnimationQuaternion *overlay_rot,
		const float *bone_weights,
		int32_t bone_count,
		AstraAnimationVector3 *out_pos,
		AstraAnimationQuaternion *out_rot) {
	if (!base_pos || !base_rot || !overlay_pos || !overlay_rot || !bone_weights || !out_pos || !out_rot || bone_count <= 0) return;
	for (int32_t i = 0; i < bone_count; ++i) {
		float w = std::clamp(bone_weights[i], 0.0f, 1.0f);
		out_pos[i] = {
			base_pos[i].x + (overlay_pos[i].x - base_pos[i].x) * w,
			base_pos[i].y + (overlay_pos[i].y - base_pos[i].y) * w,
			base_pos[i].z + (overlay_pos[i].z - base_pos[i].z) * w
		};
		out_rot[i] = abp_q_nlerp(base_rot[i], overlay_rot[i], w);
	}
}

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_eval_blendspace_2d(
		const float *sample_x,
		const float *sample_y,
		int32_t sample_count,
		float target_x,
		float target_y,
		float *out_weights) {
	if (!sample_x || !sample_y || !out_weights || sample_count <= 0) return;

	float sum = 0.0f;
	for (int32_t i = 0; i < sample_count; ++i) {
		float dx = sample_x[i] - target_x;
		float dy = sample_y[i] - target_y;
		float d2 = dx * dx + dy * dy;
		if (d2 < 1e-6f) {
			for (int32_t j = 0; j < sample_count; ++j) out_weights[j] = (j == i) ? 1.0f : 0.0f;
			return;
		}
		float w = 1.0f / (d2 + 1e-4f);
		out_weights[i] = w;
		sum += w;
	}

	if (sum > 1e-6f) {
		float inv = 1.0f / sum;
		for (int32_t i = 0; i < sample_count; ++i) out_weights[i] *= inv;
	}
}
