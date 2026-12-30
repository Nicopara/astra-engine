#pragma once

#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/audio/audio_stream.h"

#include <cstdint>

class OpenALBackend {
public:
	struct SourceHandle {
		uint32_t source_id = 0;
		uint32_t filter_id = 0;
		bool has_buffer = false;
	};

	// EAX reverb values applied to the listener slot, decoupled from the Vercidium SDK type.
	struct ListenerReverb {
		float diffusion = 0.0f;
		float gain = 0.0f;
		float gainLF = 0.0f;
		float gainHF = 0.0f;
		float decayTime = 1.0f;
		float decayLFRatio = 1.0f;
		float decayHFRatio = 1.0f;
		float reflectionsDelay = 0.0f;
		float reflectionsGain = 0.0f;
		float lateReverbGain = 0.0f;
		float lateReverbDelay = 0.0f;
		float echoTime = 0.1f;
		float echoDepth = 0.0f;
		float modulationTime = 1.0f;
		float modulationDepth = 0.0f;
		float airAbsorptionGainHF = 1.0f;
		float hfReference = 1000.0f;
		float lfReference = 250.0f;
		float roomRolloffFactor = 0.0f;
		bool decayHFLimit = true;
	};

	bool initialize(bool p_enable_hrtf, float p_master_volume, float p_meters_per_unit, float p_speed_of_sound, const String &p_device_name = String());
	void shutdown();

	bool is_available() const { return device != nullptr && context != nullptr; }
	bool is_hrtf_enabled() const { return hrtf_enabled; }

	void set_master_volume(float p_volume);
	void update_listener(const Vector3 &p_pos, const Vector3 &p_forward, const Vector3 &p_up);
	void apply_listener_reverb(const ListenerReverb &p_reverb);
	void process_context();

	// The OpenAL buffer of a decoded stream, by AstraAudioDecodeQueue::stream_key; 0 when not decoded yet.
	uint32_t find_stream_buffer(const String &p_key) const;
	// Uploads decoded 16-bit stereo PCM as the buffer of p_key (the decode itself is not done here).
	uint32_t create_stream_buffer(const String &p_key, const int16_t *p_pcm, uint32_t p_sample_count, int p_mix_rate);
	uint32_t create_pcm_buffer(const uint8_t *p_data, int p_byte_len, int p_channels, int p_sample_rate);

	bool spawn_one_shot(uint32_t p_buffer, const Vector3 &p_pos, float p_gain_linear, float p_pitch, float p_min_dist, float p_max_dist, float p_gain_lf, float p_gain_hf, SourceHandle &r_out);
	bool create_persistent_source(uint32_t p_buffer, const Vector3 &p_pos, bool p_looping, float p_gain_linear, float p_pitch, float p_min_dist, float p_max_dist, SourceHandle &r_out);
	void update_source(const SourceHandle &p_src, const Vector3 &p_pos, float p_gain_linear, float p_pitch, float p_max_dist);
	void set_source_buffer(SourceHandle &p_src, uint32_t p_buffer, bool p_looping);
	void play_source(const SourceHandle &p_src);
	void stop_source(const SourceHandle &p_src);
	bool is_source_playing(const SourceHandle &p_src) const;
	bool is_source_finished(const SourceHandle &p_src) const;
	void update_source_filter(const SourceHandle &p_src, float p_gain_lf, float p_gain_hf);
	void destroy_source(SourceHandle &p_src);

private:
	void *lib_handle = nullptr;
	void *device = nullptr;
	void *context = nullptr;
	bool hrtf_enabled = false;

	uint32_t reverb_slot = 0;
	uint32_t reverb_effect = 0;
	uint32_t full_filter = 0;

	HashMap<String, uint32_t> stream_buffers;
	LocalVector<uint32_t> owned_buffers;

	// ALC
	void *(*alcOpenDevice)(const char *devicename) = nullptr;
	int8_t (*alcCloseDevice)(void *device) = nullptr;
	void *(*alcCreateContext)(void *device, const int *attrlist) = nullptr;
	int8_t (*alcMakeContextCurrent)(void *context) = nullptr;
	void (*alcProcessContext)(void *context) = nullptr;
	void (*alcDestroyContext)(void *context) = nullptr;
	int8_t (*alcIsExtensionPresent)(void *device, const char *extname) = nullptr;
	void *(*alcGetProcAddress)(void *device, const char *funcname) = nullptr;
	int8_t (*alcResetDeviceSOFT)(void *device, const int *attribs) = nullptr;

	// AL
	void (*alListenerf)(int param, float value) = nullptr;
	void (*alListenerfv)(int param, const float *values) = nullptr;
	void (*alSpeedOfSound)(float value) = nullptr;
	void (*alDistanceModel)(int value) = nullptr;
	void (*alGenBuffers)(int n, uint32_t *buffers) = nullptr;
	void (*alDeleteBuffers)(int n, const uint32_t *buffers) = nullptr;
	void (*alBufferData)(uint32_t buffer, int format, const void *data, int size, int freq) = nullptr;
	void (*alGenSources)(int n, uint32_t *sources) = nullptr;
	void (*alDeleteSources)(int n, const uint32_t *sources) = nullptr;
	void (*alSourcei)(uint32_t source, int param, int value) = nullptr;
	void (*alSourcef)(uint32_t source, int param, float value) = nullptr;
	void (*alSourcefv)(uint32_t source, int param, const float *values) = nullptr;
	void (*alSource3i)(uint32_t source, int param, int v1, int v2, int v3) = nullptr;
	void (*alGetSourcei)(uint32_t source, int param, int *value) = nullptr;
	void (*alSourcePlay)(uint32_t source) = nullptr;
	void (*alSourceStop)(uint32_t source) = nullptr;
	void *(*alGetProcAddress)(const char *fname) = nullptr;

	// EFX
	void (*alGenEffects)(int n, uint32_t *effects) = nullptr;
	void (*alDeleteEffects)(int n, const uint32_t *effects) = nullptr;
	void (*alEffecti)(uint32_t effect, int param, int iValue) = nullptr;
	void (*alEffectf)(uint32_t effect, int param, float flValue) = nullptr;
	void (*alGenAuxiliaryEffectSlots)(int n, uint32_t *slots) = nullptr;
	void (*alDeleteAuxiliaryEffectSlots)(int n, const uint32_t *slots) = nullptr;
	void (*alAuxiliaryEffectSloti)(uint32_t slot, int param, int iValue) = nullptr;
	void (*alAuxiliaryEffectSlotf)(uint32_t slot, int param, float flValue) = nullptr;
	void (*alGenFilters)(int n, uint32_t *filters) = nullptr;
	void (*alDeleteFilters)(int n, const uint32_t *filters) = nullptr;
	void (*alFilteri)(uint32_t filter, int param, int iValue) = nullptr;
	void (*alFilterf)(uint32_t filter, int param, float flValue) = nullptr;

	bool load_library();
	void apply_source_filters(uint32_t p_source_id, uint32_t p_filter_id) const;
};
