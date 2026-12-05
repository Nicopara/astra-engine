#include "openal_backend.h"

#include "core/os/os.h"
#include "servers/audio/audio_server.h"

#include <algorithm>
#include <cmath>

#ifdef WINDOWS_ENABLED
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {

constexpr int OAL_ALC_FALSE = 0;
constexpr int OAL_ALC_TRUE = 1;
constexpr int OAL_ALC_HRTF_SOFT = 0x1992;
constexpr int OAL_ALC_MAX_AUXILIARY_SENDS = 0x20003;

constexpr int OAL_AL_NONE = 0;
constexpr int OAL_AL_FALSE = 0;
constexpr int OAL_AL_TRUE = 1;
constexpr int OAL_AL_SOURCE_RELATIVE = 0x202;
constexpr int OAL_AL_PITCH = 0x1003;
constexpr int OAL_AL_POSITION = 0x1004;
constexpr int OAL_AL_LOOPING = 0x1007;
constexpr int OAL_AL_BUFFER = 0x1009;
constexpr int OAL_AL_GAIN = 0x100A;
constexpr int OAL_AL_ORIENTATION = 0x100F;
constexpr int OAL_AL_SOURCE_STATE = 0x1010;
constexpr int OAL_AL_PLAYING = 0x1012;
constexpr int OAL_AL_STOPPED = 0x1014;
constexpr int OAL_AL_REFERENCE_DISTANCE = 0x1020;
constexpr int OAL_AL_ROLLOFF_FACTOR = 0x1021;
constexpr int OAL_AL_MAX_DISTANCE = 0x1023;
constexpr int OAL_AL_SOURCE_SPATIALIZE_SOFT = 0x1214;
constexpr int OAL_AL_FORMAT_MONO16 = 0x1101;
constexpr int OAL_AL_FORMAT_STEREO16 = 0x1103;
constexpr int OAL_AL_DISTANCE_MODEL = 0xD000;
constexpr int OAL_AL_INVERSE_DISTANCE = 0xD001;
constexpr int OAL_AL_METERS_PER_UNIT = 0x20004;

// EFX
constexpr int OAL_AL_DIRECT_FILTER = 0x20005;
constexpr int OAL_AL_AUXILIARY_SEND_FILTER = 0x20006;
constexpr int OAL_AL_EFFECTSLOT_EFFECT = 0x0001;
constexpr int OAL_AL_EFFECTSLOT_GAIN = 0x0002;
constexpr int OAL_AL_EFFECT_TYPE = 0x8001;
constexpr int OAL_AL_EFFECT_EAXREVERB = 0x8000;
constexpr int OAL_AL_EAXREVERB_DENSITY = 0x0001;
constexpr int OAL_AL_EAXREVERB_DIFFUSION = 0x0002;
constexpr int OAL_AL_EAXREVERB_GAIN = 0x0003;
constexpr int OAL_AL_EAXREVERB_GAINHF = 0x0004;
constexpr int OAL_AL_EAXREVERB_GAINLF = 0x0005;
constexpr int OAL_AL_EAXREVERB_DECAY_TIME = 0x0006;
constexpr int OAL_AL_EAXREVERB_DECAY_HFRATIO = 0x0007;
constexpr int OAL_AL_EAXREVERB_DECAY_LFRATIO = 0x0008;
constexpr int OAL_AL_EAXREVERB_REFLECTIONS_GAIN = 0x0009;
constexpr int OAL_AL_EAXREVERB_REFLECTIONS_DELAY = 0x000A;
constexpr int OAL_AL_EAXREVERB_LATE_REVERB_GAIN = 0x000C;
constexpr int OAL_AL_EAXREVERB_LATE_REVERB_DELAY = 0x000D;
constexpr int OAL_AL_EAXREVERB_ECHO_TIME = 0x000F;
constexpr int OAL_AL_EAXREVERB_ECHO_DEPTH = 0x0010;
constexpr int OAL_AL_EAXREVERB_MODULATION_TIME = 0x0011;
constexpr int OAL_AL_EAXREVERB_MODULATION_DEPTH = 0x0012;
constexpr int OAL_AL_EAXREVERB_AIR_ABSORPTION_GAINHF = 0x0013;
constexpr int OAL_AL_EAXREVERB_HFREFERENCE = 0x0014;
constexpr int OAL_AL_EAXREVERB_LFREFERENCE = 0x0015;
constexpr int OAL_AL_EAXREVERB_ROOM_ROLLOFF_FACTOR = 0x0016;
constexpr int OAL_AL_EAXREVERB_DECAY_HFLIMIT = 0x0017;

constexpr int OAL_AL_FILTER_TYPE = 0x8001;
constexpr int OAL_AL_FILTER_LOWPASS = 0x0001;
constexpr int OAL_AL_LOWPASS_GAIN = 0x0001;
constexpr int OAL_AL_LOWPASS_GAINHF = 0x0002;

void *open_oal_lib(const char *p_name) {
#ifdef WINDOWS_ENABLED
	HMODULE h = LoadLibraryA(p_name);
	if (h) {
		return (void *)h;
	}
	String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	if (!exe_dir.is_empty()) {
		String full = exe_dir.path_join(String::utf8(p_name));
		h = LoadLibraryW((LPCWSTR)full.utf16().get_data());
		if (h) {
			return (void *)h;
		}
	}
	return nullptr;
#else
	void *h = dlopen(p_name, RTLD_NOW | RTLD_LOCAL);
	if (h) {
		return h;
	}
	String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	if (!exe_dir.is_empty()) {
		String full = exe_dir.path_join(String::utf8(p_name));
		h = dlopen(full.utf8().get_data(), RTLD_NOW | RTLD_LOCAL);
	}
	return h;
#endif
}

template <typename T>
bool load_oal_sym(void *p_handle, const char *p_name, T &r_fn) {
#ifdef WINDOWS_ENABLED
	FARPROC p = GetProcAddress((HMODULE)p_handle, p_name);
#else
	void *p = dlsym(p_handle, p_name);
#endif
	r_fn = reinterpret_cast<T>(p);
	return r_fn != nullptr;
}

inline int16_t float_to_pcm16(float s) {
	float c = CLAMP(s, -1.0f, 1.0f);
	return static_cast<int16_t>(c * 32767.0f);
}

} // namespace

bool OpenALBackend::load_library() {
	if (lib_handle) {
		return true;
	}

#ifdef WINDOWS_ENABLED
	const char *lib_name = "soft_oal.dll";
#elif defined(MACOS_ENABLED)
	const char *lib_name = "libopenal.1.dylib";
#else
	const char *lib_name = "libopenal.so.1";
#endif

	lib_handle = open_oal_lib(lib_name);
	if (!lib_handle) {
		return false;
	}

	bool ok = true;
	ok &= load_oal_sym(lib_handle, "alcOpenDevice", alcOpenDevice);
	ok &= load_oal_sym(lib_handle, "alcCloseDevice", alcCloseDevice);
	ok &= load_oal_sym(lib_handle, "alcCreateContext", alcCreateContext);
	ok &= load_oal_sym(lib_handle, "alcMakeContextCurrent", alcMakeContextCurrent);
	ok &= load_oal_sym(lib_handle, "alcProcessContext", alcProcessContext);
	ok &= load_oal_sym(lib_handle, "alcDestroyContext", alcDestroyContext);
	ok &= load_oal_sym(lib_handle, "alcIsExtensionPresent", alcIsExtensionPresent);
	ok &= load_oal_sym(lib_handle, "alcGetProcAddress", alcGetProcAddress);

	ok &= load_oal_sym(lib_handle, "alListenerf", alListenerf);
	ok &= load_oal_sym(lib_handle, "alListenerfv", alListenerfv);
	ok &= load_oal_sym(lib_handle, "alSpeedOfSound", alSpeedOfSound);
	ok &= load_oal_sym(lib_handle, "alDistanceModel", alDistanceModel);
	ok &= load_oal_sym(lib_handle, "alGenBuffers", alGenBuffers);
	ok &= load_oal_sym(lib_handle, "alDeleteBuffers", alDeleteBuffers);
	ok &= load_oal_sym(lib_handle, "alBufferData", alBufferData);
	ok &= load_oal_sym(lib_handle, "alGenSources", alGenSources);
	ok &= load_oal_sym(lib_handle, "alDeleteSources", alDeleteSources);
	ok &= load_oal_sym(lib_handle, "alSourcei", alSourcei);
	ok &= load_oal_sym(lib_handle, "alSourcef", alSourcef);
	ok &= load_oal_sym(lib_handle, "alSourcefv", alSourcefv);
	ok &= load_oal_sym(lib_handle, "alSource3i", alSource3i);
	ok &= load_oal_sym(lib_handle, "alGetSourcei", alGetSourcei);
	ok &= load_oal_sym(lib_handle, "alSourcePlay", alSourcePlay);
	ok &= load_oal_sym(lib_handle, "alSourceStop", alSourceStop);
	ok &= load_oal_sym(lib_handle, "alGetProcAddress", alGetProcAddress);

	if (!ok) {
#ifdef WINDOWS_ENABLED
		FreeLibrary((HMODULE)lib_handle);
#else
		dlclose(lib_handle);
#endif
		lib_handle = nullptr;
		return false;
	}
	return true;
}

bool OpenALBackend::initialize(bool p_enable_hrtf, float p_master_volume, float p_meters_per_unit, float p_speed_of_sound, const String &p_device_name) {
	if (is_available()) {
		return true;
	}
	if (!load_library()) {
		return false;
	}

	CharString dev_utf8 = p_device_name.utf8();
	device = alcOpenDevice(p_device_name.is_empty() ? nullptr : dev_utf8.get_data());
	if (!device) {
		return false;
	}

	const int attribs[] = {
		OAL_ALC_MAX_AUXILIARY_SENDS, 1,
		OAL_ALC_HRTF_SOFT, p_enable_hrtf ? OAL_ALC_TRUE : OAL_ALC_FALSE,
		0
	};
	context = alcCreateContext(device, attribs);
	if (!context) {
		alcCloseDevice(device);
		device = nullptr;
		return false;
	}
	alcMakeContextCurrent(context);

	alcResetDeviceSOFT = reinterpret_cast<int8_t (*)(void *, const int *)>(alcGetProcAddress(device, "alcResetDeviceSOFT"));
	if (!p_enable_hrtf && alcResetDeviceSOFT && alcIsExtensionPresent(device, "ALC_SOFT_HRTF")) {
		const int reset_attribs[] = {
			OAL_ALC_MAX_AUXILIARY_SENDS, 1,
			OAL_ALC_HRTF_SOFT, OAL_ALC_FALSE,
			0
		};
		alcResetDeviceSOFT(device, reset_attribs);
	}
	hrtf_enabled = p_enable_hrtf;

	// Load EFX extension functions via alGetProcAddress
	alGenEffects = reinterpret_cast<decltype(alGenEffects)>(alGetProcAddress("alGenEffects"));
	alDeleteEffects = reinterpret_cast<decltype(alDeleteEffects)>(alGetProcAddress("alDeleteEffects"));
	alEffecti = reinterpret_cast<decltype(alEffecti)>(alGetProcAddress("alEffecti"));
	alEffectf = reinterpret_cast<decltype(alEffectf)>(alGetProcAddress("alEffectf"));
	alGenAuxiliaryEffectSlots = reinterpret_cast<decltype(alGenAuxiliaryEffectSlots)>(alGetProcAddress("alGenAuxiliaryEffectSlots"));
	alDeleteAuxiliaryEffectSlots = reinterpret_cast<decltype(alDeleteAuxiliaryEffectSlots)>(alGetProcAddress("alDeleteAuxiliaryEffectSlots"));
	alAuxiliaryEffectSloti = reinterpret_cast<decltype(alAuxiliaryEffectSloti)>(alGetProcAddress("alAuxiliaryEffectSloti"));
	alAuxiliaryEffectSlotf = reinterpret_cast<decltype(alAuxiliaryEffectSlotf)>(alGetProcAddress("alAuxiliaryEffectSlotf"));
	alGenFilters = reinterpret_cast<decltype(alGenFilters)>(alGetProcAddress("alGenFilters"));
	alDeleteFilters = reinterpret_cast<decltype(alDeleteFilters)>(alGetProcAddress("alDeleteFilters"));
	alFilteri = reinterpret_cast<decltype(alFilteri)>(alGetProcAddress("alFilteri"));
	alFilterf = reinterpret_cast<decltype(alFilterf)>(alGetProcAddress("alFilterf"));

	alListenerf(OAL_AL_GAIN, MAX(0.0f, p_master_volume));
	alListenerf(OAL_AL_METERS_PER_UNIT, MAX(0.001f, p_meters_per_unit));
	alSpeedOfSound(MAX(1.0f, p_speed_of_sound));
	alDistanceModel(OAL_AL_INVERSE_DISTANCE);

	if (alGenFilters && alFilteri && alFilterf) {
		alGenFilters(1, &full_filter);
		if (full_filter != 0) {
			alFilteri(full_filter, OAL_AL_FILTER_TYPE, OAL_AL_FILTER_LOWPASS);
			alFilterf(full_filter, OAL_AL_LOWPASS_GAIN, 1.0f);
			alFilterf(full_filter, OAL_AL_LOWPASS_GAINHF, 1.0f);
		}
	}

	if (alGenEffects && alGenAuxiliaryEffectSlots && alEffecti && alAuxiliaryEffectSlotf) {
		alGenEffects(1, &reverb_effect);
		if (reverb_effect != 0) {
			alEffecti(reverb_effect, OAL_AL_EFFECT_TYPE, OAL_AL_EFFECT_EAXREVERB);
		}
		alGenAuxiliaryEffectSlots(1, &reverb_slot);
		if (reverb_slot != 0) {
			alAuxiliaryEffectSlotf(reverb_slot, OAL_AL_EFFECTSLOT_GAIN, 0.0f);
		}
	}

	return true;
}

void OpenALBackend::shutdown() {
	if (context) {
		alcMakeContextCurrent(context);
		for (uint32_t buf : owned_buffers) {
			if (buf != 0) {
				alDeleteBuffers(1, &buf);
			}
		}
		if (full_filter != 0 && alDeleteFilters) {
			alDeleteFilters(1, &full_filter);
		}
		if (reverb_slot != 0 && alDeleteAuxiliaryEffectSlots) {
			alDeleteAuxiliaryEffectSlots(1, &reverb_slot);
		}
		if (reverb_effect != 0 && alDeleteEffects) {
			alDeleteEffects(1, &reverb_effect);
		}
		alcMakeContextCurrent(nullptr);
		alcDestroyContext(context);
		context = nullptr;
	}
	owned_buffers.clear();
	stream_buffers.clear();
	full_filter = 0;
	reverb_slot = 0;
	reverb_effect = 0;

	if (device) {
		alcCloseDevice(device);
		device = nullptr;
	}
}

void OpenALBackend::set_master_volume(float p_volume) {
	if (!is_available()) {
		return;
	}
	alcMakeContextCurrent(context);
	alListenerf(OAL_AL_GAIN, MAX(0.0f, p_volume));
}

void OpenALBackend::update_listener(const Vector3 &p_pos, const Vector3 &p_forward, const Vector3 &p_up) {
	if (!is_available()) {
		return;
	}
	alcMakeContextCurrent(context);
	const float pos[3] = { (float)p_pos.x, (float)p_pos.y, (float)p_pos.z };
	const float orient[6] = {
		(float)p_forward.x, (float)p_forward.y, (float)p_forward.z,
		(float)p_up.x, (float)p_up.y, (float)p_up.z
	};
	alListenerfv(OAL_AL_POSITION, pos);
	alListenerfv(OAL_AL_ORIENTATION, orient);
}

void OpenALBackend::apply_listener_reverb(const VAEAXReverb *p_eax) {
	if (!is_available() || !p_eax || reverb_effect == 0 || reverb_slot == 0 || !alEffectf || !alEffecti || !alAuxiliaryEffectSloti || !alAuxiliaryEffectSlotf) {
		return;
	}
	alcMakeContextCurrent(context);
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_DENSITY, 0.5f); // Avoid OpenAL Soft realtime density static (issue #1229)
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_DIFFUSION, CLAMP(p_eax->diffusion, 0.0f, 1.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_GAIN, CLAMP(p_eax->gain, 0.0f, 1.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_GAINLF, CLAMP(p_eax->gainLF, 0.0f, 1.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_GAINHF, CLAMP(p_eax->gainHF, 0.0f, 1.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_DECAY_TIME, CLAMP(p_eax->decayTime, 0.1f, 20.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_DECAY_LFRATIO, CLAMP(p_eax->decayLFRatio, 0.1f, 2.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_DECAY_HFRATIO, CLAMP(p_eax->decayHFRatio, 0.1f, 2.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_REFLECTIONS_DELAY, CLAMP(p_eax->reflectionsDelay, 0.0f, 0.3f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_REFLECTIONS_GAIN, CLAMP(p_eax->reflectionsGain, 0.0f, 3.16f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_LATE_REVERB_GAIN, CLAMP(p_eax->lateReverbGain, 0.0f, 10.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_LATE_REVERB_DELAY, CLAMP(p_eax->lateReverbDelay, 0.0f, 0.1f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_ECHO_TIME, CLAMP(p_eax->echoTime, 0.075f, 0.25f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_ECHO_DEPTH, CLAMP(p_eax->echoDepth, 0.0f, 1.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_MODULATION_TIME, CLAMP(p_eax->modulationTime, 0.04f, 4.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_MODULATION_DEPTH, CLAMP(p_eax->modulationDepth, 0.0f, 1.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_AIR_ABSORPTION_GAINHF, CLAMP(p_eax->airAbsorptionGainHF, 0.892f, 1.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_HFREFERENCE, CLAMP(p_eax->hfReference, 1000.0f, 20000.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_LFREFERENCE, CLAMP(p_eax->lfReference, 20.0f, 1000.0f));
	alEffectf(reverb_effect, OAL_AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, CLAMP(p_eax->roomRolloffFactor, 0.0f, 10.0f));
	alEffecti(reverb_effect, OAL_AL_EAXREVERB_DECAY_HFLIMIT, p_eax->decayHFLimit ? OAL_AL_TRUE : OAL_AL_FALSE);

	alAuxiliaryEffectSloti(reverb_slot, OAL_AL_EFFECTSLOT_EFFECT, (int)reverb_effect);
	alAuxiliaryEffectSlotf(reverb_slot, OAL_AL_EFFECTSLOT_GAIN, 1.0f);
}

void OpenALBackend::process_context() {
	if (!is_available()) {
		return;
	}
	alcProcessContext(context);
}

uint32_t OpenALBackend::get_or_create_stream_buffer(const Ref<AudioStream> &p_stream) {
	if (!is_available() || p_stream.is_null()) {
		return 0;
	}

	uint64_t id = (uint64_t)p_stream->get_instance_id();
	if (uint32_t *cached = stream_buffers.getptr(id)) {
		return *cached;
	}

	Ref<AudioStreamPlayback> playback = p_stream->instantiate_playback();
	if (playback.is_null()) {
		return 0;
	}

	double mix_rate = AudioServer::get_singleton() ? AudioServer::get_singleton()->get_mix_rate() : 48000.0;
	if (mix_rate <= 0.0) {
		mix_rate = 48000.0;
	}

	const int chunk_frames = 8192;
	double length_sec = p_stream->get_length();
	int64_t max_frames = length_sec > 0.0
			? (int64_t)(length_sec * mix_rate) + chunk_frames
			: (int64_t)mix_rate * 60;

	LocalVector<AudioFrame> mix_buf;
	mix_buf.resize(chunk_frames);
	LocalVector<int16_t> pcm;

	playback->start(0.0);
	int64_t pulled = 0;
	while (pulled < max_frames) {
		int mixed = playback->mix(mix_buf.ptr(), 1.0f, chunk_frames);
		if (mixed <= 0) {
			break;
		}
		uint32_t old_size = pcm.size();
		pcm.resize(old_size + (uint32_t)mixed * 2);
		for (int i = 0; i < mixed; i++) {
			pcm[old_size + i * 2] = float_to_pcm16(mix_buf[i].left);
			pcm[old_size + i * 2 + 1] = float_to_pcm16(mix_buf[i].right);
		}
		pulled += mixed;
		if (mixed < chunk_frames) {
			break;
		}
	}
	playback->stop();

	if (pcm.is_empty()) {
		return 0;
	}

	alcMakeContextCurrent(context);
	uint32_t buf = 0;
	alGenBuffers(1, &buf);
	if (buf == 0) {
		return 0;
	}

	alBufferData(buf, OAL_AL_FORMAT_STEREO16, pcm.ptr(), (int)(pcm.size() * sizeof(int16_t)), (int)mix_rate);
	stream_buffers.insert(id, buf);
	owned_buffers.push_back(buf);
	return buf;
}

uint32_t OpenALBackend::create_pcm_buffer(const uint8_t *p_data, int p_byte_len, int p_channels, int p_sample_rate) {
	if (!is_available() || !p_data || p_byte_len <= 0 || p_sample_rate <= 0) {
		return 0;
	}
	int format = (p_channels == 2) ? OAL_AL_FORMAT_STEREO16 : OAL_AL_FORMAT_MONO16;
	alcMakeContextCurrent(context);
	uint32_t buf = 0;
	alGenBuffers(1, &buf);
	if (buf == 0) {
		return 0;
	}
	alBufferData(buf, format, p_data, p_byte_len, p_sample_rate);
	owned_buffers.push_back(buf);
	return buf;
}

void OpenALBackend::apply_source_filters(uint32_t p_source_id, uint32_t p_filter_id) const {
	if (p_filter_id != 0) {
		alSourcei(p_source_id, OAL_AL_DIRECT_FILTER, (int)p_filter_id);
	}
	if (reverb_slot != 0) {
		alSource3i(p_source_id, OAL_AL_AUXILIARY_SEND_FILTER, (int)reverb_slot, 0, full_filter ? (int)full_filter : OAL_AL_NONE);
	}
}

bool OpenALBackend::spawn_one_shot(uint32_t p_buffer, const Vector3 &p_pos, float p_gain_linear, float p_pitch, float p_min_dist, float p_max_dist, float p_gain_lf, float p_gain_hf, SourceHandle &r_out) {
	if (!is_available() || p_buffer == 0) {
		return false;
	}

	alcMakeContextCurrent(context);
	uint32_t src = 0;
	alGenSources(1, &src);
	if (src == 0) {
		return false;
	}

	alSourcei(src, OAL_AL_BUFFER, (int)p_buffer);
	alSourcei(src, OAL_AL_SOURCE_RELATIVE, OAL_AL_FALSE);
	alSourcei(src, OAL_AL_SOURCE_SPATIALIZE_SOFT, OAL_AL_TRUE);
	alSourcei(src, OAL_AL_LOOPING, OAL_AL_FALSE);
	alSourcef(src, OAL_AL_GAIN, MAX(0.0f, p_gain_linear));
	alSourcef(src, OAL_AL_PITCH, CLAMP(p_pitch, 0.01f, 8.0f));
	alSourcef(src, OAL_AL_REFERENCE_DISTANCE, MAX(0.05f, p_min_dist));
	alSourcef(src, OAL_AL_MAX_DISTANCE, MAX(0.1f, p_max_dist));
	alSourcef(src, OAL_AL_ROLLOFF_FACTOR, 1.0f);
	const float pos[3] = { (float)p_pos.x, (float)p_pos.y, (float)p_pos.z };
	alSourcefv(src, OAL_AL_POSITION, pos);

	uint32_t flt = 0;
	if (alGenFilters && alFilteri && alFilterf) {
		alGenFilters(1, &flt);
		if (flt != 0) {
			alFilteri(flt, OAL_AL_FILTER_TYPE, OAL_AL_FILTER_LOWPASS);
			alFilterf(flt, OAL_AL_LOWPASS_GAIN, CLAMP(p_gain_lf, 0.0f, 1.0f));
			alFilterf(flt, OAL_AL_LOWPASS_GAINHF, CLAMP(p_gain_hf, 0.0f, 1.0f));
		}
	}
	apply_source_filters(src, flt);
	alSourcePlay(src);

	r_out.source_id = src;
	r_out.filter_id = flt;
	r_out.has_buffer = true;
	return true;
}

bool OpenALBackend::create_persistent_source(uint32_t p_buffer, const Vector3 &p_pos, bool p_looping, float p_gain_linear, float p_pitch, float p_min_dist, float p_max_dist, SourceHandle &r_out) {
	if (!is_available()) {
		return false;
	}

	alcMakeContextCurrent(context);
	uint32_t src = 0;
	alGenSources(1, &src);
	if (src == 0) {
		return false;
	}

	if (p_buffer != 0) {
		alSourcei(src, OAL_AL_BUFFER, (int)p_buffer);
	}
	alSourcei(src, OAL_AL_SOURCE_RELATIVE, OAL_AL_FALSE);
	alSourcei(src, OAL_AL_SOURCE_SPATIALIZE_SOFT, OAL_AL_TRUE);
	alSourcei(src, OAL_AL_LOOPING, p_looping ? OAL_AL_TRUE : OAL_AL_FALSE);
	alSourcef(src, OAL_AL_GAIN, MAX(0.0f, p_gain_linear));
	alSourcef(src, OAL_AL_PITCH, CLAMP(p_pitch, 0.01f, 8.0f));
	alSourcef(src, OAL_AL_REFERENCE_DISTANCE, MAX(0.05f, p_min_dist));
	alSourcef(src, OAL_AL_MAX_DISTANCE, MAX(0.1f, p_max_dist));
	alSourcef(src, OAL_AL_ROLLOFF_FACTOR, 1.0f);
	const float pos[3] = { (float)p_pos.x, (float)p_pos.y, (float)p_pos.z };
	alSourcefv(src, OAL_AL_POSITION, pos);

	uint32_t flt = 0;
	if (alGenFilters && alFilteri && alFilterf) {
		alGenFilters(1, &flt);
		if (flt != 0) {
			alFilteri(flt, OAL_AL_FILTER_TYPE, OAL_AL_FILTER_LOWPASS);
			alFilterf(flt, OAL_AL_LOWPASS_GAIN, 1.0f);
			alFilterf(flt, OAL_AL_LOWPASS_GAINHF, 1.0f);
		}
	}
	apply_source_filters(src, flt);

	r_out.source_id = src;
	r_out.filter_id = flt;
	r_out.has_buffer = (p_buffer != 0);
	return true;
}

void OpenALBackend::update_source(const SourceHandle &p_src, const Vector3 &p_pos, float p_gain_linear, float p_pitch, float p_max_dist) {
	if (!is_available() || p_src.source_id == 0) {
		return;
	}
	alcMakeContextCurrent(context);
	const float pos[3] = { (float)p_pos.x, (float)p_pos.y, (float)p_pos.z };
	alSourcefv(p_src.source_id, OAL_AL_POSITION, pos);
	alSourcef(p_src.source_id, OAL_AL_GAIN, MAX(0.0f, p_gain_linear));
	alSourcef(p_src.source_id, OAL_AL_PITCH, CLAMP(p_pitch, 0.01f, 8.0f));
	alSourcef(p_src.source_id, OAL_AL_MAX_DISTANCE, MAX(0.1f, p_max_dist));
}

void OpenALBackend::set_source_buffer(SourceHandle &p_src, uint32_t p_buffer, bool p_looping) {
	if (!is_available() || p_src.source_id == 0) {
		return;
	}
	alcMakeContextCurrent(context);
	alSourceStop(p_src.source_id);
	alSourcei(p_src.source_id, OAL_AL_BUFFER, (int)p_buffer);
	alSourcei(p_src.source_id, OAL_AL_LOOPING, p_looping ? OAL_AL_TRUE : OAL_AL_FALSE);
	p_src.has_buffer = (p_buffer != 0);
}

void OpenALBackend::play_source(const SourceHandle &p_src) {
	if (!is_available() || p_src.source_id == 0 || !p_src.has_buffer) {
		return;
	}
	alcMakeContextCurrent(context);
	alSourcePlay(p_src.source_id);
}

void OpenALBackend::stop_source(const SourceHandle &p_src) {
	if (!is_available() || p_src.source_id == 0) {
		return;
	}
	alcMakeContextCurrent(context);
	alSourceStop(p_src.source_id);
}

bool OpenALBackend::is_source_playing(const SourceHandle &p_src) const {
	if (!is_available() || p_src.source_id == 0) {
		return false;
	}
	int state = 0;
	alGetSourcei(p_src.source_id, OAL_AL_SOURCE_STATE, &state);
	return state == OAL_AL_PLAYING;
}

bool OpenALBackend::is_source_finished(const SourceHandle &p_src) const {
	if (!is_available() || p_src.source_id == 0) {
		return true;
	}
	int state = 0;
	alGetSourcei(p_src.source_id, OAL_AL_SOURCE_STATE, &state);
	return state == OAL_AL_STOPPED;
}

void OpenALBackend::update_source_filter(const SourceHandle &p_src, float p_gain_lf, float p_gain_hf) {
	if (!is_available() || p_src.source_id == 0) {
		return;
	}
	alcMakeContextCurrent(context);
	if (p_src.filter_id != 0 && alFilterf) {
		alFilterf(p_src.filter_id, OAL_AL_LOWPASS_GAIN, CLAMP(p_gain_lf, 0.0f, 1.0f));
		alFilterf(p_src.filter_id, OAL_AL_LOWPASS_GAINHF, CLAMP(p_gain_hf, 0.0f, 1.0f));
	}
	apply_source_filters(p_src.source_id, p_src.filter_id);
}

void OpenALBackend::destroy_source(SourceHandle &p_src) {
	if (is_available() && p_src.source_id != 0) {
		alcMakeContextCurrent(context);
		alSourceStop(p_src.source_id);
		alSourcei(p_src.source_id, OAL_AL_BUFFER, 0);
		alDeleteSources(1, &p_src.source_id);
	}
	if (is_available() && p_src.filter_id != 0 && alDeleteFilters) {
		alDeleteFilters(1, &p_src.filter_id);
	}
	p_src.source_id = 0;
	p_src.filter_id = 0;
	p_src.has_buffer = false;
}
