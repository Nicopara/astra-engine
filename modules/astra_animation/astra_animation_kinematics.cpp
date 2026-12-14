#include "astra_animation_abi.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace {

struct PoseBufferEntry {
	std::vector<AstraAnimationVector3> positions;
	std::vector<AstraAnimationQuaternion> rotations;
};

static std::mutex g_pose_mutex;
static std::unordered_map<uint64_t, PoseBufferEntry> g_pose_buffers;

static inline AstraAnimationVector3 v_add(AstraAnimationVector3 a, AstraAnimationVector3 b) {
	return { a.x + b.x, a.y + b.y, a.z + b.z };
}

static inline AstraAnimationVector3 v_sub(AstraAnimationVector3 a, AstraAnimationVector3 b) {
	return { a.x - b.x, a.y - b.y, a.z - b.z };
}

static inline AstraAnimationVector3 v_mul(AstraAnimationVector3 a, float s) {
	return { a.x * s, a.y * s, a.z * s };
}

static inline float v_dot(AstraAnimationVector3 a, AstraAnimationVector3 b) {
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline float v_len(AstraAnimationVector3 a) {
	return std::sqrt(v_dot(a, a));
}

static inline AstraAnimationVector3 v_norm(AstraAnimationVector3 a) {
	float l = v_len(a);
	if (l < 1e-6f) return { 0.0f, 1.0f, 0.0f };
	return { a.x / l, a.y / l, a.z / l };
}

static inline AstraAnimationVector3 v_cross(AstraAnimationVector3 a, AstraAnimationVector3 b) {
	return {
		a.y * b.z - a.z * b.y,
		a.z * b.x - a.x * b.z,
		a.x * b.y - a.y * b.x
	};
}

static inline AstraAnimationQuaternion q_norm(AstraAnimationQuaternion q) {
	float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
	if (l < 1e-6f) return { 0.0f, 0.0f, 0.0f, 1.0f };
	return { q.x / l, q.y / l, q.z / l, q.w / l };
}

static inline AstraAnimationQuaternion q_conj(AstraAnimationQuaternion q) {
	return { -q.x, -q.y, -q.z, q.w };
}

static inline AstraAnimationQuaternion q_mul(AstraAnimationQuaternion a, AstraAnimationQuaternion b) {
	return {
		a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
		a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
		a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
		a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
	};
}

static inline AstraAnimationVector3 q_rotate(AstraAnimationQuaternion q, AstraAnimationVector3 v) {
	AstraAnimationVector3 qv{ q.x, q.y, q.z };
	AstraAnimationVector3 t = v_mul(v_cross(qv, v), 2.0f);
	return v_add(v_add(v, v_mul(t, q.w)), v_cross(qv, t));
}

} // namespace

ASTRA_ANIMATION_API int32_t ASTRA_ANIMATION_CALL astra_animation_publish_pose_buffer(
		uint64_t actor_id,
		const AstraAnimationVector3 *positions,
		const AstraAnimationQuaternion *rotations,
		int32_t bone_count) {
	if (actor_id == 0 || !positions || !rotations || bone_count <= 0) {
		return ASTRA_ANIMATION_INVALID_ARGUMENT;
	}
	std::lock_guard<std::mutex> lock(g_pose_mutex);
	auto &entry = g_pose_buffers[actor_id];
	entry.positions.assign(positions, positions + bone_count);
	entry.rotations.assign(rotations, rotations + bone_count);
	return bone_count;
}

ASTRA_ANIMATION_API int32_t ASTRA_ANIMATION_CALL astra_animation_read_pose_buffer(
		uint64_t actor_id,
		AstraAnimationVector3 *out_positions,
		AstraAnimationQuaternion *out_rotations,
		int32_t max_bones) {
	if (actor_id == 0 || !out_positions || !out_rotations || max_bones <= 0) {
		return 0;
	}
	std::lock_guard<std::mutex> lock(g_pose_mutex);
	auto it = g_pose_buffers.find(actor_id);
	if (it == g_pose_buffers.end()) {
		return 0;
	}
	int32_t count = std::min(max_bones, (int32_t)it->second.positions.size());
	for (int32_t i = 0; i < count; ++i) {
		out_positions[i] = it->second.positions[(size_t)i];
		out_rotations[i] = it->second.rotations[(size_t)i];
	}
	return count;
}

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_clear_pose_buffers(void) {
	std::lock_guard<std::mutex> lock(g_pose_mutex);
	g_pose_buffers.clear();
}

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_solve_spring_chain(
		AstraSpringNodeState *nodes,
		int32_t count,
		const AstraAnimationVector3 *root_pos,
		const AstraAnimationQuaternion *root_rot,
		float dt,
		const AstraAnimationVector3 *wind_accel) {
	if (!nodes || count <= 0 || !root_pos || !root_rot || dt <= 1e-5f) return;

	float clamped_dt = std::min(dt, 0.05f);
	AstraAnimationVector3 wind = wind_accel ? *wind_accel : AstraAnimationVector3{ 0, 0, 0 };
	AstraAnimationQuaternion q_root = q_norm(*root_rot);

	nodes[0].pos = *root_pos;
	nodes[0].prev_pos = *root_pos;

	for (int32_t i = 1; i < count; ++i) {
		AstraSpringNodeState &n = nodes[i];
		AstraAnimationVector3 parent_pos = nodes[i - 1].pos;

		AstraAnimationVector3 vel = v_mul(v_sub(n.pos, n.prev_pos), std::clamp(1.0f - n.damping * clamped_dt, 0.0f, 1.0f));
		n.prev_pos = n.pos;

		AstraAnimationVector3 target_dir = v_norm(q_rotate(q_root, n.rest_local_dir));
		AstraAnimationVector3 rest_pos = v_add(parent_pos, v_mul(target_dir, std::max(0.01f, n.length)));

		AstraAnimationVector3 spring_force = v_mul(v_sub(rest_pos, n.pos), std::max(0.0f, n.stiffness));
		AstraAnimationVector3 gravity{ 0.0f, -9.81f * n.gravity_scale, 0.0f };
		AstraAnimationVector3 total_accel = v_add(v_add(spring_force, gravity), wind);

		AstraAnimationVector3 next_pos = v_add(v_add(n.pos, vel), v_mul(total_accel, clamped_dt * clamped_dt));
		// Enforce inextensible bone length constraint
		AstraAnimationVector3 dir = v_norm(v_sub(next_pos, parent_pos));
		n.pos = v_add(parent_pos, v_mul(dir, std::max(0.01f, n.length)));
	}
}

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_solve_twist_bones(
		const AstraAnimationQuaternion *source_rots,
		const float *weights,
		int32_t count,
		AstraAnimationQuaternion *out_twist_rots) {
	if (!source_rots || !weights || !out_twist_rots || count <= 0) return;
	for (int32_t i = 0; i < count; ++i) {
		AstraAnimationQuaternion q = q_norm(source_rots[i]);
		// Extract twist around local Y axis (common humanoid limb twist axis)
		AstraAnimationQuaternion twist = q_norm({ 0.0f, q.y, 0.0f, q.w });
		float w = std::clamp(weights[i], 0.0f, 1.0f);
		// Nlerp between identity and twist
		AstraAnimationQuaternion id{ 0, 0, 0, 1 };
		if (twist.w < 0.0f) {
			twist = { -twist.x, -twist.y, -twist.z, -twist.w };
		}
		out_twist_rots[i] = q_norm({
			id.x + (twist.x - id.x) * w,
			id.y + (twist.y - id.y) * w,
			id.z + (twist.z - id.z) * w,
			id.w + (twist.w - id.w) * w
		});
	}
}

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_retarget_fk(
		const AstraAnimationQuaternion *src_local_rots,
		const AstraAnimationQuaternion *src_rest_rots,
		const AstraAnimationQuaternion *dst_rest_rots,
		const int32_t *dst_to_src_map,
		int32_t dst_count,
		int32_t src_count,
		AstraAnimationQuaternion *out_dst_rots) {
	if (!src_local_rots || !src_rest_rots || !dst_rest_rots || !dst_to_src_map || !out_dst_rots) return;
	for (int32_t d = 0; d < dst_count; ++d) {
		int32_t s = dst_to_src_map[d];
		if (s < 0 || s >= src_count) {
			out_dst_rots[d] = q_norm(dst_rest_rots[d]);
			continue;
		}
		// Delta from source rest pose applied onto destination rest pose
		AstraAnimationQuaternion q_src = q_norm(src_local_rots[s]);
		AstraAnimationQuaternion q_src_rest = q_norm(src_rest_rots[s]);
		AstraAnimationQuaternion q_dst_rest = q_norm(dst_rest_rots[d]);
		AstraAnimationQuaternion delta = q_mul(q_src, q_conj(q_src_rest));
		out_dst_rots[d] = q_norm(q_mul(delta, q_dst_rest));
	}
}

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_solve_two_bone_ik(
		const AstraAnimationVector3 *root_pos,
		const AstraAnimationVector3 *mid_pos,
		const AstraAnimationVector3 *end_pos,
		const AstraAnimationVector3 *target_pos,
		const AstraAnimationVector3 *pole_pos,
		AstraAnimationVector3 *out_mid_pos,
		AstraAnimationVector3 *out_end_pos) {
	if (!root_pos || !mid_pos || !end_pos || !target_pos || !pole_pos || !out_mid_pos || !out_end_pos) return;

	float l1 = std::max(0.01f, v_len(v_sub(*mid_pos, *root_pos)));
	float l2 = std::max(0.01f, v_len(v_sub(*end_pos, *mid_pos)));

	AstraAnimationVector3 to_target = v_sub(*target_pos, *root_pos);
	float dist = v_len(to_target);
	float max_reach = (l1 + l2) * 0.999f;
	float min_reach = std::abs(l1 - l2) + 0.001f;
	float clamped_dist = std::clamp(dist, min_reach, max_reach);

	AstraAnimationVector3 fwd = v_norm(to_target);
	AstraAnimationVector3 final_end = v_add(*root_pos, v_mul(fwd, clamped_dist));

	float cos_a = std::clamp((l1 * l1 + clamped_dist * clamped_dist - l2 * l2) / (2.0f * l1 * clamped_dist), -1.0f, 1.0f);
	float sin_a = std::sqrt(std::max(0.0f, 1.0f - cos_a * cos_a));

	AstraAnimationVector3 to_pole = v_sub(*pole_pos, *root_pos);
	AstraAnimationVector3 bend_dir = v_sub(to_pole, v_mul(fwd, v_dot(to_pole, fwd)));
	if (v_len(bend_dir) < 1e-4f) {
		bend_dir = v_cross(fwd, { 1.0f, 0.0f, 0.0f });
		if (v_len(bend_dir) < 1e-4f) bend_dir = v_cross(fwd, { 0.0f, 1.0f, 0.0f });
	}
	bend_dir = v_norm(bend_dir);

	*out_mid_pos = v_add(*root_pos, v_add(v_mul(fwd, l1 * cos_a), v_mul(bend_dir, l1 * sin_a)));
	*out_end_pos = final_end;
}

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_solve_traversal_kinematics(
		const AstraTraversalKinematicsInput *input,
		AstraTraversalKinematicsOutput *output) {
	if (!input || !output) return;

	float speed = std::sqrt(input->vel_x * input->vel_x + input->vel_y * input->vel_y + input->vel_z * input->vel_z);
	float horiz_speed = std::sqrt(input->vel_x * input->vel_x + input->vel_z * input->vel_z);

	// Default locomotion kinematics + active ragdoll blend
	float pelvis_y = 0.0f;
	float pitch = std::clamp(horiz_speed * 0.025f, 0.0f, 0.25f);
	float roll = 0.0f;
	float stiff = 1.0f;
	float damp = 1.0f;
	float imp_gain = 1.0f;

	switch (input->mode) {
		case 1: // LedgeMantle
			pelvis_y = std::clamp(input->ledge_height_m * 0.25f, 0.0f, 0.45f);
			pitch = 0.35f;
			stiff = 1.25f;
			damp = 1.15f;
			imp_gain = 0.6f;
			break;
		case 2: // WallKick
			pitch = -0.22f;
			roll = 0.18f;
			stiff = 1.10f;
			imp_gain = 0.85f;
			break;
		case 3: // SlideRoll
			pelvis_y = -0.55f;
			pitch = -0.45f;
			stiff = 0.85f;
			damp = 0.90f;
			imp_gain = 0.75f;
			break;
		case 4: // Shootdodge (Max Payne dive)
			pelvis_y = -0.35f;
			pitch = 0.85f;
			stiff = 0.55f; // Looser active ragdoll during mid-air dive
			damp = 0.70f;
			imp_gain = 1.35f;
			break;
		case 5: // AnthemFlight
			pitch = std::clamp(speed * 0.045f, 0.25f, 1.35f);
			stiff = 1.20f;
			damp = 1.10f;
			imp_gain = 0.50f;
			break;
		default: // 0=Locomotion
			break;
	}

	output->pelvis_offset_y = pelvis_y;
	output->spine_pitch_rad = pitch;
	output->spine_roll_rad = roll;
	output->active_ragdoll_stiffness_scale = stiff;
	output->active_ragdoll_damping_scale = damp;
	output->hit_impulse_gain = imp_gain;
}
