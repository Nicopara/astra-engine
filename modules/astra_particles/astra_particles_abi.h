#pragma once

#include <cstdint>

#ifdef _WIN32
#define ASTRA_PARTICLES_API __declspec(dllexport)
#else
#define ASTRA_PARTICLES_API __attribute__((visibility("default")))
#endif

extern "C" {

struct AstraParticlesTelemetryPod {
	uint32_t active_emitters;
	uint32_t active_particles;
	uint32_t total_capacity;
	uint32_t culled_emitters;
	uint32_t gpu_emitters;
	uint32_t collision_events;
	uint32_t sub_emitter_spawns;
	uint32_t quality_tier;
	double cpu_sim_us;
	double gpu_sim_us;
	double spawn_us;
	double force_us;
	double collide_us;
	double render_sync_us;
	uint64_t memory_bytes;
};

struct AstraParticlesEmitterAuditPod {
	uint32_t emitter_id;
	uint32_t active_particles;
	uint32_t max_particles;
	uint32_t behavior_mask;
	uint32_t render_mode;
	uint32_t significance_tier;
	uint8_t active;
	uint8_t paused;
	uint8_t muted;
	uint8_t solo;
	uint8_t culled;
	uint8_t gpu_active;
	uint16_t reserved;
	double spawn_us;
	double force_us;
	double collide_us;
	double render_us;
	double total_us;
	uint64_t memory_bytes;
	char name[64];
};

ASTRA_PARTICLES_API uint32_t astra_particles_abi_version();
ASTRA_PARTICLES_API uint32_t astra_particles_create_emitter(const char *p_name, uint32_t p_max_particles, uint32_t p_behavior_mask, float p_emission_rate);
ASTRA_PARTICLES_API int32_t astra_particles_destroy_emitter(uint32_t p_id);
ASTRA_PARTICLES_API int32_t astra_particles_emit_burst(uint32_t p_id, uint32_t p_count, float p_x, float p_y, float p_z);
ASTRA_PARTICLES_API int32_t astra_particles_set_emitter_flags(uint32_t p_id, uint8_t p_active, uint8_t p_paused, uint8_t p_muted, uint8_t p_solo);
ASTRA_PARTICLES_API void astra_particles_step(double p_delta);
ASTRA_PARTICLES_API void astra_particles_set_quality_tier(uint32_t p_tier);
ASTRA_PARTICLES_API void astra_particles_set_wind(float p_x, float p_y, float p_z);
ASTRA_PARTICLES_API int32_t astra_particles_get_telemetry(AstraParticlesTelemetryPod *p_out);
ASTRA_PARTICLES_API uint32_t astra_particles_get_emitter_audits(AstraParticlesEmitterAuditPod *p_out, uint32_t p_max_count);
}
