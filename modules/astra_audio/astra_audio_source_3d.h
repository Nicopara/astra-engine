#pragma once

#include "scene/3d/node_3d.h"
#include "scene/resources/audio/audio_stream.h"

#include <cstdint>

class AstraAudioSource3D : public Node3D {
	GDCLASS(AstraAudioSource3D, Node3D);

private:
	Ref<AudioStream> stream;
	float volume_db = 0.0f;
	float pitch_scale = 1.0f;
	bool loop = false;
	bool play_on_awake = false;
	float min_distance = 1.0f;
	float max_distance = 60.0f;
	bool auto_track_transform = true;

	uint64_t voice_handle = 0;

	void _ensure_voice();
	void _sync_voice();
	void _destroy_voice();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	AstraAudioSource3D();
	~AstraAudioSource3D();

	void set_stream(const Ref<AudioStream> &p_stream);
	Ref<AudioStream> get_stream() const { return stream; }

	void set_volume_db(float p_volume_db);
	float get_volume_db() const { return volume_db; }

	void set_pitch_scale(float p_pitch);
	float get_pitch_scale() const { return pitch_scale; }

	void set_loop(bool p_loop);
	bool is_loop() const { return loop; }

	void set_play_on_awake(bool p_play_on_awake);
	bool is_play_on_awake() const { return play_on_awake; }

	void set_min_distance(float p_min_distance);
	float get_min_distance() const { return min_distance; }

	void set_max_distance(float p_max_distance);
	float get_max_distance() const { return max_distance; }

	void set_auto_track_transform(bool p_enabled);
	bool is_auto_track_transform() const { return auto_track_transform; }

	void play();
	bool play_one_shot(const Ref<AudioStream> &p_clip, float p_volume_scale = 1.0f);
	void stop();
	bool is_playing() const;
	Dictionary get_muffling(bool p_wait_for_raytrace = false);
};
