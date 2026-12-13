#include "astra_active_ragdoll_abi.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kScaleLimit = 8.0f;
// A joint axis is braked once it comes within this distance, in radians, of the
// limit it is moving toward. The brake rises linearly to full strength at the limit.
constexpr float kBrakeRange = 0.25f;
// Approach speed, in radians per second, at which the brake reaches its full torque.
constexpr float kBrakeReferenceSpeed = 2.0f;

bool all_finite(const float *values, int count) {
	for (int i = 0; i < count; i++) {
		if (!std::isfinite(values[i])) {
			return false;
		}
	}
	return true;
}

// Normalises a quaternion. Returns false when its length is too small to define a
// rotation or when any component is not finite.
bool normalize_rotation(const float q[4], float out[4]) {
	const float length_squared = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
	if (!std::isfinite(length_squared) || length_squared < 1e-12f) {
		return false;
	}
	const float inverse = 1.0f / std::sqrt(length_squared);
	for (int i = 0; i < 4; i++) {
		out[i] = q[i] * inverse;
	}
	return true;
}

// Approximate joint coordinate of one axis, in radians, from a rotation expressed
// as twist about X followed by a swing. Good enough to tell how close a joint is
// to a limit; the physics solver owns the exact geometry.
float axis_coordinate(const float q[4], int axis) {
	const float sin_half = std::sqrt(q[1] * q[1] + q[2] * q[2]);
	if (axis == 0) {
		return 2.0f * std::atan2(q[0], q[3]);
	}
	if (sin_half < 1e-6f) {
		return 0.0f;
	}
	const float angle = 2.0f * std::atan2(sin_half, q[3]);
	return angle * q[axis] / sin_half;
}

// Brake torque for one axis: zero unless the axis is moving toward a limit that
// is within braking range, then opposing the motion, stronger the closer it gets.
float axis_brake(float position, float velocity, float lower, float upper, float torque_limit) {
	if (!(upper - lower > 0.008f) || !std::isfinite(position) || std::abs(velocity) < 1e-4f) {
		return 0.0f;
	}
	const float distance = velocity > 0.0f ? upper - position : position - lower;
	if (!(distance >= 0.0f) || distance >= kBrakeRange) {
		return 0.0f;
	}
	const float urgency = 1.0f - distance / kBrakeRange;
	const float speed = std::min(std::abs(velocity) / kBrakeReferenceSpeed, 2.0f);
	const float torque = std::min(torque_limit * urgency * speed, torque_limit * 2.0f);
	return velocity > 0.0f ? -torque : torque;
}

} // namespace

uint32_t astra_active_ragdoll_abi_version() {
	return 1;
}

int32_t astra_active_ragdoll_actuate(
		const AstraActiveRagdollJointDesc *joints,
		const int32_t *ids,
		const AstraActiveRagdollJointState *states,
		const AstraActiveRagdollCommand *commands,
		int32_t count,
		AstraActiveRagdollDrive *out_drives,
		float *out_brake_torque) {
	if (joints == nullptr || ids == nullptr || states == nullptr || out_drives == nullptr || out_brake_torque == nullptr || count < 0) {
		return 1;
	}

	int32_t result = 0;
	for (int32_t i = 0; i < count; i++) {
		const AstraActiveRagdollJointDesc &desc = joints[i];
		AstraActiveRagdollDrive &drive = out_drives[i];
		float *brake = out_brake_torque + i * 3;
		brake[0] = brake[1] = brake[2] = 0.0f;

		float target[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		float stiffness_scale = 1.0f;
		float damping_scale = 1.0f;
		if (commands != nullptr && normalize_rotation(commands[i].target_rotation, target)) {
			// Take the short way round: a drive target and its negation are the
			// same rotation, but solvers behave better with a positive w.
			if (target[3] < 0.0f) {
				for (float &value : target) {
					value = -value;
				}
			}
			stiffness_scale = commands[i].stiffness_scale;
			damping_scale = commands[i].damping_scale;
		}

		const float values[5] = { desc.stiffness, desc.damping, desc.torque_limit, stiffness_scale, damping_scale };
		if (!all_finite(values, 5) || !all_finite(desc.lower_limit, 3) || !all_finite(desc.upper_limit, 3)) {
			drive = {};
			result = 2;
			continue;
		}

		drive.joint = ids[i];
		drive.enabled = 1;
		for (int c = 0; c < 4; c++) {
			drive.target_rotation[c] = target[c];
		}
		drive.stiffness = std::max(0.0f, desc.stiffness * std::clamp(stiffness_scale, 0.0f, kScaleLimit));
		drive.damping = std::max(0.0f, desc.damping * std::clamp(damping_scale, 0.0f, kScaleLimit));
		drive.torque_limit = std::max(0.0f, desc.torque_limit);

		float rotation[4];
		const float *velocity = states[i].angular_velocity;
		if (!normalize_rotation(states[i].rotation, rotation) || !all_finite(velocity, 3)) {
			result = 2;
			continue;
		}
		for (int axis = 0; axis < 3; axis++) {
			brake[axis] = axis_brake(axis_coordinate(rotation, axis), velocity[axis],
					desc.lower_limit[axis], desc.upper_limit[axis], drive.torque_limit);
		}
	}
	return result;
}

namespace {

// Rotates a vector by a unit quaternion.
void rotate_vector(const float q[4], const float v[3], float out[3]) {
	const float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
	const float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
	const float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
	out[0] = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
	out[1] = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
	out[2] = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
}

float clamp_magnitude(float value, float limit) {
	return std::clamp(value, -limit, limit);
}

} // namespace

int32_t astra_active_ragdoll_stabilize(
		const AstraActiveRagdollBalanceSettings *settings,
		const AstraActiveRagdollBalanceState *state,
		AstraActiveRagdollBalanceOutput *out) {
	if (settings == nullptr || state == nullptr || out == nullptr) {
		return 1;
	}

	*out = {};
	const AstraActiveRagdollBalanceSettings &s = *settings;
	const bool finite = all_finite(&s.rest_height, 9)
			&& all_finite(state->position, 3)
			&& all_finite(state->linear_velocity, 3)
			&& all_finite(state->torso_angular_velocity, 3);
	if (!finite) {
		return 2;
	}

	// The torso's up vector: support fades as it tips over.
	const float world_up[3] = { 0.0f, 1.0f, 0.0f };
	float up[3] = { 0.0f, 1.0f, 0.0f };
	float torso_rotation[4];
	if (normalize_rotation(state->torso_rotation, torso_rotation)) {
		rotate_vector(torso_rotation, world_up, up);
	}

	// A character that is down on the ground is left alone: standing it back up is the game's job.
	if (up[1] < 0.5f) {
		return 0;
	}

	const float sag = s.rest_height - state->position[1];
	const float support = std::clamp(s.height_stiffness * sag - s.height_damping * state->linear_velocity[1], 0.0f, std::max(0.0f, s.max_support_force))
			* std::clamp(up[1], 0.0f, 1.0f);
	out->force[1] = support;

	// Sideways drift only counts while the character is on its feet.
	if (support > 0.0f) {
		const float vx = state->linear_velocity[0];
		const float vz = state->linear_velocity[2];
		const float speed = std::sqrt(vx * vx + vz * vz);
		if (speed > 1e-5f) {
			const float drag = std::min(s.horizontal_damping * speed, std::max(0.0f, s.max_horizontal_force));
			out->force[0] = -vx / speed * drag;
			out->force[2] = -vz / speed * drag;
		}
	}

	// Torque that turns the torso upright: about the axis that carries its up
	// vector to vertical, by an amount that grows with the tilt.
	const float axis[3] = { -up[2], 0.0f, up[0] };
	const float sine = std::sqrt(axis[0] * axis[0] + axis[2] * axis[2]);
	if (sine > 1e-5f) {
		const float tilt = std::asin(std::clamp(sine, 0.0f, 1.0f));
		const float strength = s.upright_stiffness * tilt / sine;
		out->torque[0] = axis[0] * strength;
		out->torque[2] = axis[2] * strength;
	}

	// Damp the tumble, which is every rotation except the twist about vertical.
	const float *spin = state->torso_angular_velocity;
	out->torque[0] -= s.upright_damping * spin[0];
	out->torque[2] -= s.upright_damping * spin[2];

	const float torque_limit = std::max(0.0f, s.max_upright_torque);
	out->torque[0] = clamp_magnitude(out->torque[0], torque_limit);
	out->torque[2] = clamp_magnitude(out->torque[2], torque_limit);
	return 0;
}
