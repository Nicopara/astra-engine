#include "astra_feel_abi.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace {

struct FeelRuntimeState {
	float trauma = 0.0f;
	float trauma_decay = 1.45f;
	float time_acc = 0.0f;

	float hitstop_remaining = 0.0f;
	float hitstop_scale = 0.05f;
	float slowmo_target = 1.0f;
	float slowmo_current = 1.0f;
	float slowmo_blend = 8.0f;

	float fov_val = 0.0f;
	float fov_vel = 0.0f;
	float rec_pitch = 0.0f;
	float rec_pitch_vel = 0.0f;
	float rec_yaw = 0.0f;
	float rec_yaw_vel = 0.0f;

	float haptic_low = 0.0f;
	float haptic_high = 0.0f;
	float haptic_remaining = 0.0f;
	float trigger_resist = 0.0f;
};

static std::mutex g_feel_mutex;
static FeelRuntimeState g_feel;

static inline float spring_step(float &val, float &vel, float stiffness, float damping, float dt) {
	float accel = -stiffness * val - damping * vel;
	vel += accel * dt;
	val += vel * dt;
	return val;
}

static inline float pseudo_noise(float t, float seed) {
	return std::sin(t * 23.17f + seed) * 0.55f + std::sin(t * 47.83f + seed * 1.7f) * 0.30f + std::cos(t * 91.1f + seed * 0.3f) * 0.15f;
}

} // namespace

extern "C" {

ASTRA_FEEL_API int32_t ASTRA_FEEL_CALL astra_feel_abi_version(void) {
	return 1;
}

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_reset_state(void) {
	std::lock_guard<std::mutex> lock(g_feel_mutex);
	g_feel = FeelRuntimeState{};
}

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_add_trauma(float amount_01) {
	std::lock_guard<std::mutex> lock(g_feel_mutex);
	g_feel.trauma = std::clamp(g_feel.trauma + std::max(0.0f, amount_01), 0.0f, 1.0f);
}

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_trigger_hitstop(float duration_sec, float time_scale_during_hitstop) {
	std::lock_guard<std::mutex> lock(g_feel_mutex);
	if (duration_sec > g_feel.hitstop_remaining) {
		g_feel.hitstop_remaining = std::clamp(duration_sec, 0.0f, 1.0f);
		g_feel.hitstop_scale = std::clamp(time_scale_during_hitstop, 0.0f, 1.0f);
	}
}

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_set_slowmo(float target_time_scale, float blend_speed) {
	std::lock_guard<std::mutex> lock(g_feel_mutex);
	g_feel.slowmo_target = std::clamp(target_time_scale, 0.05f, 2.0f);
	g_feel.slowmo_blend = std::max(0.5f, blend_speed);
}

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_add_fov_kick(float delta_deg) {
	std::lock_guard<std::mutex> lock(g_feel_mutex);
	g_feel.fov_val = std::clamp(g_feel.fov_val + delta_deg, -20.0f, 25.0f);
}

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_add_recoil_kick(float pitch_rad, float yaw_rad) {
	std::lock_guard<std::mutex> lock(g_feel_mutex);
	g_feel.rec_pitch = std::clamp(g_feel.rec_pitch + pitch_rad, -0.4f, 0.6f);
	g_feel.rec_yaw = std::clamp(g_feel.rec_yaw + yaw_rad, -0.4f, 0.4f);
}

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_trigger_haptic(
		float low_freq_01, float high_freq_01, float duration_sec, float trigger_resist_01) {
	std::lock_guard<std::mutex> lock(g_feel_mutex);
	g_feel.haptic_low = std::clamp(low_freq_01, 0.0f, 1.0f);
	g_feel.haptic_high = std::clamp(high_freq_01, 0.0f, 1.0f);
	g_feel.haptic_remaining = std::max(g_feel.haptic_remaining, std::clamp(duration_sec, 0.0f, 5.0f));
	g_feel.trigger_resist = std::clamp(trigger_resist_01, 0.0f, 1.0f);
}

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_step(float unscaled_dt, AstraFeelStepOutput *out_state) {
	if (!out_state) return;
	std::lock_guard<std::mutex> lock(g_feel_mutex);

	float dt = std::clamp(unscaled_dt, 0.0f, 0.05f);
	g_feel.time_acc += dt;

	// Hitstop & Slow-mo mixer
	bool in_hitstop = g_feel.hitstop_remaining > 0.0f;
	if (in_hitstop) {
		g_feel.hitstop_remaining = std::max(0.0f, g_feel.hitstop_remaining - dt);
	}
	float alpha = std::clamp(dt * g_feel.slowmo_blend, 0.0f, 1.0f);
	g_feel.slowmo_current += (g_feel.slowmo_target - g_feel.slowmo_current) * alpha;

	float eff_scale = in_hitstop ? g_feel.hitstop_scale : g_feel.slowmo_current;

	// Trauma-squared shake
	float shake = g_feel.trauma * g_feel.trauma;
	g_feel.trauma = std::max(0.0f, g_feel.trauma - g_feel.trauma_decay * dt);

	// Critically-damped springs for FOV & Recoil
	spring_step(g_feel.fov_val, g_feel.fov_vel, 180.0f, 22.0f, dt);
	spring_step(g_feel.rec_pitch, g_feel.rec_pitch_vel, 220.0f, 24.0f, dt);
	spring_step(g_feel.rec_yaw, g_feel.rec_yaw_vel, 220.0f, 24.0f, dt);

	// Haptic decay
	if (g_feel.haptic_remaining > 0.0f) {
		g_feel.haptic_remaining = std::max(0.0f, g_feel.haptic_remaining - dt);
	} else {
		g_feel.haptic_low = 0.0f;
		g_feel.haptic_high = 0.0f;
	}

	out_state->shake_offset_x = pseudo_noise(g_feel.time_acc, 1.1f) * shake * 0.14f;
	out_state->shake_offset_y = pseudo_noise(g_feel.time_acc, 3.7f) * shake * 0.14f;
	out_state->shake_offset_z = pseudo_noise(g_feel.time_acc, 7.3f) * shake * 0.08f;
	out_state->shake_pitch_rad = pseudo_noise(g_feel.time_acc, 11.2f) * shake * 0.045f;
	out_state->shake_yaw_rad = pseudo_noise(g_feel.time_acc, 19.4f) * shake * 0.045f;
	out_state->shake_roll_rad = pseudo_noise(g_feel.time_acc, 29.8f) * shake * 0.065f;
	out_state->fov_offset_deg = g_feel.fov_val;
	out_state->recoil_pitch_rad = g_feel.rec_pitch;
	out_state->recoil_yaw_rad = g_feel.rec_yaw;
	out_state->time_scale = eff_scale;
	out_state->audio_pitch_scale = std::clamp(0.45f + 0.55f * eff_scale, 0.35f, 1.5f);
	out_state->haptic_low_freq = g_feel.haptic_low;
	out_state->haptic_high_freq = g_feel.haptic_high;
	out_state->trigger_resistance = g_feel.trigger_resist;
	out_state->trauma_01 = g_feel.trauma;
	out_state->in_hitstop = in_hitstop ? 1 : 0;
}

ASTRA_FEEL_API int32_t ASTRA_FEEL_CALL astra_feel_eval_sphere_blast_batch(
		float origin_x, float origin_y, float origin_z,
		float radius_m, float peak_impulse,
		const AstraFeelBlastTarget *targets,
		AstraFeelBlastImpulse *out_impulses,
		int32_t count) {
	if (!targets || !out_impulses || count <= 0 || radius_m <= 0.01f) return 0;

	int32_t affected = 0;
	for (int32_t i = 0; i < count; ++i) {
		float dx = targets[i].x - origin_x;
		float dy = targets[i].y - origin_y;
		float dz = targets[i].z - origin_z;
		float d = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (d >= radius_m) {
			out_impulses[i] = AstraFeelBlastImpulse{};
			continue;
		}
		float t = 1.0f - (d / radius_m);
		float falloff = t * t;
		float inv_d = d > 1e-4f ? (1.0f / d) : 0.0f;
		float mag = peak_impulse * falloff;
		out_impulses[i] = {
			d > 1e-4f ? dx * inv_d * mag : 0.0f,
			d > 1e-4f ? dy * inv_d * mag : mag,
			d > 1e-4f ? dz * inv_d * mag : 0.0f,
			falloff
		};
		affected++;
	}
	return affected;
}

} // extern "C"
