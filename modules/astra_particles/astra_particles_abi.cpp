#include "astra_particles_abi.h"

#include "astra_particles_server.h"

#include <cstring>

extern "C" {

ASTRA_PARTICLES_API uint32_t astra_particles_abi_version() {
	return 1u;
}

ASTRA_PARTICLES_API uint32_t astra_particles_create_emitter(const char *p_name, uint32_t p_max_particles, uint32_t p_behavior_mask, float p_emission_rate) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (!srv) {
		return 0u;
	}
	AstraParticleArchetypeDesc desc;
	desc.name = p_name ? StringName(p_name) : StringName("abi_emitter");
	desc.max_particles = p_max_particles > 0 ? p_max_particles : 1024u;
	desc.behavior_mask = p_behavior_mask;
	desc.emission_rate = p_emission_rate;
	return srv->get_ecs_world().create_emitter(desc);
}

ASTRA_PARTICLES_API int32_t astra_particles_destroy_emitter(uint32_t p_id) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (!srv) {
		return 0;
	}
	return srv->get_ecs_world().destroy_emitter(p_id) ? 1 : 0;
}

ASTRA_PARTICLES_API int32_t astra_particles_emit_burst(uint32_t p_id, uint32_t p_count, float p_x, float p_y, float p_z) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (!srv) {
		return 0;
	}
	Vector3 pos(p_x, p_y, p_z);
	return srv->get_ecs_world().emit_burst(p_id, p_count, &pos) ? 1 : 0;
}

ASTRA_PARTICLES_API int32_t astra_particles_set_emitter_flags(uint32_t p_id, uint8_t p_active, uint8_t p_paused, uint8_t p_muted, uint8_t p_solo) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (!srv) {
		return 0;
	}
	AstraParticlesEcsWorld &w = srv->get_ecs_world();
	if (!w.get_emitter(p_id)) {
		return 0;
	}
	w.set_emitter_active(p_id, p_active != 0);
	w.set_emitter_paused(p_id, p_paused != 0);
	w.set_emitter_muted(p_id, p_muted != 0);
	w.set_emitter_solo(p_id, p_solo != 0);
	return 1;
}

ASTRA_PARTICLES_API void astra_particles_step(double p_delta) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (srv) {
		srv->get_ecs_world().step(p_delta);
	}
}

ASTRA_PARTICLES_API void astra_particles_set_quality_tier(uint32_t p_tier) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (srv) {
		srv->set_global_quality_tier(int(p_tier));
	}
}

ASTRA_PARTICLES_API void astra_particles_set_wind(float p_x, float p_y, float p_z) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (srv) {
		srv->set_global_wind(Vector3(p_x, p_y, p_z));
	}
}

ASTRA_PARTICLES_API int32_t astra_particles_get_telemetry(AstraParticlesTelemetryPod *p_out) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (!srv || !p_out) {
		return 0;
	}
	const AstraParticleTelemetry t = srv->get_ecs_world().get_telemetry();
	p_out->active_emitters = t.active_emitters;
	p_out->active_particles = t.active_particles;
	p_out->total_capacity = t.total_capacity;
	p_out->culled_emitters = t.culled_emitters;
	p_out->gpu_emitters = t.gpu_emitters;
	p_out->collision_events = t.collision_events;
	p_out->sub_emitter_spawns = t.sub_emitter_spawns;
	p_out->quality_tier = t.quality_tier;
	p_out->cpu_sim_us = t.cpu_sim_us;
	p_out->gpu_sim_us = t.gpu_sim_us;
	p_out->spawn_us = t.spawn_us;
	p_out->force_us = t.force_us;
	p_out->collide_us = t.collide_us;
	p_out->render_sync_us = t.render_sync_us;
	p_out->memory_bytes = t.memory_bytes;
	return 1;
}

ASTRA_PARTICLES_API uint32_t astra_particles_get_emitter_audits(AstraParticlesEmitterAuditPod *p_out, uint32_t p_max_count) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	if (!srv || !p_out || p_max_count == 0) {
		return 0u;
	}
	LocalVector<uint32_t> ids;
	srv->get_ecs_world().get_emitter_ids(ids);
	const uint32_t n = MIN(uint32_t(ids.size()), p_max_count);
	for (uint32_t i = 0; i < n; ++i) {
		AstraParticleEmitterAudit a;
		srv->get_ecs_world().get_emitter_audit(ids[i], a);
		AstraParticlesEmitterAuditPod &pod = p_out[i];
		std::memset(&pod, 0, sizeof(pod));
		pod.emitter_id = a.emitter_id;
		pod.active_particles = a.active_particles;
		pod.max_particles = a.max_particles;
		pod.behavior_mask = a.behavior_mask;
		pod.render_mode = a.render_mode;
		pod.significance_tier = a.significance_tier;
		pod.active = a.active ? 1 : 0;
		pod.paused = a.paused ? 1 : 0;
		pod.muted = a.muted ? 1 : 0;
		pod.solo = a.solo ? 1 : 0;
		pod.culled = a.culled ? 1 : 0;
		pod.gpu_active = a.gpu_active ? 1 : 0;
		pod.spawn_us = a.spawn_us;
		pod.force_us = a.force_us;
		pod.collide_us = a.collide_us;
		pod.render_us = a.render_us;
		pod.total_us = a.total_us;
		pod.memory_bytes = a.memory_bytes;
		const CharString utf8 = String(a.name).utf8();
		std::snprintf(pod.name, sizeof(pod.name), "%s", utf8.get_data() ? utf8.get_data() : "emitter");
	}
	return n;
}
}
