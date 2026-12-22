#pragma once

#include "astra_particles_gpu.h"
#include "astra_particles_types.h"

#include "core/math/transform_3d.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/variant/variant.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

class RenderingServer;

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
#include "modules/astra_physx_abi/astra_physx_abi.h"
#endif

#include <atomic>

class WindServer;
class AstraGravityServer;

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

// Worker-thread block processing of the forces and motion of one emitter. An emitter takes it only
// while it holds at least ASTRA_PARTICLE_BLOCK_MIN_PARTICLES live particles and the WorkerThreadPool
// has at least ASTRA_PARTICLE_BLOCK_MIN_THREADS threads. Below either limit its step is serial.
constexpr uint32_t ASTRA_PARTICLE_BLOCK_MIN_PARTICLES = 4096;
constexpr uint32_t ASTRA_PARTICLE_BLOCK_MIN_THREADS = 2;
// Particles per block. A block reads and writes only its own particles.
constexpr uint32_t ASTRA_PARTICLE_BLOCK_SIZE = 2048;

// Inputs of the force stage for one emitter during one step. Derived once on the issuing thread,
// then read by every block.
struct AstraParticleForceParams {
	Vector3 grav_acc;
	Vector3 wind_vel;
	Vector3 vortex_origin;
	Vector3 vortex_axis;
	Vector3 attractor_position;
	const WindServer *wind_srv = nullptr;
	const AstraGravityServer *grav_srv = nullptr;
	float gravity_scale = 1.0f;
	float wind_scale = 0.0f;
	float turb_freq = 0.0f;
	float turb_str = 0.0f;
	float turb_phase = 0.0f;
	float vortex_strength = 0.0f;
	float attractor_strength = 0.0f;
	float drag = 0.0f;
	float dt = 0.0f;
	bool use_gravity = false;
	bool use_wind = false;
	bool use_turb = false;
	bool use_vortex = false;
	bool use_attractor = false;
	bool use_drag = false;
};

// Shared by the issuing thread and the worker threads during the block pass of one step. It lives in
// the emitter, so a step allocates nothing for it.
struct AstraParticleBlockContext {
	AstraParticleForceParams params;
	AstraParticleSoABuffer *soa = nullptr;
	uint32_t count = 0;
	float dt = 0.0f;
	uint64_t issue_us = 0; // Ticks taken just before the group is issued.
	// Ticks of the latest finished block. Written by the workers and read by the issuing thread,
	// which waits for the whole group first.
	std::atomic<uint64_t> last_block_us{ 0 };
};

// Result of the PhysX collision ray of one particle in one step.
struct AstraParticleRayHit {
	Vector3 position;
	Vector3 normal;
	bool hit = false;
};

struct AstraParticleEmitter {
	uint32_t id = 0;
	AstraParticleArchetypeDesc desc;
	AstraParticleSoABuffer particles;

	// Worker-thread block pass of the step in progress: the group once it is issued (negative when
	// the emitter has no blocks in this step) and what its blocks share.
	WorkerThreadPool::GroupID block_group = -1;
	AstraParticleBlockContext block_ctx;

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
	// MultiMesh instances allocated so far. The allocation grows to the most particles the emitter has
	// had (in powers of two), so the buffer uploaded each frame follows the live count, not max_particles.
	uint32_t mm_allocated = 0;
	// Instances written to render_buffer by the last sync; those past the live count are zeroed.
	uint32_t mm_written = 0;
	// Kept between frames so that a sync allocates nothing once the MultiMesh stops growing.
	PackedFloat32Array render_buffer;
	// Hidden (inactive, muted, left out by solo or culled by distance): the MultiMesh draws nothing and
	// no sync runs until the emitter is visible again.
	bool render_hidden = false;
	// The particles changed outside a simulation step (burst, clear, new descriptor). A paused emitter
	// keeps its last upload unless this is set.
	bool render_dirty = true;
	// Loaded copies of desc.render_mesh_path / desc.render_material_path. The Ref keeps each
	// resource alive while its RID is attached to the MultiMesh and instance.
	Ref<Mesh> render_mesh;
	Ref<Material> render_material;
	String loaded_mesh_path;
	String loaded_material_path;
	LocalVector<Vector3> ribbon_trail_points;
	// Ribbon surface: built for ribbon_capacity particles (two vertices each) and updated in place until the
	// trail outgrows it (_sync_ribbon). The byte buffers mirror its vertex and attribute streams.
	uint32_t ribbon_capacity = 0;
	uint32_t ribbon_written = 0;
	uint32_t ribbon_vertex_stride = 0;
	uint32_t ribbon_attrib_stride = 0;
	uint32_t ribbon_color_offset = 0;
	uint32_t ribbon_uv_offset = 0;
	uint64_t ribbon_surface_builds = 0;
	Vector<uint8_t> ribbon_vertex_bytes;
	Vector<uint8_t> ribbon_attrib_bytes;

	double spawn_us = 0.0;
	double force_us = 0.0;
	double collide_us = 0.0;
	double render_us = 0.0;

	// Wall-clock cost of the last simulation step for this emitter and its smoothed average, in
	// microseconds. sim_us is the part measured around _step_emitter, which runs on a worker thread
	// when a step is parallelised; last_step_us adds the main-thread pass of the same step.
	// For an emitter on the block path, spawn_us is the spawn stage on the issuing thread, force_us
	// the time from issuing the blocks to the last one finishing, and collide_us the serial tail.
	uint64_t sim_us = 0;
	uint64_t last_step_us = 0;
	double avg_step_us = 0.0;

	LocalVector<AstraParticleEvent> pending_events;
	LocalVector<Vector3> pending_sub_spawns_death;
	LocalVector<Vector3> pending_sub_spawns_collide;

	// PhysX collision of the step in progress. The simulation stage only moves the particles of an
	// emitter that collides with PhysX and sets physx_collide_pending; step() then casts the rays of
	// every such emitter in one batch on its own thread and resolves them (_stage_physx_collide).
	// ray_hits is indexed by particle.
	bool physx_collide_pending = false;
	LocalVector<AstraParticleRayHit> ray_hits;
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

	bool particle_blocks_enabled = true;
	uint32_t last_block_emitters = 0;
	// Kept as a member so that naming the group task of each step copies no string.
	String block_task_name = "AstraParticlesBlocks";

	// PhysX collision rays of the last step: how many were cast, and in how many ABI calls (one per
	// step at most).
	uint32_t last_physx_rays = 0;
	uint32_t last_physx_ray_batches = 0;
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	// Scratch of _cast_collision_rays(), kept between steps.
	LocalVector<AstraRayQuery> collision_rays;
	LocalVector<AstraRayHitResult> collision_ray_results;
	LocalVector<uint64_t> collision_ray_owners; // Emitter index in the high 32 bits, particle index in the low ones.
#endif

	static float _quality_budget_multiplier(AstraParticleQualityTier p_tier);
	static uint32_t _pcg32(uint32_t &r_state);
	static float _rand_float(uint32_t &r_state, float p_min, float p_max);
	static Vector3 _sample_emitter_shape(const AstraParticleArchetypeDesc &p_desc, uint32_t &r_state, Vector3 &r_out_dir);

	bool _begin_step(AstraParticleEmitter *p_emitter, bool p_solo_active);
	void _step_emitter(AstraParticleEmitter *p_emitter, double p_delta, bool p_solo_active);
	void _stage_spawn(AstraParticleEmitter *p_emitter, double p_delta);
	void _stage_forces(AstraParticleEmitter *p_emitter, double p_delta);
	void _get_force_params(const AstraParticleEmitter *p_emitter, double p_delta, AstraParticleForceParams &r_params) const;
	static void _forces_range(const AstraParticleForceParams &p_params, AstraParticleSoABuffer &r_soa, uint32_t p_begin, uint32_t p_end);
	static void _integrate_range(AstraParticleSoABuffer &r_soa, float p_dt, uint32_t p_begin, uint32_t p_end);
	static void _record_death(AstraParticleEmitter *p_emitter, uint32_t p_index);
	bool _uses_physx_collide(const AstraParticleEmitter *p_emitter) const;
	static bool _apply_physx_hit(AstraParticleEmitter *p_emitter, uint32_t p_index, const AstraParticleRayHit &p_hit, bool p_sub_on_collide);
	static bool _collide_plane(AstraParticleEmitter *p_emitter, uint32_t p_index, bool p_sub_on_collide);
	void _cast_collision_rays();
	void _stage_physx_collide(AstraParticleEmitter *p_emitter);
	static void _apply_life_curves(AstraParticleEmitter *p_emitter, uint32_t p_index);
	void _stage_integrate_collide(AstraParticleEmitter *p_emitter, double p_delta);
	void _stage_resolve(AstraParticleEmitter *p_emitter);
	void _sync_render_if_visible(AstraParticleEmitter *p_emitter);
	void _stage_sync_render(AstraParticleEmitter *p_emitter);
	void _sync_ribbon(AstraParticleEmitter *p_emitter, RenderingServer *p_rs);
	void _ensure_render_resources(AstraParticleEmitter *p_emitter);
	void _apply_render_assets(AstraParticleEmitter *p_emitter);
	void _free_render_resources(AstraParticleEmitter *p_emitter);
	void _push_event(const AstraParticleEvent &p_ev);

	static void _worker_step_callback(void *p_userdata, uint32_t p_index);

	struct WorkerContext {
		AstraParticlesEcsWorld *world = nullptr;
		double delta = 0.0;
		bool solo_active = false;
	};

	bool _use_blocks(const AstraParticleEmitter *p_emitter) const;
	bool _step_with_blocks(double p_delta, bool p_solo_active);
	void _issue_blocks(AstraParticleEmitter *p_emitter, double p_delta);
	static void _worker_block_callback(void *p_userdata, uint32_t p_block);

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

	// Off switches every emitter to the serial step. On, an emitter above the block threshold and
	// not sampling the wind server per particle runs its forces and motion on worker threads.
	void set_particle_blocks_enabled(bool p_enabled) { particle_blocks_enabled = p_enabled; }
	bool is_particle_blocks_enabled() const { return particle_blocks_enabled; }
	// Number of emitters whose forces and motion ran on worker threads in the last step.
	uint32_t get_last_block_emitters() const { return last_block_emitters; }
	// PhysX collision rays cast in the last step, and the number of ABI calls that cast them.
	uint32_t get_last_physx_rays() const { return last_physx_rays; }
	uint32_t get_last_physx_ray_batches() const { return last_physx_ray_batches; }

	void step(double p_delta);

	AstraParticleTelemetry get_telemetry() const { return last_telemetry; }
	void get_emitter_ids(LocalVector<uint32_t> &r_ids) const;
	bool get_emitter_audit(uint32_t p_id, AstraParticleEmitterAudit &r_out) const;
	bool get_emitter_timing(uint32_t p_id, AstraParticleEmitterTiming &r_out) const;
	uint32_t poll_events(AstraParticleEvent *p_out, uint32_t p_max_events);
};
