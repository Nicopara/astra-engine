#pragma once

#include "astra_particles_gpu.h"
#include "astra_particles_types.h"

#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/variant/variant.h"

#include <atomic>

struct AstraParticleSoABuffer {
	LocalVector<Vector3> pos;
	LocalVector<Vector3> prev_pos;
	LocalVector<Vector3> vel;
	LocalVector<Vector3> accel;
	LocalVector<float> age;
	LocalVector<float> lifetime;
	LocalVector<float> size;
	LocalVector<float> rot;
	LocalVector<float> angular_vel;
	LocalVector<Color> color;
	LocalVector<uint32_t> seed;

	uint32_t count = 0;
	uint32_t capacity = 0;

	void reserve(uint32_t p_capacity);
	void clear();
	uint32_t spawn_one(const Vector3 &p_pos, const Vector3 &p_vel, float p_lifetime, float p_size, const Color &p_color, uint32_t p_seed);
	void swap_remove(uint32_t p_index);
	uint64_t get_memory_bytes() const;
};

struct AstraParticleEmitter {
	uint32_t id = 0;
	AstraParticleArchetypeDesc desc;
	AstraParticleSoABuffer particles;

	Transform3D world_transform;
	Vector3 prev_world_pos;
	float emit_accumulator = 0.0f;
	float distance_accumulator = 0.0f;
	uint32_t rng_state = 0x9E3779B9u;

	bool active = true;
	bool paused = false;
	bool muted = false;
	bool solo = false;
	bool culled = false;
	bool gpu_active = false;
	uint32_t significance_tier = 0;

	RID multimesh_rid;
	RID instance_rid;
	RID mesh_rid;
	RID ribbon_mesh_rid;
	RID ribbon_instance_rid;
	RID scenario_rid;
	bool render_resources_created = false;
	LocalVector<Vector3> ribbon_trail_points;

	double spawn_us = 0.0;
	double force_us = 0.0;
	double collide_us = 0.0;
	double render_us = 0.0;

	// Wall-clock cost of the last simulation step for this emitter and its smoothed average, in
	// microseconds. sim_us is the part measured around _step_emitter, which runs on a worker thread
	// when a step is parallelised; last_step_us adds the main-thread pass of the same step.
	uint64_t sim_us = 0;
	uint64_t last_step_us = 0;
	double avg_step_us = 0.0;

	LocalVector<AstraParticleEvent> pending_events;
	LocalVector<Vector3> pending_sub_spawns_death;
	LocalVector<Vector3> pending_sub_spawns_collide;
};

// Per-emitter timing snapshot. step_* cover everything step() spends on the emitter; render_*
// only its indirect GPU draw submission, so an emitter drawn another way reports zero there.
// A zero last_* value means no sample has been taken yet.
struct AstraParticleEmitterTiming {
	uint32_t emitter_id = 0;
	uint32_t particles = 0;
	uint64_t last_step_us = 0;
	double avg_step_us = 0.0;
	uint64_t last_render_us = 0;
	double avg_render_us = 0.0;
};

class AstraParticlesEcsWorld {
public:
	static constexpr uint32_t MAX_EVENT_RING = 2048;

private:
	LocalVector<AstraParticleEmitter *> emitters;
	HashMap<uint32_t, uint32_t> id_to_index;
	uint32_t next_emitter_id = 1;

	AstraParticleQualityTier global_quality_tier = ASTRA_PARTICLE_QUALITY_HIGH;
	float global_quality_scale = 1.0f;
	Vector3 global_wind = Vector3(2.0f, 0.0f, 0.5f);
	double sim_time = 0.0;

	LocalVector<AstraParticleEvent> event_ring;
	uint32_t event_write_cursor = 0;
	uint32_t event_count = 0;

	AstraParticleTelemetry last_telemetry;
	bool headless_render_disabled = false;
	uint64_t physics_space_rid_u64 = 0;
	Vector3 camera_position;
	bool has_camera_context = false;
	AstraParticlesGpuBackend gpu_backend;

	static float _quality_budget_multiplier(AstraParticleQualityTier p_tier);
	static uint32_t _pcg32(uint32_t &r_state);
	static float _rand_float(uint32_t &r_state, float p_min, float p_max);
	static Vector3 _sample_emitter_shape(const AstraParticleArchetypeDesc &p_desc, uint32_t &r_state, Vector3 &r_out_dir);

	void _step_emitter(AstraParticleEmitter *p_emitter, double p_delta, bool p_solo_active);
	void _stage_spawn(AstraParticleEmitter *p_emitter, double p_delta, uint32_t p_budget_cap);
	void _stage_forces(AstraParticleEmitter *p_emitter, double p_delta);
	void _stage_integrate_collide(AstraParticleEmitter *p_emitter, double p_delta);
	void _stage_sync_render(AstraParticleEmitter *p_emitter);
	void _ensure_render_resources(AstraParticleEmitter *p_emitter);
	void _free_render_resources(AstraParticleEmitter *p_emitter);
	void _push_event(const AstraParticleEvent &p_ev);

	static void _worker_step_callback(void *p_userdata, uint32_t p_index);

	struct WorkerContext {
		AstraParticlesEcsWorld *world = nullptr;
		double delta = 0.0;
		bool solo_active = false;
	};

public:
	AstraParticlesEcsWorld() = default;
	~AstraParticlesEcsWorld();

	void set_headless_render_disabled(bool p_disabled) { headless_render_disabled = p_disabled; }
	bool is_headless_render_disabled() const { return headless_render_disabled; }
	void set_physics_space_rid(uint64_t p_space_u64) { physics_space_rid_u64 = p_space_u64; }
	void set_camera_position(const Vector3 &p_pos, bool p_enabled = true) { camera_position = p_pos; has_camera_context = p_enabled; }
	void invalidate_gpu_shaders() { gpu_backend.invalidate_shaders(); }
	AstraParticlesGpuBackend &get_gpu_backend() { return gpu_backend; }

	uint32_t create_emitter(const AstraParticleArchetypeDesc &p_desc);
	bool destroy_emitter(uint32_t p_id);
	AstraParticleEmitter *get_emitter(uint32_t p_id) const;

	bool set_emitter_transform(uint32_t p_id, const Transform3D &p_xform, RID p_scenario = RID());
	bool set_emitter_active(uint32_t p_id, bool p_active);
	bool set_emitter_paused(uint32_t p_id, bool p_paused);
	bool set_emitter_muted(uint32_t p_id, bool p_muted);
	bool set_emitter_solo(uint32_t p_id, bool p_solo);
	bool set_emitter_desc(uint32_t p_id, const AstraParticleArchetypeDesc &p_desc);
	bool emit_burst(uint32_t p_id, uint32_t p_count, const Vector3 *p_override_pos = nullptr);
	bool clear_emitter(uint32_t p_id);

	void set_global_quality_tier(AstraParticleQualityTier p_tier);
	AstraParticleQualityTier get_global_quality_tier() const { return global_quality_tier; }
	void set_global_quality_scale(float p_scale) { global_quality_scale = MAX(0.1f, MIN(2.0f, p_scale)); }
	float get_global_quality_scale() const { return global_quality_scale; }
	void set_global_wind(const Vector3 &p_wind) { global_wind = p_wind; }
	Vector3 get_global_wind() const { return global_wind; }

	void step(double p_delta);

	AstraParticleTelemetry get_telemetry() const { return last_telemetry; }
	void get_emitter_ids(LocalVector<uint32_t> &r_ids) const;
	bool get_emitter_audit(uint32_t p_id, AstraParticleEmitterAudit &r_out) const;
	bool get_emitter_timing(uint32_t p_id, AstraParticleEmitterTiming &r_out) const;
	uint32_t poll_events(AstraParticleEvent *p_out, uint32_t p_max_events);
};
