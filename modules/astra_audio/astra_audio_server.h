#pragma once

#include "astra_audio_decode_queue.h"
#include "openal_backend.h"
#include "vaudio_loader.h"

#include "core/object/object.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/typed_array.h"
#include "scene/main/node.h"
#include "scene/resources/audio/audio_stream.h"

#include <atomic>
#include <cstdint>

class AstraAudioServer : public Object {
	GDCLASS(AstraAudioServer, Object);

public:
	enum Material {
		MATERIAL_AIR = 0,
		MATERIAL_STONE,
		MATERIAL_CONCRETE,
		MATERIAL_CONCRETE_POLISHED,
		MATERIAL_BRICK,
		MATERIAL_WOOD_INDOOR,
		MATERIAL_WOOD_OUTDOOR,
		MATERIAL_DIRT,
		MATERIAL_GRASS,
		MATERIAL_GRAVEL,
		MATERIAL_SAND,
		MATERIAL_MUD,
		MATERIAL_SNOW,
		MATERIAL_ICE,
		MATERIAL_METAL,
		MATERIAL_GLASS,
		MATERIAL_WATER,
		MATERIAL_CLOTH,
		MATERIAL_GYPROCK,
		MATERIAL_TILE,
		MATERIAL_MARBLE,
		MATERIAL_FOLIAGE,
	};

private:
	enum PrimitiveKind {
		PRIM_PRISM,
		PRIM_SPHERE,
		PRIM_CAPSULE,
		PRIM_MESH,
		PRIM_VOXEL,
	};

	struct PrimRecord {
		PrimitiveKind kind = PRIM_PRISM;
		void *ptr = nullptr;
	};

	struct GeometryEntry {
		uint64_t id = 0;
		LocalVector<PrimRecord> primitives;
	};

	struct ActiveVoice {
		VAEmitter *emitter = nullptr;
		OpenALBackend::SourceHandle source;
		Vector3 position;
	};

	struct PersistentVoice {
		uint64_t id = 0;
		VAEmitter *emitter = nullptr;
		OpenALBackend::SourceHandle source;
		Vector3 position;
		float gain_linear = 1.0f;
		float pitch_scale = 1.0f;
		float min_distance = 1.0f;
		float max_distance = 60.0f;
		bool looping = false;
		// Stream still decoding (AstraAudioDecodeQueue key); its buffer is set when the decode finishes.
		String pending_key;
		// play_voice() came while the stream was decoding: play once the buffer is set.
		bool play_when_ready = false;
	};

	// A one-shot whose stream was still decoding; it plays when the decode finishes, if that is soon enough.
	struct PendingOneShot {
		String key;
		Vector3 position;
		float volume_db = 0.0f;
		float pitch_scale = 1.0f;
		float min_distance = 1.0f;
		float max_distance = 60.0f;
		uint64_t requested_usec = 0;
	};
	// A one-shot that waited longer than this for its decode is dropped instead of playing late.
	static constexpr uint64_t PENDING_ONE_SHOT_MAX_WAIT_USEC = 500000;
	// At most this many one-shots of one stream wait for its decode (a burst of the same sound plays once each).
	static constexpr int PENDING_ONE_SHOTS_PER_STREAM = 4;

	static AstraAudioServer *singleton;

	Mutex lock;
	VaudioAPI va;
	OpenALBackend playback;

	VAWorld *world = nullptr;
	VAEmitter *listener = nullptr;
	Vector3 listener_position;
	float master_volume = 1.0f;

	HashMap<uint64_t, GeometryEntry> geometries;
	LocalVector<ActiveVoice> active_voices;
	HashMap<uint64_t, PersistentVoice> persistent_voices;
	AstraAudioDecodeQueue decodes;
	LocalVector<PendingOneShot> pending_one_shots;
	HashSet<String> failed_stream_keys;

	uint64_t next_geometry_id = 1;
	uint64_t next_voice_id = 1;
	uint64_t total_plays = 0;
	double last_step_us = 0.0;
	std::atomic<bool> reverb_dirty{ false };
	std::atomic<bool> filters_dirty{ false };

#ifdef ASTRA_AUDIO_VERCIDIUM
	static void _on_world_reverb_updated(VAWorld *p_world);
	static void _on_listener_raytracing_complete(VAEmitter *p_emitter);

	static VAMaterialType _to_va_material(Material p_mat);
	static VAMatrix _to_va_matrix(const Transform3D &p_xf);
	static VAVector _to_va_vec(const Vector3 &p_v);
	static float _db_to_linear(float p_db);

	void _ensure_initialized();
	void _collect_node_primitives(Node *p_node, Material p_mat, bool p_recursive, LocalVector<PrimRecord> &r_out);
	void _destroy_primitive(const PrimRecord &p_prim);
	void _cleanup_finished_voices();
	void _sync_filters_and_reverb();
	uint32_t _stream_buffer_or_decode(const Ref<AudioStream> &p_stream, String &r_key);
	void _apply_finished_decodes();
	bool _spawn_one_shot(uint32_t p_buffer, const Vector3 &p_position, float p_volume_db, float p_pitch_scale, float p_min_distance, float p_max_distance);
#endif

protected:
	static void _bind_methods();

public:
	static AstraAudioServer *get_singleton() { return singleton; }

	AstraAudioServer();
	~AstraAudioServer();

	bool initialize(
			const Vector3 &p_world_size = Vector3(512, 256, 512),
			const Vector3 &p_world_center = Vector3(),
			bool p_enable_hrtf = true,
			bool p_enable_playback = true,
			float p_master_volume = 1.0f,
			const String &p_world_name = "AstraAudioWorld");
	void shutdown();

	bool is_initialized() const { return world != nullptr; }
	bool is_playback_active() const { return playback.is_available(); }
	bool is_hrtf_enabled() const { return playback.is_hrtf_enabled(); }

	void set_master_volume(float p_volume);
	float get_master_volume() const { return master_volume; }

	void update_listener(const Vector3 &p_position, const Vector3 &p_forward, const Vector3 &p_up);
	void step();
	void wait_for_raytracing();

	uint64_t add_box(const Vector3 &p_center, const Vector3 &p_size, const Basis &p_rotation, Material p_material);
	uint64_t add_voxel_chunk_mesh(const PackedVector3Array &p_triangle_vertices, const Transform3D &p_transform, Material p_material);
	uint64_t add_voxel_grid(int p_width, int p_height, int p_depth, float p_voxel_scale, const Transform3D &p_transform);
	bool set_voxel(uint64_t p_handle, int p_x, int p_y, int p_z, Material p_material, bool p_commit = true);
	bool set_voxels_bulk(uint64_t p_handle, const PackedInt32Array &p_materials, bool p_commit = true);
	uint64_t add_collider(Node *p_root, Material p_material, bool p_recursive = true);
	void update_geometry_transform(uint64_t p_handle, const Transform3D &p_transform);
	void remove_geometry(uint64_t p_handle);

	bool play_one_shot(
			const Ref<AudioStream> &p_stream,
			const Vector3 &p_position,
			float p_volume_db = 0.0f,
			float p_pitch_scale = 1.0f,
			float p_min_distance = 1.0f,
			float p_max_distance = 60.0f);

	bool play_one_shot_pcm(
			const PackedByteArray &p_pcm16_bytes,
			int p_channels,
			int p_sample_rate,
			const Vector3 &p_position,
			float p_volume_db = 0.0f,
			float p_pitch_scale = 1.0f,
			float p_min_distance = 1.0f,
			float p_max_distance = 60.0f);

	uint64_t create_voice(
			const Vector3 &p_position,
			bool p_loop = false,
			float p_volume_db = 0.0f,
			float p_pitch_scale = 1.0f,
			float p_min_distance = 1.0f,
			float p_max_distance = 60.0f);
	void set_voice_stream(uint64_t p_voice_handle, const Ref<AudioStream> &p_stream, bool p_loop = false);
	void update_voice(uint64_t p_voice_handle, const Vector3 &p_position, float p_volume_db = 0.0f, float p_pitch_scale = 1.0f, float p_max_distance = 60.0f);
	void play_voice(uint64_t p_voice_handle);
	void stop_voice(uint64_t p_voice_handle);
	bool is_voice_playing(uint64_t p_voice_handle) const;
	void destroy_voice(uint64_t p_voice_handle);

	// Decodes p_stream on a worker thread now, so its first play starts at once. True when it is ready already.
	bool prewarm_stream(const Ref<AudioStream> &p_stream);
	bool is_stream_ready(const Ref<AudioStream> &p_stream);
	int get_pending_decode_count();

	Dictionary query_muffling(const Vector3 &p_source_position, bool p_wait_for_raytrace = false);
	Dictionary get_stats() const;
};

VARIANT_ENUM_CAST(AstraAudioServer::Material);
