#include "astra_particle_system.h"

#include "astra_particles_server.h"

#include "core/object/class_db.h"
#include "scene/resources/3d/world_3d.h"

void AstraParticleSystem::_sync_to_server() {
	if (emitter_id == 0 || !AstraParticlesServer::get_singleton()) {
		return;
	}
	Dictionary cfg;
	cfg["name"] = get_name();
	cfg["max_particles"] = max_particles;
	cfg["emission_rate"] = emission_rate;
	cfg["lifetime_min"] = lifetime_min;
	cfg["lifetime_max"] = lifetime_max;
	cfg["speed_min"] = speed_min;
	cfg["speed_max"] = speed_max;
	cfg["gravity_scale"] = gravity_scale;
	cfg["wind_scale"] = wind_scale;
	cfg["turbulence_strength"] = turbulence_strength;
	cfg["gpu_preferred"] = gpu_preferred;
	AstraParticlesServer::get_singleton()->update_emitter_config(emitter_id, cfg);
	AstraParticlesServer::get_singleton()->set_emitter_active(emitter_id, emitting);
}

void AstraParticleSystem::_notification(int p_what) {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (srv && emitter_id == 0) {
				Dictionary cfg;
				cfg["name"] = get_name().is_empty() ? StringName("AstraParticleSystem") : get_name();
				cfg["max_particles"] = max_particles;
				cfg["emission_rate"] = emission_rate;
				cfg["gpu_preferred"] = gpu_preferred;
				emitter_id = srv->create_emitter(cfg);
				RID scenario;
				if (get_world_3d().is_valid()) {
					scenario = get_world_3d()->get_scenario();
				}
				srv->set_emitter_transform(emitter_id, get_global_transform(), scenario);
				srv->set_emitter_active(emitter_id, emitting);
			}
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			if (srv && emitter_id != 0 && is_inside_tree()) {
				RID scenario;
				if (get_world_3d().is_valid()) {
					scenario = get_world_3d()->get_scenario();
				}
				srv->set_emitter_transform(emitter_id, get_global_transform(), scenario);
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (srv && emitter_id != 0) {
				srv->destroy_emitter(emitter_id);
				emitter_id = 0;
			}
		} break;
	}
}

void AstraParticleSystem::set_emitting(bool p_emitting) {
	emitting = p_emitting;
	if (emitter_id != 0 && AstraParticlesServer::get_singleton()) {
		AstraParticlesServer::get_singleton()->set_emitter_active(emitter_id, emitting);
	}
}

void AstraParticleSystem::set_max_particles(int p_max) {
	max_particles = MAX(16, p_max);
	_sync_to_server();
}

void AstraParticleSystem::set_emission_rate(float p_rate) {
	emission_rate = MAX(0.0f, p_rate);
	_sync_to_server();
}

void AstraParticleSystem::set_gpu_preferred(bool p_gpu) {
	gpu_preferred = p_gpu;
	_sync_to_server();
}

void AstraParticleSystem::emit_burst(int p_count) {
	if (emitter_id != 0 && AstraParticlesServer::get_singleton() && p_count > 0) {
		AstraParticlesServer::get_singleton()->emit_burst(emitter_id, uint32_t(p_count));
	}
}

void AstraParticleSystem::clear() {
	if (emitter_id != 0 && AstraParticlesServer::get_singleton()) {
		AstraParticlesServer::get_singleton()->clear_emitter(emitter_id);
	}
}

void AstraParticleSystem::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_emitter_id"), &AstraParticleSystem::get_emitter_id);
	ClassDB::bind_method(D_METHOD("set_emitting", "emitting"), &AstraParticleSystem::set_emitting);
	ClassDB::bind_method(D_METHOD("is_emitting"), &AstraParticleSystem::is_emitting);
	ClassDB::bind_method(D_METHOD("set_max_particles", "max_particles"), &AstraParticleSystem::set_max_particles);
	ClassDB::bind_method(D_METHOD("get_max_particles"), &AstraParticleSystem::get_max_particles);
	ClassDB::bind_method(D_METHOD("set_emission_rate", "rate"), &AstraParticleSystem::set_emission_rate);
	ClassDB::bind_method(D_METHOD("get_emission_rate"), &AstraParticleSystem::get_emission_rate);
	ClassDB::bind_method(D_METHOD("set_gpu_preferred", "gpu_preferred"), &AstraParticleSystem::set_gpu_preferred);
	ClassDB::bind_method(D_METHOD("is_gpu_preferred"), &AstraParticleSystem::is_gpu_preferred);
	ClassDB::bind_method(D_METHOD("emit_burst", "count"), &AstraParticleSystem::emit_burst);
	ClassDB::bind_method(D_METHOD("clear"), &AstraParticleSystem::clear);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "emitting"), "set_emitting", "is_emitting");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_particles", PROPERTY_HINT_RANGE, "16,1000000,1"), "set_max_particles", "get_max_particles");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_rate", PROPERTY_HINT_RANGE, "0,10000,1"), "set_emission_rate", "get_emission_rate");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "gpu_preferred"), "set_gpu_preferred", "is_gpu_preferred");
}
