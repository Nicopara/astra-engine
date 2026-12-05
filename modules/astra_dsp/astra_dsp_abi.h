#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define ASTRA_DSP_EXTERN extern "C"
#else
#define ASTRA_DSP_EXTERN extern
#endif

#if defined(_WIN32)
#define ASTRA_DSP_API ASTRA_DSP_EXTERN __declspec(dllexport)
#define ASTRA_DSP_CALL __cdecl
#else
#define ASTRA_DSP_API ASTRA_DSP_EXTERN __attribute__((visibility("default")))
#define ASTRA_DSP_CALL
#endif

// Exact size: 48 bytes
typedef struct AstraDspBubbleParams {
    int32_t weapon_class;       // 0=Pistol, 1=Smg, 2=Shotgun, 3=HydroLauncher
    int32_t scale;              // 0=Major7, 1=Major9, 2=Pentatonic, 3=Lydian, 4=Minor7
    int32_t root_midi_note;
    int32_t randomize_scale_note;
    float transient_level;
    float transient_punch;
    float body_level;
    float bubble_sweep_ratio;
    float tail_level;
    int32_t enable_dual_detuned_sine;
    float dual_detune_cents;
    float sub_noise_ring_mod;
} AstraDspBubbleParams;

// Exact size: 68 bytes
typedef struct AstraDspDoomParams {
    float input_drive;
    float bus1_level;
    float bus1_bit_depth;
    int32_t bus1_downsample;
    float bus2_level;
    float bus2_phaser_rate_hz;
    float bus2_sidechain_duck;
    float bus3_level;
    float bus3_tape_feedback;
    float bus3_spring_decay;
    float bus4_level;
    float bus4_feedback_gain;
    float bus4_choke_amount;
    float smiley_eq_amount;
    float glue_threshold_db;
    float glue_ratio;
    float glue_release_ms;
} AstraDspDoomParams;

// Exact size: 20 bytes
typedef struct AstraDspToneFilterParams {
    int32_t root_midi_note;
    float q_factor;
    float clip_pre_gain;
    float clip_hardness;
    float band_peak_decay;
} AstraDspToneFilterParams;

// Exact size: 24 bytes
typedef struct AstraDspRenderStats {
    float peak_l;
    float peak_r;
    float transient_peak;
    float feedback_bloom;
    double render_us;
} AstraDspRenderStats;

ASTRA_DSP_API uint32_t ASTRA_DSP_CALL astra_dsp_abi_version(void);

// BubbleGunSynth
ASTRA_DSP_API void *ASTRA_DSP_CALL astra_dsp_synth_create(float sample_rate);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_synth_destroy(void *handle);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_synth_set_sample_rate(void *handle, float sample_rate);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_synth_reset(void *handle);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_synth_set_params(void *handle, const AstraDspBubbleParams *params);
ASTRA_DSP_API float ASTRA_DSP_CALL astra_dsp_synth_trigger(void *handle, float velocity, int32_t override_weapon_class);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_synth_render_stereo(
        void *handle,
        float *out_interleaved_lr,
        int32_t frame_count,
        float *out_transient_peak);

// DoomParallelRig
ASTRA_DSP_API void *ASTRA_DSP_CALL astra_dsp_rig_create(float sample_rate);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_rig_destroy(void *handle);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_rig_set_sample_rate(void *handle, float sample_rate);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_rig_reset(void *handle);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_rig_set_params(void *handle, const AstraDspDoomParams *params);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_rig_process_stereo(
        void *handle,
        const float *in_interleaved_lr,
        float *out_interleaved_lr,
        int32_t frame_count,
        float *out_last_feedback_bloom);

// ResonantToneFilterBank (48 bands)
ASTRA_DSP_API void *ASTRA_DSP_CALL astra_dsp_filter_create(float sample_rate);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_filter_destroy(void *handle);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_filter_set_sample_rate(void *handle, float sample_rate);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_filter_reset(void *handle);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_filter_set_params(void *handle, const AstraDspToneFilterParams *params);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_filter_process_block(
        void *handle,
        const float *in_interleaved_lr,
        float *out_mono,
        int32_t frame_count);
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_filter_copy_peaks(void *handle, float *out_peaks, int32_t max_bands);

// Fused real-time render (Synth + optional external mix -> DoomRig morph -> FilterBank morph -> tanh)
ASTRA_DSP_API void ASTRA_DSP_CALL astra_dsp_render_combined_block(
        void *synth_handle,
        void *rig_handle,
        void *filter_handle,
        const float *ext_interleaved_lr,
        int32_t ext_mode, // 0=synth_only, 1=ext_only, 2=synth_plus_ext
        float ext_gain,
        float morph_x,
        float morph_y,
        float *out_interleaved_lr,
        int32_t frame_count,
        AstraDspRenderStats *out_stats);

// Offline single-shot render into PCM16 mono or stereo buffer
ASTRA_DSP_API int32_t ASTRA_DSP_CALL astra_dsp_bake_shot_pcm16(
        const AstraDspBubbleParams *gun_params,
        const AstraDspDoomParams *doom_params,
        const AstraDspToneFilterParams *tone_params,
        float morph_x,
        float morph_y,
        float sample_rate,
        int32_t channels, // 1 or 2
        int16_t *out_pcm16,
        int32_t max_frames);
