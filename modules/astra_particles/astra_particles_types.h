#pragma once

#include "core/math/color.h"
#include "core/math/vector3.h"
#include "core/string/string_name.h"
#include "core/typedefs.h"

#include <cstdint>

enum AstraParticleQualityTier : uint32_t {
	ASTRA_PARTICLE_QUALITY_LOW = 0,
	ASTRA_PARTICLE_QUALITY_MEDIUM = 1,
	ASTRA_PARTICLE_QUALITY_HIGH = 2,
	ASTRA_PARTICLE_QUALITY_EPIC = 3,
};

enum AstraParticleBehaviorFlags : uint32_t {
	ASTRA_BEHAVIOR_NONE = 0,
	ASTRA_BEHAVIOR_SPAWN_RATE = 1u << 0,
	ASTRA_BEHAVIOR_SPAWN_BURST = 1u << 1,
	ASTRA_BEHAVIOR_SPAWN_DISTANCE = 1u << 2,
	ASTRA_BEHAVIOR_FORCE_GRAVITY = 1u << 3,
	ASTRA_BEHAVIOR_FORCE_WIND = 1u << 4,
	ASTRA_BEHAVIOR_FORCE_TURBULENCE = 1u << 5,
	ASTRA_BEHAVIOR_FORCE_VORTEX = 1u << 6,
	ASTRA_BEHAVIOR_FORCE_ATTRACTOR = 1u << 7,
	ASTRA_BEHAVIOR_FORCE_DRAG = 1u << 8,
	ASTRA_BEHAVIOR_COLLIDE_PLANE = 1u << 9,
	ASTRA_BEHAVIOR_COLLIDE_PHYSX = 1u << 10,
	ASTRA_BEHAVIOR_SUBEMITTER_DEATH = 1u << 11,
	ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE = 1u << 12,
	ASTRA_BEHAVIOR_TRAIL_RIBBON = 1u << 13,
	ASTRA_BEHAVIOR_COLOR_OVER_LIFE = 1u << 14,
	ASTRA_BEHAVIOR_SIZE_OVER_LIFE = 1u << 15,
	ASTRA_BEHAVIOR_FLIPBOOK_ATLAS = 1u << 16,
	ASTRA_BEHAVIOR_SOFT_PARTICLES = 1u << 17,
	ASTRA_BEHAVIOR_GPU_COMPUTE = 1u << 18,
};

enum AstraParticleEmitterShape : uint32_t {
	ASTRA_SHAPE_POINT = 0,
	ASTRA_SHAPE_SPHERE = 1,
	ASTRA_SHAPE_BOX = 2,
	ASTRA_SHAPE_CONE = 3,
	ASTRA_SHAPE_TORUS = 4,
};

enum AstraParticleCollisionAction : uint32_t {
	ASTRA_COLLIDE_NONE = 0,
	ASTRA_COLLIDE_BOUNCE = 1,
	ASTRA_COLLIDE_STICK = 2,
	ASTRA_COLLIDE_KILL = 3,
};

enum AstraParticleRenderMode : uint32_t {
	ASTRA_RENDER_BILLBOARD_MULTIMESH = 0,
	ASTRA_RENDER_STRETCHED_BILLBOARD = 1,
	ASTRA_RENDER_MESH_MULTIMESH = 2,
	ASTRA_RENDER_RIBBON_TRAIL = 3,
	ASTRA_RENDER_GPU_INDIRECT = 4,
};

enum AstraParticleEventType : uint32_t {
	ASTRA_EVENT_SPAWN = 0,
	ASTRA_EVENT_DEATH = 1,
	ASTRA_EVENT_COLLIDE = 2,
};

struct AstraParticleArchetypeDesc {
	StringName name = StringName("default_emitter");
	uint32_t max_particles = 4096;
	uint32_t behavior_mask = ASTRA_BEHAVIOR_SPAWN_RATE | ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_COLOR_OVER_LIFE | ASTRA_BEHAVIOR_SIZE_OVER_LIFE;

	AstraParticleEmitterShape shape = ASTRA_SHAPE_SPHERE;
	Vector3 shape_extents = Vector3(0.5f, 0.5f, 0.5f);
	float cone_angle_rad = 0.45f;

	float emission_rate = 120.0f;
	float emission_per_meter = 0.0f;
	uint32_t burst_count = 0;

	float lifetime_min = 0.8f;
	float lifetime_max = 1.6f;
	float speed_min = 2.0f;
	float speed_max = 5.0f;
	Vector3 initial_direction = Vector3(0.0f, 1.0f, 0.0f);

	float size_start = 0.25f;
	float size_end = 0.05f;
	Color color_start = Color(1.0f, 0.85f, 0.4f, 1.0f);
	Color color_end = Color(0.9f, 0.2f, 0.05f, 0.0f);
	bool use_luts = false;
	float size_lut[16] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
	Color color_lut[16];

	Vector3 gravity = Vector3(0.0f, -9.81f, 0.0f);
	float gravity_scale = 1.0f;
	bool sample_gravity_server = false;
	float wind_scale = 0.5f;
	bool sample_wind_server = false;
	float drag = 0.25f;

	float turbulence_strength = 1.2f;
	float turbulence_frequency = 1.5f;

	Vector3 vortex_axis = Vector3(0.0f, 1.0f, 0.0f);
	float vortex_strength = 0.0f;

	Vector3 attractor_position = Vector3(0.0f, 0.0f, 0.0f);
	float attractor_strength = 0.0f;

	AstraParticleCollisionAction collision_action = ASTRA_COLLIDE_BOUNCE;
	float collision_plane_y = 0.0f;
	float collision_bounce = 0.55f;
	float collision_friction = 0.15f;

	uint32_t sub_emitter_on_death_id = 0;
	uint32_t sub_emitter_on_collide_id = 0;
	uint32_t sub_emitter_burst_count = 4;

	AstraParticleRenderMode render_mode = ASTRA_RENDER_BILLBOARD_MULTIMESH;
	AstraParticleQualityTier min_quality_tier = ASTRA_PARTICLE_QUALITY_LOW;
	bool gpu_preferred = false;
	uint32_t ribbon_segments = 8;
};

struct AstraParticleEvent {
	AstraParticleEventType type = ASTRA_EVENT_SPAWN;
	uint32_t emitter_id = 0;
	Vector3 position;
	Vector3 velocity;
	Vector3 normal;
	Color color;
};

struct AstraParticleEmitterAudit {
	uint32_t emitter_id = 0;
	StringName name;
	uint32_t active_particles = 0;
	uint32_t max_particles = 0;
	uint32_t behavior_mask = 0;
	uint32_t render_mode = 0;
	uint32_t significance_tier = 0;
	bool active = true;
	bool paused = false;
	bool muted = false;
	bool solo = false;
	bool culled = false;
	bool gpu_active = false;
	double spawn_us = 0.0;
	double force_us = 0.0;
	double collide_us = 0.0;
	double render_us = 0.0;
	double total_us = 0.0;
	uint64_t memory_bytes = 0;
	// Persistent per-emitter render storage (see _stage_sync_render): bytes of the multimesh
	// transform+color buffer and of the ribbon vertex/color/UV buffers, and the upload calls they
	// took during the last step. A steady-state frame keeps the bytes constant.
	uint64_t multimesh_buffer_bytes = 0;
	uint32_t multimesh_set_buffer_calls_last_frame = 0;
	uint64_t ribbon_buffer_bytes = 0;
	uint32_t ribbon_uploads_last_frame = 0;
};

struct AstraParticleTelemetry {
	uint32_t active_emitters = 0;
	uint32_t active_particles = 0;
	uint32_t total_capacity = 0;
	uint32_t culled_emitters = 0;
	uint32_t gpu_emitters = 0;
	uint32_t collision_events = 0;
	uint32_t sub_emitter_spawns = 0;
	uint32_t quality_tier = ASTRA_PARTICLE_QUALITY_HIGH;
	double cpu_sim_us = 0.0;
	double gpu_sim_us = 0.0;
	double spawn_us = 0.0;
	double force_us = 0.0;
	double collide_us = 0.0;
	double render_sync_us = 0.0;
	uint64_t memory_bytes = 0;
};

// Weight of the newest sample in the per-emitter timing averages, which are exponential moving
// averages over roughly the last ten steps or render submissions.
constexpr double ASTRA_PARTICLE_TIMING_SMOOTHING = 0.1;

// Folds one timing sample, in microseconds, into its smoothed average. The first sample seeds the
// average. Allocation-free, so it can run for every emitter on every frame.
_FORCE_INLINE_ void astra_particles_smooth_timing(double &r_avg_us, uint64_t p_last_us) {
	const double sample = double(p_last_us);
	r_avg_us = r_avg_us > 0.0 ? r_avg_us + (sample - r_avg_us) * ASTRA_PARTICLE_TIMING_SMOOTHING : sample;
}
