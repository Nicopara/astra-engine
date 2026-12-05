#include "astra_audio_source_3d.h"

#include "astra_audio_server.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

#include <cmath>

AstraAudioSource3D::AstraAudioSource3D() {
	set_notify_transform(true);
}

AstraAudioSource3D::~AstraAudioSource3D() {
	_destroy_voice();
}

void AstraAudioSource3D::_ensure_voice() {
	if (voice_handle != 0 || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	AstraAudioServer *srv = AstraAudioServer::get_singleton();
	if (!srv) {
		return;
	}
	Vector3 pos = is_inside_tree() ? get_global_position() : get_position();
	voice_handle = srv->create_voice(pos, loop, volume_db, pitch_scale, min_distance, max_distance);
	if (voice_handle != 0 && stream.is_valid()) {
		srv->set_voice_stream(voice_handle, stream, loop);
	}
}

void AstraAudioSource3D::_sync_voice() {
	if (voice_handle == 0) {
		return;
	}
	AstraAudioServer *srv = AstraAudioServer::get_singleton();
	if (!srv) {
		return;
	}
	Vector3 pos = is_inside_tree() ? get_global_position() : get_position();
	srv->update_voice(voice_handle, pos, volume_db, pitch_scale, max_distance);
}

void AstraAudioSource3D::_destroy_voice() {
	if (voice_handle != 0) {
		if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
			srv->destroy_voice(voice_handle);
		}
		voice_handle = 0;
	}
}

void AstraAudioSource3D::_notification(int p_what) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}

	switch (p_what) {
		case NOTIFICATION_READY: {
			if (play_on_awake && stream.is_valid()) {
				play();
			}
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			if (auto_track_transform && voice_handle != 0) {
				_sync_voice();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_destroy_voice();
		} break;
	}
}

void AstraAudioSource3D::set_stream(const Ref<AudioStream> &p_stream) {
	stream = p_stream;
	if (voice_handle != 0) {
		if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
			srv->set_voice_stream(voice_handle, stream, loop);
		}
	}
}

void AstraAudioSource3D::set_volume_db(float p_volume_db) {
	volume_db = p_volume_db;
	_sync_voice();
}

void AstraAudioSource3D::set_pitch_scale(float p_pitch) {
	pitch_scale = p_pitch;
	_sync_voice();
}

void AstraAudioSource3D::set_loop(bool p_loop) {
	loop = p_loop;
	if (voice_handle != 0) {
		if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
			srv->set_voice_stream(voice_handle, stream, loop);
		}
	}
}

void AstraAudioSource3D::set_play_on_awake(bool p_play_on_awake) {
	play_on_awake = p_play_on_awake;
}

void AstraAudioSource3D::set_min_distance(float p_min_distance) {
	min_distance = MAX(0.05f, p_min_distance);
}

void AstraAudioSource3D::set_max_distance(float p_max_distance) {
	max_distance = MAX(0.1f, p_max_distance);
	_sync_voice();
}

void AstraAudioSource3D::set_auto_track_transform(bool p_enabled) {
	auto_track_transform = p_enabled;
	set_notify_transform(p_enabled);
}

void AstraAudioSource3D::play() {
	if (Engine::get_singleton()->is_editor_hint() || stream.is_null()) {
		return;
	}
	_ensure_voice();
	_sync_voice();
	if (voice_handle != 0) {
		if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
			srv->play_voice(voice_handle);
		}
	}
}

bool AstraAudioSource3D::play_one_shot(const Ref<AudioStream> &p_clip, float p_volume_scale) {
	if (Engine::get_singleton()->is_editor_hint() || p_clip.is_null()) {
		return false;
	}
	AstraAudioServer *srv = AstraAudioServer::get_singleton();
	if (!srv) {
		return false;
	}
	float scale_db = p_volume_scale > 0.0001f ? (20.0f * std::log10(p_volume_scale)) : -80.0f;
	Vector3 pos = is_inside_tree() ? get_global_position() : get_position();
	return srv->play_one_shot(p_clip, pos, volume_db + scale_db, pitch_scale, min_distance, max_distance);
}

void AstraAudioSource3D::stop() {
	if (voice_handle != 0) {
		if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
			srv->stop_voice(voice_handle);
		}
	}
}

bool AstraAudioSource3D::is_playing() const {
	if (voice_handle == 0) {
		return false;
	}
	AstraAudioServer *srv = AstraAudioServer::get_singleton();
	return srv ? srv->is_voice_playing(voice_handle) : false;
}

Dictionary AstraAudioSource3D::get_muffling(bool p_wait_for_raytrace) {
	AstraAudioServer *srv = AstraAudioServer::get_singleton();
	if (!srv) {
		return Dictionary();
	}
	Vector3 pos = is_inside_tree() ? get_global_position() : get_position();
	return srv->query_muffling(pos, p_wait_for_raytrace);
}

void AstraAudioSource3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_stream", "stream"), &AstraAudioSource3D::set_stream);
	ClassDB::bind_method(D_METHOD("get_stream"), &AstraAudioSource3D::get_stream);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, "AudioStream"), "set_stream", "get_stream");

	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &AstraAudioSource3D::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &AstraAudioSource3D::get_volume_db);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,0.1,suffix:dB"), "set_volume_db", "get_volume_db");

	ClassDB::bind_method(D_METHOD("set_pitch_scale", "pitch_scale"), &AstraAudioSource3D::set_pitch_scale);
	ClassDB::bind_method(D_METHOD("get_pitch_scale"), &AstraAudioSource3D::get_pitch_scale);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pitch_scale", PROPERTY_HINT_RANGE, "0.01,4,0.01"), "set_pitch_scale", "get_pitch_scale");

	ClassDB::bind_method(D_METHOD("set_loop", "loop"), &AstraAudioSource3D::set_loop);
	ClassDB::bind_method(D_METHOD("is_loop"), &AstraAudioSource3D::is_loop);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "is_loop");

	ClassDB::bind_method(D_METHOD("set_play_on_awake", "play_on_awake"), &AstraAudioSource3D::set_play_on_awake);
	ClassDB::bind_method(D_METHOD("is_play_on_awake"), &AstraAudioSource3D::is_play_on_awake);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "play_on_awake"), "set_play_on_awake", "is_play_on_awake");

	ClassDB::bind_method(D_METHOD("set_min_distance", "min_distance"), &AstraAudioSource3D::set_min_distance);
	ClassDB::bind_method(D_METHOD("get_min_distance"), &AstraAudioSource3D::get_min_distance);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_distance", PROPERTY_HINT_RANGE, "0.05,100,0.05,suffix:m"), "set_min_distance", "get_min_distance");

	ClassDB::bind_method(D_METHOD("set_max_distance", "max_distance"), &AstraAudioSource3D::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &AstraAudioSource3D::get_max_distance);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "0.1,500,0.5,suffix:m"), "set_max_distance", "get_max_distance");

	ClassDB::bind_method(D_METHOD("set_auto_track_transform", "enabled"), &AstraAudioSource3D::set_auto_track_transform);
	ClassDB::bind_method(D_METHOD("is_auto_track_transform"), &AstraAudioSource3D::is_auto_track_transform);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_track_transform"), "set_auto_track_transform", "is_auto_track_transform");

	ClassDB::bind_method(D_METHOD("play"), &AstraAudioSource3D::play);
	ClassDB::bind_method(D_METHOD("play_one_shot", "clip", "volume_scale"), &AstraAudioSource3D::play_one_shot, DEFVAL(1.0f));
	ClassDB::bind_method(D_METHOD("stop"), &AstraAudioSource3D::stop);
	ClassDB::bind_method(D_METHOD("is_playing"), &AstraAudioSource3D::is_playing);
	ClassDB::bind_method(D_METHOD("get_muffling", "wait_for_raytrace"), &AstraAudioSource3D::get_muffling, DEFVAL(false));
}
