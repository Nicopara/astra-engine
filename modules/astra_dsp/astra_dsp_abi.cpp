#include "astra_dsp_abi.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>

static_assert(sizeof(AstraDspBubbleParams) == 48, "AstraDspBubbleParams size mismatch");
static_assert(sizeof(AstraDspDoomParams) == 68, "AstraDspDoomParams size mismatch");
static_assert(sizeof(AstraDspToneFilterParams) == 20, "AstraDspToneFilterParams size mismatch");
static_assert(sizeof(AstraDspRenderStats) == 24, "AstraDspRenderStats size mismatch");

namespace {

constexpr float PI_F = 3.14159265358979323846f;
constexpr float TWO_PI_F = PI_F * 2.0f;

inline float clamp_f(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

inline float lerp_f(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float midi_to_hz(float midi) {
    return 440.0f * std::pow(2.0f, (midi - 69.0f) / 12.0f);
}

inline float db_to_lin(float db) {
    return std::pow(10.0f, db * 0.05f);
}

inline float lin_to_db(float lin) {
    return 20.0f * std::log10(std::max(lin, 1e-6f));
}

inline float fast_tanh(float x) {
    if (x < -3.0f) return -1.0f;
    if (x > 3.0f) return 1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

inline float tube_fuzz(float x, float drive) {
    const float driven = x * drive;
    const float bias = 0.14f * std::min(drive * 0.1f, 1.0f);
    const float shaped = fast_tanh(driven + bias) - fast_tanh(bias);
    return clamp_f(shaped, -1.0f, 1.0f);
}

inline float hybrid_clip(float x, float hardness) {
    const float soft = fast_tanh(x);
    const float hard = clamp_f(x, -1.0f, 1.0f);
    return lerp_f(soft, hard, clamp_f(hardness, 0.0f, 1.0f));
}

inline float flush_denormal(float x) {
    return std::abs(x) < 1e-20f ? 0.0f : x;
}

struct FastRng {
    uint32_t state;
    explicit FastRng(uint32_t seed = 0xA341316Cu) : state(seed == 0 ? 0xA341316Cu : seed) {}
    inline uint32_t next_u32() {
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }
    inline float next_01() {
        return static_cast<float>(next_u32() & 0x00FFFFFFu) * (1.0f / 16777216.0f);
    }
    inline float next_signed() {
        return next_01() * 2.0f - 1.0f;
    }
};

struct BiquadFilter {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;
    void reset() { z1 = 0.0f; z2 = 0.0f; }
    inline float process(float x) {
        const float y = b0 * x + z1;
        z1 = flush_denormal(b1 * x - a1 * y + z2);
        z2 = flush_denormal(b2 * x - a2 * y);
        return y;
    }
};

void compute_bandpass_biquad(float sr, float freq_hz, float q, float &b0, float &b2, float &a1, float &a2) {
    const float nyquist = sr * 0.48f;
    const float f = clamp_f(freq_hz, 20.0f, nyquist);
    const float safe_q = std::max(q, 0.5f);
    const float w0 = TWO_PI_F * f / sr;
    const float cos_w0 = std::cos(w0);
    const float sin_w0 = std::sin(w0);
    const float alpha = sin_w0 / (2.0f * safe_q);
    const float inv_a0 = 1.0f / (1.0f + alpha);
    b0 = alpha * inv_a0;
    b2 = -alpha * inv_a0;
    a1 = (-2.0f * cos_w0) * inv_a0;
    a2 = (1.0f - alpha) * inv_a0;
}

void compute_low_shelf(float sr, float freq_hz, float gain_db, float slope, BiquadFilter &f) {
    const float a = std::pow(10.0f, gain_db / 40.0f);
    const float w0 = TWO_PI_F * clamp_f(freq_hz, 20.0f, sr * 0.45f) / sr;
    const float cos_w0 = std::cos(w0);
    const float sin_w0 = std::sin(w0);
    const float alpha = sin_w0 * 0.5f * std::sqrt((a + 1.0f / a) * (1.0f / slope - 1.0f) + 2.0f);
    const float two_sqrt_a_alpha = 2.0f * std::sqrt(a) * alpha;
    const float a0 = (a + 1.0f) + (a - 1.0f) * cos_w0 + two_sqrt_a_alpha;
    const float inv_a0 = 1.0f / a0;
    f.b0 = (a * ((a + 1.0f) - (a - 1.0f) * cos_w0 + two_sqrt_a_alpha)) * inv_a0;
    f.b1 = (2.0f * a * ((a - 1.0f) - (a + 1.0f) * cos_w0)) * inv_a0;
    f.b2 = (a * ((a + 1.0f) - (a - 1.0f) * cos_w0 - two_sqrt_a_alpha)) * inv_a0;
    f.a1 = (-2.0f * ((a - 1.0f) + (a + 1.0f) * cos_w0)) * inv_a0;
    f.a2 = ((a + 1.0f) + (a - 1.0f) * cos_w0 - two_sqrt_a_alpha) * inv_a0;
}

void compute_high_shelf(float sr, float freq_hz, float gain_db, float slope, BiquadFilter &f) {
    const float a = std::pow(10.0f, gain_db / 40.0f);
    const float w0 = TWO_PI_F * clamp_f(freq_hz, 20.0f, sr * 0.45f) / sr;
    const float cos_w0 = std::cos(w0);
    const float sin_w0 = std::sin(w0);
    const float alpha = sin_w0 * 0.5f * std::sqrt((a + 1.0f / a) * (1.0f / slope - 1.0f) + 2.0f);
    const float two_sqrt_a_alpha = 2.0f * std::sqrt(a) * alpha;
    const float a0 = (a + 1.0f) - (a - 1.0f) * cos_w0 + two_sqrt_a_alpha;
    const float inv_a0 = 1.0f / a0;
    f.b0 = (a * ((a + 1.0f) + (a - 1.0f) * cos_w0 + two_sqrt_a_alpha)) * inv_a0;
    f.b1 = (-2.0f * a * ((a - 1.0f) + (a + 1.0f) * cos_w0)) * inv_a0;
    f.b2 = (a * ((a + 1.0f) + (a - 1.0f) * cos_w0 - two_sqrt_a_alpha)) * inv_a0;
    f.a1 = (2.0f * ((a - 1.0f) - (a + 1.0f) * cos_w0)) * inv_a0;
    f.a2 = ((a + 1.0f) - (a - 1.0f) * cos_w0 - two_sqrt_a_alpha) * inv_a0;
}

constexpr int SCALE_INTERVALS[5][6] = {
    { 0, 4, 7, 11, 12, 16 }, // Major7
    { 0, 2, 4, 7, 11, 14 },  // Major9
    { 0, 2, 4, 7, 9, 12 },   // Pentatonic
    { 0, 2, 4, 6, 7, 11 },   // Lydian
    { 0, 3, 7, 10, 12, 15 }, // Minor7
};

struct BubbleVoice {
    bool active = false;
    float time = 0.0f;
    float duration = 0.0f;
    float velocity = 1.0f;
    float click_phase = 0.0f;
    float chime_phase = 0.0f;
    float click_freq = 0.0f;
    float chime_freq = 0.0f;
    float transient_decay = 0.01f;
    float sub_phase_a = 0.0f;
    float sub_phase_b = 0.0f;
    float sub_start_hz = 185.0f;
    float sub_end_hz = 52.0f;
    float sub_decay = 0.055f;
    float bloop_phase = 0.0f;
    float bloop_start_hz = 260.0f;
    float bloop_end_hz = 560.0f;
    float bloop_decay = 0.065f;
    float fizz_decay = 0.11f;
    float micro_pop_phase = 0.0f;
    float micro_pop_freq = 0.0f;
    float micro_pop_env = 0.0f;
    float pan = 0.0f;
    float hp_prev_in = 0.0f;
    float hp_prev_out = 0.0f;
    bool enable_sub_hp = true;
};

struct BubbleSynthContext {
    static constexpr int MAX_VOICES = 16;
    static constexpr int SHIMMER_LEN = 4096;

    std::array<BubbleVoice, MAX_VOICES> voices{};
    std::array<float, SHIMMER_LEN> shimmer_l{};
    std::array<float, SHIMMER_LEN> shimmer_r{};
    int shimmer_idx = 0;
    int next_voice_slot = 0;
    int scale_step = 0;
    FastRng rng{ 0x41E0B0B1u };
    float sample_rate = 44100.0f;
    AstraDspBubbleParams params{
        1, 1, 60, 0,
        0.85f, 0.65f, 0.95f, 2.15f, 0.65f,
        0, 14.0f, 0.15f
    };

    explicit BubbleSynthContext(float sr) : sample_rate(std::max(8000.0f, sr)) {}

    void reset() {
        voices.fill({});
        shimmer_l.fill(0.0f);
        shimmer_r.fill(0.0f);
        shimmer_idx = 0;
        scale_step = 0;
    }

    float trigger(float velocity, int32_t override_weapon) {
        const int32_t weapon = (override_weapon >= 0) ? override_weapon : params.weapon_class;
        const int32_t scale_idx = std::clamp(params.scale, 0, 4);
        const int32_t step = (params.randomize_scale_note != 0)
                ? static_cast<int32_t>(rng.next_u32() % 6u)
                : (scale_step++ % 6);
        const float midi_note = static_cast<float>(params.root_midi_note + SCALE_INTERVALS[scale_idx][step]);

        float octave_offset = 0.0f;
        switch (weapon) {
            case 0: octave_offset = 12.0f; break;
            case 1: octave_offset = 0.0f; break;
            case 2: octave_offset = -12.0f; break;
            case 3: octave_offset = -19.0f; break;
            default: octave_offset = 0.0f; break;
        }

        const float base_bloop_hz = midi_to_hz(midi_note + octave_offset);
        const float sweep = clamp_f(params.bubble_sweep_ratio, 1.2f, 3.5f);

        BubbleVoice &v = voices[static_cast<size_t>(next_voice_slot)];
        next_voice_slot = (next_voice_slot + 1) % MAX_VOICES;

        v = BubbleVoice{};
        v.active = true;
        v.velocity = clamp_f(velocity, 0.1f, 1.5f);
        v.pan = rng.next_signed() * 0.25f;

        switch (weapon) {
            case 0: // Pistol
                v.duration = 0.24f;
                v.click_freq = 4600.0f + rng.next_signed() * 350.0f;
                v.chime_freq = base_bloop_hz * 4.0f;
                v.transient_decay = 0.011f;
                v.sub_start_hz = 210.0f;
                v.sub_end_hz = 62.0f;
                v.sub_decay = 0.048f;
                v.bloop_start_hz = base_bloop_hz;
                v.bloop_end_hz = base_bloop_hz * sweep;
                v.bloop_decay = 0.055f;
                v.fizz_decay = 0.09f;
                v.enable_sub_hp = true;
                break;
            case 2: // Shotgun
                v.duration = 0.48f;
                v.click_freq = 2900.0f + rng.next_signed() * 200.0f;
                v.chime_freq = midi_to_hz(midi_note + 12.0f) * 2.0f;
                v.transient_decay = 0.018f;
                v.sub_start_hz = 160.0f;
                v.sub_end_hz = 42.0f;
                v.sub_decay = 0.12f;
                v.bloop_start_hz = base_bloop_hz * 0.85f;
                v.bloop_end_hz = base_bloop_hz * sweep * 1.15f;
                v.bloop_decay = 0.14f;
                v.fizz_decay = 0.26f;
                v.enable_sub_hp = true;
                break;
            case 3: // HydroLauncher
                v.duration = 0.65f;
                v.click_freq = 2200.0f + rng.next_signed() * 180.0f;
                v.chime_freq = midi_to_hz(midi_note + 12.0f) * 3.0f;
                v.transient_decay = 0.022f;
                v.sub_start_hz = 140.0f;
                v.sub_end_hz = 38.0f;
                v.sub_decay = 0.18f;
                v.bloop_start_hz = base_bloop_hz * 0.75f;
                v.bloop_end_hz = base_bloop_hz * sweep * 1.3f;
                v.bloop_decay = 0.22f;
                v.fizz_decay = 0.38f;
                v.enable_sub_hp = true;
                break;
            default: // Smg (1)
                v.duration = 0.22f;
                v.click_freq = 3800.0f + rng.next_signed() * 300.0f;
                v.chime_freq = base_bloop_hz * 3.0f;
                v.transient_decay = 0.010f;
                v.sub_start_hz = 185.0f;
                v.sub_end_hz = 52.0f;
                v.sub_decay = 0.055f;
                v.bloop_start_hz = base_bloop_hz;
                v.bloop_end_hz = base_bloop_hz * sweep;
                v.bloop_decay = 0.065f;
                v.fizz_decay = 0.11f;
                v.enable_sub_hp = true;
                break;
        }
        return midi_note;
    }

    inline void process_sample(float &out_l, float &out_r, float &transient_out) {
        const float dt = 1.0f / sample_rate;
        float sum_l = 0.0f;
        float sum_r = 0.0f;
        float fizz_send_l = 0.0f;
        float fizz_send_r = 0.0f;
        float transient_sum = 0.0f;

        const float detune_ratio = std::pow(2.0f, params.dual_detune_cents / 1200.0f);
        const float hp_coeff = std::exp(-TWO_PI_F * 40.0f / sample_rate);

        for (int i = 0; i < MAX_VOICES; ++i) {
            BubbleVoice &v = voices[static_cast<size_t>(i)];
            if (!v.active) continue;

            const float t = v.time;
            v.time += dt;
            if (v.time >= v.duration) {
                v.active = false;
                continue;
            }

            // Layer 1: Transient
            const float trans_env = std::exp(-t / v.transient_decay);
            const float punch_boost = 1.0f + params.transient_punch * 2.2f * std::exp(-t / 0.0025f);
            v.click_phase += TWO_PI_F * v.click_freq * dt;
            v.chime_phase += TWO_PI_F * v.chime_freq * dt;
            const float click_noise = rng.next_signed();
            const float layer1 = (std::sin(v.click_phase) * 0.55f + std::sin(v.chime_phase) * 0.30f + click_noise * 0.45f)
                    * trans_env * punch_boost * params.transient_level;
            transient_sum += std::abs(layer1);

            // Layer 2: Body
            const float sub_env = std::exp(-t / v.sub_decay);
            const float sub_hz = v.sub_end_hz + (v.sub_start_hz - v.sub_end_hz) * std::exp(-t / (v.sub_decay * 0.35f));
            v.sub_phase_a += TWO_PI_F * sub_hz * dt;
            float sub_wave = std::sin(v.sub_phase_a);

            if (params.enable_dual_detuned_sine != 0) {
                v.sub_phase_b += TWO_PI_F * (sub_hz * detune_ratio) * dt;
                sub_wave = 0.58f * sub_wave + 0.58f * std::sin(v.sub_phase_b);
            }
            if (params.sub_noise_ring_mod > 0.001f) {
                const float ring_noise = rng.next_signed() * sub_wave;
                sub_wave += ring_noise * params.sub_noise_ring_mod * 0.45f;
            }

            const float bloop_env = std::exp(-t / v.bloop_decay) * (1.0f - std::exp(-t / 0.003f));
            const float bloop_prog = 1.0f - std::exp(-t / (v.bloop_decay * 0.55f));
            const float bloop_hz = lerp_f(v.bloop_start_hz, v.bloop_end_hz, bloop_prog);
            v.bloop_phase += TWO_PI_F * bloop_hz * dt;
            const float bloop_wave = std::sin(v.bloop_phase) + 0.18f * std::sin(v.bloop_phase * 2.0f);

            float layer2 = (sub_wave * sub_env * 0.72f + bloop_wave * bloop_env * 0.68f) * params.body_level;
            if (v.enable_sub_hp) {
                const float hp_out = hp_coeff * (v.hp_prev_out + layer2 - v.hp_prev_in);
                v.hp_prev_in = layer2;
                v.hp_prev_out = flush_denormal(hp_out);
                layer2 = hp_out;
            }

            // Layer 3: Tail
            const float fizz_env = std::exp(-t / v.fizz_decay) * (1.0f - std::exp(-t / 0.008f));
            float fizz_l = (rng.next_signed() - rng.next_signed()) * 0.35f * fizz_env;
            float fizz_r = (rng.next_signed() - rng.next_signed()) * 0.35f * fizz_env;

            if (v.micro_pop_env < 0.02f && rng.next_01() < 0.0022f * fizz_env) {
                v.micro_pop_env = 0.6f * fizz_env;
                v.micro_pop_freq = v.bloop_end_hz * (1.2f + rng.next_01() * 1.8f);
                v.micro_pop_phase = 0.0f;
            }
            if (v.micro_pop_env > 0.001f) {
                v.micro_pop_freq *= 1.0f + 4.5f * dt;
                v.micro_pop_phase += TWO_PI_F * v.micro_pop_freq * dt;
                const float mp = std::sin(v.micro_pop_phase) * v.micro_pop_env;
                fizz_l += mp * 0.5f;
                fizz_r -= mp * 0.5f;
                v.micro_pop_env *= 0.992f;
            }

            const float tail_scale = params.tail_level * v.velocity;
            fizz_send_l += fizz_l * tail_scale;
            fizz_send_r += fizz_r * tail_scale;

            const float core = (layer1 + layer2) * v.velocity;
            const float pan_l = std::cos((v.pan + 1.0f) * PI_F * 0.25f);
            const float pan_r = std::sin((v.pan + 1.0f) * PI_F * 0.25f);
            sum_l += core * pan_l + fizz_l * tail_scale;
            sum_r += core * pan_r + fizz_r * tail_scale;
        }

        const int tap_l = (shimmer_idx - 1103) & (SHIMMER_LEN - 1);
        const int tap_r = (shimmer_idx - 1619) & (SHIMMER_LEN - 1);
        const float wet_l = shimmer_l[static_cast<size_t>(tap_l)];
        const float wet_r = shimmer_r[static_cast<size_t>(tap_r)];
        shimmer_l[static_cast<size_t>(shimmer_idx)] = flush_denormal(fizz_send_l + wet_r * 0.32f);
        shimmer_r[static_cast<size_t>(shimmer_idx)] = flush_denormal(fizz_send_r + wet_l * 0.32f);
        shimmer_idx = (shimmer_idx + 1) & (SHIMMER_LEN - 1);

        out_l = sum_l + wet_l * 0.45f;
        out_r = sum_r + wet_r * 0.45f;
        transient_out = transient_sum;
    }
};

struct DoomRigContext {
    static constexpr int TAPE_SIZE = 16384;
    static constexpr int FB_SIZE = 4096;

    int b1_hold_count = 0;
    float b1_held_sample = 0.0f;
    float phaser_lfo_phase = 0.0f;
    std::array<float, 4> allpass_state{};
    float bus1_env = 0.0f;

    std::array<float, TAPE_SIZE> tape_buf{};
    int tape_write_idx = 0;
    float tape_wow_phase = 0.0f;

    std::array<float, 1117> comb1{};
    std::array<float, 1277> comb2{};
    std::array<float, 1423> comb3{};
    std::array<float, 1559> comb4{};
    std::array<float, 225> ap1{};
    std::array<float, 341> ap2{};
    int c1_idx = 0, c2_idx = 0, c3_idx = 0, c4_idx = 0, ap1_idx = 0, ap2_idx = 0;

    std::array<float, FB_SIZE> fb_buf{};
    int fb_idx = 0;
    float dry_choke_env = 0.0f;
    float fb_lowpass_state = 0.0f;
    FastRng noise_rng{ 0xD0042016u };

    BiquadFilter low_shelf_l, low_shelf_r;
    BiquadFilter high_shelf_l, high_shelf_r;
    float last_smiley_amount = -1.0f;
    float glue_env = 0.0f;
    float sample_rate = 44100.0f;
    float last_feedback_bloom = 0.0f;

    AstraDspDoomParams params{
        6.5f,
        0.85f, 6.0f, 3,
        0.65f, 1.15f, 0.85f,
        0.55f, 0.42f, 0.72f,
        0.60f, 0.74f, 0.90f,
        0.75f, -16.0f, 16.0f, 120.0f
    };

    explicit DoomRigContext(float sr) : sample_rate(std::max(8000.0f, sr)) {
        update_smiley_eq();
    }

    void reset() {
        b1_hold_count = 0;
        b1_held_sample = 0.0f;
        phaser_lfo_phase = 0.0f;
        allpass_state.fill(0.0f);
        bus1_env = 0.0f;
        tape_buf.fill(0.0f);
        tape_write_idx = 0;
        comb1.fill(0.0f);
        comb2.fill(0.0f);
        comb3.fill(0.0f);
        comb4.fill(0.0f);
        ap1.fill(0.0f);
        ap2.fill(0.0f);
        c1_idx = c2_idx = c3_idx = c4_idx = ap1_idx = ap2_idx = 0;
        fb_buf.fill(0.0f);
        fb_idx = 0;
        dry_choke_env = 0.0f;
        fb_lowpass_state = 0.0f;
        glue_env = 0.0f;
        last_feedback_bloom = 0.0f;
        low_shelf_l.reset();
        low_shelf_r.reset();
        high_shelf_l.reset();
        high_shelf_r.reset();
    }

    void update_smiley_eq() {
        const float amt = clamp_f(params.smiley_eq_amount, 0.0f, 1.0f);
        if (std::abs(amt - last_smiley_amount) < 0.005f) return;
        last_smiley_amount = amt;
        compute_low_shelf(sample_rate, 48.0f, 8.5f * amt, 0.85f, low_shelf_l);
        low_shelf_r.b0 = low_shelf_l.b0; low_shelf_r.b1 = low_shelf_l.b1; low_shelf_r.b2 = low_shelf_l.b2;
        low_shelf_r.a1 = low_shelf_l.a1; low_shelf_r.a2 = low_shelf_l.a2;
        compute_high_shelf(sample_rate, 8800.0f, 7.0f * amt, 0.85f, high_shelf_l);
        high_shelf_r.b0 = high_shelf_l.b0; high_shelf_r.b1 = high_shelf_l.b1; high_shelf_r.b2 = high_shelf_l.b2;
        high_shelf_r.a1 = high_shelf_l.a1; high_shelf_r.a2 = high_shelf_l.a2;
    }

    inline float process_spring_reverb(float x, float decay) {
        const float y1 = comb1[static_cast<size_t>(c1_idx)];
        comb1[static_cast<size_t>(c1_idx)] = flush_denormal(x + y1 * decay);
        if (++c1_idx >= static_cast<int>(comb1.size())) c1_idx = 0;

        const float y2 = comb2[static_cast<size_t>(c2_idx)];
        comb2[static_cast<size_t>(c2_idx)] = flush_denormal(x + y2 * (decay * 0.97f));
        if (++c2_idx >= static_cast<int>(comb2.size())) c2_idx = 0;

        const float y3 = comb3[static_cast<size_t>(c3_idx)];
        comb3[static_cast<size_t>(c3_idx)] = flush_denormal(x + y3 * (decay * 0.94f));
        if (++c3_idx >= static_cast<int>(comb3.size())) c3_idx = 0;

        const float y4 = comb4[static_cast<size_t>(c4_idx)];
        comb4[static_cast<size_t>(c4_idx)] = flush_denormal(x + y4 * (decay * 0.91f));
        if (++c4_idx >= static_cast<int>(comb4.size())) c4_idx = 0;

        const float sum = 0.25f * (y1 + y2 + y3 + y4);
        const float ap_out1 = ap1[static_cast<size_t>(ap1_idx)] - 0.55f * sum;
        ap1[static_cast<size_t>(ap1_idx)] = flush_denormal(sum + 0.55f * ap_out1);
        if (++ap1_idx >= static_cast<int>(ap1.size())) ap1_idx = 0;

        const float ap_out2 = ap2[static_cast<size_t>(ap2_idx)] - 0.55f * ap_out1;
        ap2[static_cast<size_t>(ap2_idx)] = flush_denormal(ap_out1 + 0.55f * ap_out2);
        if (++ap2_idx >= static_cast<int>(ap2.size())) ap2_idx = 0;

        return ap_out2;
    }

    inline void process_sample(float in_l, float in_r, float &out_l, float &out_r) {
        update_smiley_eq();
        const float mono_in = 0.5f * (in_l + in_r);
        const float drive = std::max(1.0f, params.input_drive);

        // Bus 1
        const float b1_dist = tube_fuzz(mono_in, drive * 1.45f);
        const int ds = std::clamp(params.bus1_downsample, 1, 16);
        if (++b1_hold_count >= ds) {
            b1_hold_count = 0;
            const float levels = std::pow(2.0f, clamp_f(params.bus1_bit_depth, 2.0f, 16.0f) - 1.0f);
            b1_held_sample = std::round(b1_dist * levels) / levels;
        }
        const float bus1 = b1_held_sample * params.bus1_level;
        const float b1_abs = std::abs(bus1);
        bus1_env = (b1_abs > bus1_env) ? lerp_f(bus1_env, b1_abs, 0.04f) : lerp_f(bus1_env, b1_abs, 0.0025f);

        // Bus 2
        const float b2_crushed = std::round(mono_in * 24.0f) / 24.0f;
        const float b2_tube = tube_fuzz(b2_crushed, drive * 0.9f);
        phaser_lfo_phase += TWO_PI_F * params.bus2_phaser_rate_hz / sample_rate;
        if (phaser_lfo_phase > TWO_PI_F) phaser_lfo_phase -= TWO_PI_F;
        const float lfo = 0.5f + 0.5f * std::sin(phaser_lfo_phase);
        const float ap_coeff = lerp_f(-0.78f, 0.78f, lfo);
        float phased = b2_tube;
        for (int s = 0; s < 4; ++s) {
            const float y = -ap_coeff * phased + allpass_state[static_cast<size_t>(s)];
            allpass_state[static_cast<size_t>(s)] = flush_denormal(phased + ap_coeff * y);
            phased = y;
        }
        const float b2_duck = 1.0f / (1.0f + bus1_env * params.bus2_sidechain_duck * 6.0f);
        const float bus2 = (0.5f * (b2_tube + phased)) * b2_duck * params.bus2_level;

        // Bus 3
        tape_wow_phase += TWO_PI_F * 0.85f / sample_rate;
        if (tape_wow_phase > TWO_PI_F) tape_wow_phase -= TWO_PI_F;
        const int tape_offset = 6615 + static_cast<int>(std::sin(tape_wow_phase) * 28.0f);
        const int tape_read = (tape_write_idx - tape_offset) & (TAPE_SIZE - 1);
        const float tape_delayed = tape_buf[static_cast<size_t>(tape_read)];
        const float tape_sat = fast_tanh((mono_in * drive * 0.65f + tape_delayed * params.bus3_tape_feedback) * 1.6f);
        tape_buf[static_cast<size_t>(tape_write_idx)] = flush_denormal(tape_sat);
        tape_write_idx = (tape_write_idx + 1) & (TAPE_SIZE - 1);
        const float spring_wet = process_spring_reverb(tape_sat, clamp_f(params.bus3_spring_decay, 0.1f, 0.94f));
        const float bus3 = spring_wet * params.bus3_level;

        // Bus 4
        const float dry_abs = std::abs(mono_in);
        dry_choke_env = (dry_abs > dry_choke_env)
                ? lerp_f(dry_choke_env, dry_abs, 0.08f)
                : lerp_f(dry_choke_env, dry_abs, 0.0012f);
        const float bloom_gate = 1.0f - clamp_f(dry_choke_env * 14.0f * params.bus4_choke_amount, 0.0f, 0.96f);
        const int fb_read = (fb_idx - 487) & (FB_SIZE - 1);
        const float fb_sample = fb_buf[static_cast<size_t>(fb_read)];
        const float amp_noise = noise_rng.next_signed() * 0.0028f;
        const float amp_in = mono_in * 0.55f + (fb_sample * clamp_f(params.bus4_feedback_gain, 0.0f, 0.95f) * bloom_gate) + amp_noise;
        const float amp_driven = tube_fuzz(amp_in, drive * 1.15f);
        fb_lowpass_state = flush_denormal(fb_lowpass_state + 0.28f * (amp_driven - fb_lowpass_state));
        fb_buf[static_cast<size_t>(fb_idx)] = fb_lowpass_state;
        fb_idx = (fb_idx + 1) & (FB_SIZE - 1);
        const float bus4 = fb_lowpass_state * params.bus4_level;
        last_feedback_bloom = std::abs(bus4) * bloom_gate;

        // Master Bus
        float sum_l = bus1 + bus2 * 0.9f + bus3 * 1.1f + bus4 * 0.85f;
        float sum_r = bus1 + bus2 * 1.1f - bus3 * 1.1f + bus4 * 0.95f;
        sum_l = high_shelf_l.process(low_shelf_l.process(sum_l));
        sum_r = high_shelf_r.process(low_shelf_r.process(sum_r));

        const float detector = std::max(std::abs(sum_l), std::abs(sum_r));
        const float attack_coeff = 1.0f - std::exp(-1.0f / (0.030f * sample_rate));
        const float release_sec = clamp_f(params.glue_release_ms, 20.0f, 600.0f) * 0.001f;
        const float release_coeff = 1.0f - std::exp(-1.0f / (release_sec * sample_rate));
        glue_env = (detector > glue_env)
                ? glue_env + attack_coeff * (detector - glue_env)
                : glue_env + release_coeff * (detector - glue_env);

        const float env_db = lin_to_db(glue_env);
        const float thresh_db = params.glue_threshold_db;
        const float ratio = clamp_f(params.glue_ratio, 1.0f, 24.0f);
        const float gain_red_db = (env_db > thresh_db) ? (env_db - thresh_db) * (1.0f - 1.0f / ratio) : 0.0f;
        const float makeup_db = std::max(0.0f, -thresh_db * 0.35f);
        const float glue_gain = db_to_lin(makeup_db - gain_red_db);

        out_l = fast_tanh(sum_l * glue_gain);
        out_r = fast_tanh(sum_r * glue_gain);
    }
};

struct ToneFilterContext {
    static constexpr int BAND_COUNT = 48;

    std::array<float, BAND_COUNT> b0{};
    std::array<float, BAND_COUNT> b2{};
    std::array<float, BAND_COUNT> a1{};
    std::array<float, BAND_COUNT> a2{};
    std::array<float, BAND_COUNT> z1{};
    std::array<float, BAND_COUNT> z2{};
    std::array<float, BAND_COUNT> peaks{};

    int cached_root_midi = -1;
    float cached_q = -1.0f;
    float cached_sr = -1.0f;
    float sample_rate = 44100.0f;

    AstraDspToneFilterParams params{ 36, 36.0f, 11.5f, 0.82f, 0.996f };

    explicit ToneFilterContext(float sr) : sample_rate(std::max(8000.0f, sr)) {
        ensure_coefficients();
    }

    void reset() {
        z1.fill(0.0f);
        z2.fill(0.0f);
        peaks.fill(0.0f);
    }

    void ensure_coefficients() {
        if (cached_root_midi == params.root_midi_note &&
            std::abs(cached_q - params.q_factor) < 0.05f &&
            std::abs(cached_sr - sample_rate) < 1.0f) {
            return;
        }
        cached_root_midi = params.root_midi_note;
        cached_q = params.q_factor;
        cached_sr = sample_rate;
        const float q = clamp_f(params.q_factor, 4.0f, 120.0f);
        for (int i = 0; i < BAND_COUNT; ++i) {
            const float hz = midi_to_hz(static_cast<float>(params.root_midi_note + i));
            compute_bandpass_biquad(sample_rate, hz, q, b0[i], b2[i], a1[i], a2[i]);
        }
    }

    inline float process_sample(float in_l, float in_r) {
        ensure_coefficients();
        const float mono = 0.5f * (in_l + in_r);
        const float pre_gain = std::max(0.5f, params.clip_pre_gain);
        const float hardness = clamp_f(params.clip_hardness, 0.0f, 1.0f);
        const float decay = clamp_f(params.band_peak_decay, 0.90f, 0.9999f);

        float acc = 0.0f;
        for (int i = 0; i < BAND_COUNT; ++i) {
            const float y = b0[i] * mono + z1[i];
            z1[i] = flush_denormal(z2[i] - a1[i] * y);
            z2[i] = flush_denormal(b2[i] * mono - a2[i] * y);

            const float abs_y = std::abs(y);
            const float prev = peaks[i] * decay;
            peaks[i] = abs_y > prev ? abs_y : prev;

            acc += hybrid_clip(y * pre_gain, hardness);
        }
        return hybrid_clip(acc * 0.16f, hardness * 0.65f);
    }
};

} // namespace

uint32_t ASTRA_DSP_CALL astra_dsp_abi_version(void) {
    return 1u;
}

void *ASTRA_DSP_CALL astra_dsp_synth_create(float sample_rate) {
    return new BubbleSynthContext(sample_rate);
}

void ASTRA_DSP_CALL astra_dsp_synth_destroy(void *handle) {
    delete static_cast<BubbleSynthContext *>(handle);
}

void ASTRA_DSP_CALL astra_dsp_synth_set_sample_rate(void *handle, float sample_rate) {
    if (auto *ctx = static_cast<BubbleSynthContext *>(handle)) {
        ctx->sample_rate = std::max(8000.0f, sample_rate);
    }
}

void ASTRA_DSP_CALL astra_dsp_synth_reset(void *handle) {
    if (auto *ctx = static_cast<BubbleSynthContext *>(handle)) {
        ctx->reset();
    }
}

void ASTRA_DSP_CALL astra_dsp_synth_set_params(void *handle, const AstraDspBubbleParams *params) {
    if (auto *ctx = static_cast<BubbleSynthContext *>(handle)) {
        if (params) ctx->params = *params;
    }
}

float ASTRA_DSP_CALL astra_dsp_synth_trigger(void *handle, float velocity, int32_t override_weapon_class) {
    if (auto *ctx = static_cast<BubbleSynthContext *>(handle)) {
        return ctx->trigger(velocity, override_weapon_class);
    }
    return 0.0f;
}

void ASTRA_DSP_CALL astra_dsp_synth_render_stereo(
        void *handle,
        float *out_interleaved_lr,
        int32_t frame_count,
        float *out_transient_peak) {
    auto *ctx = static_cast<BubbleSynthContext *>(handle);
    if (!ctx || !out_interleaved_lr || frame_count <= 0) {
        if (out_transient_peak) *out_transient_peak = 0.0f;
        return;
    }
    float trans_peak = 0.0f;
    for (int32_t i = 0; i < frame_count; ++i) {
        float l = 0.0f, r = 0.0f, tr = 0.0f;
        ctx->process_sample(l, r, tr);
        out_interleaved_lr[i * 2 + 0] = l;
        out_interleaved_lr[i * 2 + 1] = r;
        if (tr > trans_peak) trans_peak = tr;
    }
    if (out_transient_peak) *out_transient_peak = trans_peak;
}

void *ASTRA_DSP_CALL astra_dsp_rig_create(float sample_rate) {
    return new DoomRigContext(sample_rate);
}

void ASTRA_DSP_CALL astra_dsp_rig_destroy(void *handle) {
    delete static_cast<DoomRigContext *>(handle);
}

void ASTRA_DSP_CALL astra_dsp_rig_set_sample_rate(void *handle, float sample_rate) {
    if (auto *ctx = static_cast<DoomRigContext *>(handle)) {
        ctx->sample_rate = std::max(8000.0f, sample_rate);
        ctx->last_smiley_amount = -1.0f;
        ctx->update_smiley_eq();
    }
}

void ASTRA_DSP_CALL astra_dsp_rig_reset(void *handle) {
    if (auto *ctx = static_cast<DoomRigContext *>(handle)) {
        ctx->reset();
    }
}

void ASTRA_DSP_CALL astra_dsp_rig_set_params(void *handle, const AstraDspDoomParams *params) {
    if (auto *ctx = static_cast<DoomRigContext *>(handle)) {
        if (params) ctx->params = *params;
    }
}

void ASTRA_DSP_CALL astra_dsp_rig_process_stereo(
        void *handle,
        const float *in_interleaved_lr,
        float *out_interleaved_lr,
        int32_t frame_count,
        float *out_last_feedback_bloom) {
    auto *ctx = static_cast<DoomRigContext *>(handle);
    if (!ctx || !in_interleaved_lr || !out_interleaved_lr || frame_count <= 0) {
        if (out_last_feedback_bloom) *out_last_feedback_bloom = 0.0f;
        return;
    }
    for (int32_t i = 0; i < frame_count; ++i) {
        ctx->process_sample(
                in_interleaved_lr[i * 2 + 0],
                in_interleaved_lr[i * 2 + 1],
                out_interleaved_lr[i * 2 + 0],
                out_interleaved_lr[i * 2 + 1]);
    }
    if (out_last_feedback_bloom) *out_last_feedback_bloom = ctx->last_feedback_bloom;
}

void *ASTRA_DSP_CALL astra_dsp_filter_create(float sample_rate) {
    return new ToneFilterContext(sample_rate);
}

void ASTRA_DSP_CALL astra_dsp_filter_destroy(void *handle) {
    delete static_cast<ToneFilterContext *>(handle);
}

void ASTRA_DSP_CALL astra_dsp_filter_set_sample_rate(void *handle, float sample_rate) {
    if (auto *ctx = static_cast<ToneFilterContext *>(handle)) {
        ctx->sample_rate = std::max(8000.0f, sample_rate);
        ctx->ensure_coefficients();
    }
}

void ASTRA_DSP_CALL astra_dsp_filter_reset(void *handle) {
    if (auto *ctx = static_cast<ToneFilterContext *>(handle)) {
        ctx->reset();
    }
}

void ASTRA_DSP_CALL astra_dsp_filter_set_params(void *handle, const AstraDspToneFilterParams *params) {
    if (auto *ctx = static_cast<ToneFilterContext *>(handle)) {
        if (params) {
            ctx->params = *params;
            ctx->ensure_coefficients();
        }
    }
}

void ASTRA_DSP_CALL astra_dsp_filter_process_block(
        void *handle,
        const float *in_interleaved_lr,
        float *out_mono,
        int32_t frame_count) {
    auto *ctx = static_cast<ToneFilterContext *>(handle);
    if (!ctx || !in_interleaved_lr || !out_mono || frame_count <= 0) return;
    for (int32_t i = 0; i < frame_count; ++i) {
        out_mono[i] = ctx->process_sample(in_interleaved_lr[i * 2 + 0], in_interleaved_lr[i * 2 + 1]);
    }
}

void ASTRA_DSP_CALL astra_dsp_filter_copy_peaks(void *handle, float *out_peaks, int32_t max_bands) {
    auto *ctx = static_cast<ToneFilterContext *>(handle);
    if (!ctx || !out_peaks || max_bands <= 0) return;
    const int32_t n = std::min<int32_t>(ToneFilterContext::BAND_COUNT, max_bands);
    std::memcpy(out_peaks, ctx->peaks.data(), static_cast<size_t>(n) * sizeof(float));
}

void ASTRA_DSP_CALL astra_dsp_render_combined_block(
        void *synth_handle,
        void *rig_handle,
        void *filter_handle,
        const float *ext_interleaved_lr,
        int32_t ext_mode,
        float ext_gain,
        float morph_x,
        float morph_y,
        float *out_interleaved_lr,
        int32_t frame_count,
        AstraDspRenderStats *out_stats) {
    if (!out_interleaved_lr || frame_count <= 0) return;
    auto *synth = static_cast<BubbleSynthContext *>(synth_handle);
    auto *rig = static_cast<DoomRigContext *>(rig_handle);
    auto *filter = static_cast<ToneFilterContext *>(filter_handle);

    const auto t0 = std::chrono::steady_clock::now();
    const float mx = clamp_f(morph_x, 0.0f, 1.0f);
    const float my = clamp_f(morph_y, 0.0f, 1.0f);
    float peak_l = 0.0f, peak_r = 0.0f, trans_peak = 0.0f;

    for (int32_t i = 0; i < frame_count; ++i) {
        float syn_l = 0.0f, syn_r = 0.0f, tr = 0.0f;
        if (synth && ext_mode != 1) {
            synth->process_sample(syn_l, syn_r, tr);
            if (tr > trans_peak) trans_peak = tr;
        }
        float ext_l = 0.0f, ext_r = 0.0f;
        if (ext_interleaved_lr && ext_mode != 0) {
            ext_l = ext_interleaved_lr[i * 2 + 0] * ext_gain;
            ext_r = ext_interleaved_lr[i * 2 + 1] * ext_gain;
        }

        const float dry_l = (ext_mode == 1) ? ext_l : (ext_mode == 2 ? (syn_l + ext_l) : syn_l);
        const float dry_r = (ext_mode == 1) ? ext_r : (ext_mode == 2 ? (syn_r + ext_r) : syn_r);

        float stage1_l = dry_l;
        float stage1_r = dry_r;
        if (rig && mx > 0.001f) {
            float doom_l = 0.0f, doom_r = 0.0f;
            rig->process_sample(dry_l, dry_r, doom_l, doom_r);
            stage1_l = lerp_f(dry_l, doom_l, mx);
            stage1_r = lerp_f(dry_r, doom_r, mx);
        }

        float final_l = stage1_l;
        float final_r = stage1_r;
        if (filter && my > 0.001f) {
            const float chip = filter->process_sample(stage1_l, stage1_r);
            final_l = lerp_f(stage1_l, chip, my);
            final_r = lerp_f(stage1_r, chip, my);
        }

        final_l = fast_tanh(final_l);
        final_r = fast_tanh(final_r);
        out_interleaved_lr[i * 2 + 0] = final_l;
        out_interleaved_lr[i * 2 + 1] = final_r;

        const float al = std::abs(final_l);
        const float ar = std::abs(final_r);
        if (al > peak_l) peak_l = al;
        if (ar > peak_r) peak_r = ar;
    }

    const auto t1 = std::chrono::steady_clock::now();
    if (out_stats) {
        out_stats->peak_l = peak_l;
        out_stats->peak_r = peak_r;
        out_stats->transient_peak = trans_peak;
        out_stats->feedback_bloom = rig ? rig->last_feedback_bloom : 0.0f;
        out_stats->render_us = std::chrono::duration<double, std::micro>(t1 - t0).count();
    }
}

int32_t ASTRA_DSP_CALL astra_dsp_bake_shot_pcm16(
        const AstraDspBubbleParams *gun_params,
        const AstraDspDoomParams *doom_params,
        const AstraDspToneFilterParams *tone_params,
        float morph_x,
        float morph_y,
        float sample_rate,
        int32_t channels,
        int16_t *out_pcm16,
        int32_t max_frames) {
    if (!out_pcm16 || max_frames <= 0 || (channels != 1 && channels != 2)) {
        return 0;
    }
    const float sr = std::max(8000.0f, sample_rate);
    BubbleSynthContext synth(sr);
    DoomRigContext rig(sr);
    ToneFilterContext filter(sr);
    if (gun_params) synth.params = *gun_params;
    if (doom_params) rig.params = *doom_params;
    if (tone_params) {
        filter.params = *tone_params;
        filter.ensure_coefficients();
    }
    synth.trigger(1.0f, -1);

    const float mx = clamp_f(morph_x, 0.0f, 1.0f);
    const float my = clamp_f(morph_y, 0.0f, 1.0f);
    const int32_t fade_samples = std::min<int32_t>(220, max_frames / 4);

    for (int32_t i = 0; i < max_frames; ++i) {
        float clean_l = 0.0f, clean_r = 0.0f, tr = 0.0f;
        synth.process_sample(clean_l, clean_r, tr);

        float stage1_l = clean_l, stage1_r = clean_r;
        if (mx > 0.001f) {
            float doom_l = 0.0f, doom_r = 0.0f;
            rig.process_sample(clean_l, clean_r, doom_l, doom_r);
            stage1_l = lerp_f(clean_l, doom_l, mx);
            stage1_r = lerp_f(clean_r, doom_r, mx);
        }

        float final_l = stage1_l, final_r = stage1_r;
        if (my > 0.001f) {
            const float chip = filter.process_sample(stage1_l, stage1_r);
            final_l = lerp_f(stage1_l, chip, my);
            final_r = lerp_f(stage1_r, chip, my);
        }

        float fade = 1.0f;
        if (fade_samples > 0 && i >= max_frames - fade_samples) {
            fade = static_cast<float>(max_frames - i) / static_cast<float>(fade_samples);
        }

        const float out_l = fast_tanh(final_l) * fade;
        const float out_r = fast_tanh(final_r) * fade;
        if (channels == 1) {
            const float m = clamp_f(0.5f * (out_l + out_r), -1.0f, 1.0f);
            out_pcm16[i] = static_cast<int16_t>(std::round(m * 32767.0f));
        } else {
            out_pcm16[i * 2 + 0] = static_cast<int16_t>(std::round(clamp_f(out_l, -1.0f, 1.0f) * 32767.0f));
            out_pcm16[i * 2 + 1] = static_cast<int16_t>(std::round(clamp_f(out_r, -1.0f, 1.0f) * 32767.0f));
        }
    }
    return max_frames;
}
