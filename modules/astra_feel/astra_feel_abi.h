#ifndef ASTRA_FEEL_ABI_H
#define ASTRA_FEEL_ABI_H

#include <stdint.h>

#ifdef _WIN32
#define ASTRA_FEEL_API __declspec(dllexport)
#define ASTRA_FEEL_CALL __cdecl
#else
#define ASTRA_FEEL_API __attribute__((visibility("default")))
#define ASTRA_FEEL_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AstraFeelStepOutput {
	float shake_offset_x;
	float shake_offset_y;
	float shake_offset_z;
	float shake_pitch_rad;
	float shake_yaw_rad;
	float shake_roll_rad;
	float fov_offset_deg;
	float recoil_pitch_rad;
	float recoil_yaw_rad;
	float time_scale;
	float audio_pitch_scale;
	float haptic_low_freq;
	float haptic_high_freq;
	float trigger_resistance;
	float trauma_01;
	int32_t in_hitstop;
} AstraFeelStepOutput;

typedef struct AstraFeelBlastTarget {
	float x, y, z;
} AstraFeelBlastTarget;

typedef struct AstraFeelBlastImpulse {
	float ix, iy, iz;
	float falloff_01;
} AstraFeelBlastImpulse;

ASTRA_FEEL_API int32_t ASTRA_FEEL_CALL astra_feel_abi_version(void);
ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_reset_state(void);

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_add_trauma(float amount_01);
ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_trigger_hitstop(float duration_sec, float time_scale_during_hitstop);
ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_set_slowmo(float target_time_scale, float blend_speed);
ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_add_fov_kick(float delta_deg);
ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_add_recoil_kick(float pitch_rad, float yaw_rad);
ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_trigger_haptic(float low_freq_01, float high_freq_01, float duration_sec, float trigger_resist_01);

ASTRA_FEEL_API void ASTRA_FEEL_CALL astra_feel_step(float unscaled_dt, AstraFeelStepOutput *out_state);

ASTRA_FEEL_API int32_t ASTRA_FEEL_CALL astra_feel_eval_sphere_blast_batch(
		float origin_x, float origin_y, float origin_z,
		float radius_m, float peak_impulse,
		const AstraFeelBlastTarget *targets,
		AstraFeelBlastImpulse *out_impulses,
		int32_t count);

#ifdef __cplusplus
}
#endif

#endif // ASTRA_FEEL_ABI_H
