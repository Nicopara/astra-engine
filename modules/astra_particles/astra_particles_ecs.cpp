#include "astra_particles_ecs.h"

#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/math/math_funcs_binary.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "modules/modules_enabled.gen.h"
#include "modules/astra_core/astra_gravity_server.h"
#include "modules/weather/wind/wind_server.h"
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
#include "modules/astra_physx_abi/astra_physx_abi.h"
#endif
#include "servers/rendering/rendering_server.h"

#include <cmath>
#include <cstring>

void AstraParticleSoABuffer::reserve(uint32_t p_capacity) {
	if (p_capacity <= capacity) {
		return;
	}
	capacity = p_capacity;
	pos.resize(capacity);
	prev_pos.resize(capacity);
	vel.resize(capacity);
	accel.resize(capacity);
	age.resize(capacity);
	lifetime.resize(capacity);
	size.resize(capacity);
	rot.resize(capacity);
	angular_vel.resize(capacity);
	color.resize(capacity);
	seed.resize(capacity);
	if (count > capacity) {
		count = capacity;
	}
}

void AstraParticleSoABuffer::clear() {
	count = 0;
}

uint32_t AstraParticleSoABuffer::spawn_one(const Vector3 &p_pos, const Vector3 &p_vel, float p_lifetime, float p_size, const Color &p_color, uint32_t p_seed) {
	if (count >= capacity) {
		return UINT32_MAX;
	}
	const uint32_t idx = count++;
	pos[idx] = p_pos;
	prev_pos[idx] = p_pos;
	vel[idx] = p_vel;
	accel[idx] = Vector3();
	age[idx] = 0.0f;
	lifetime[idx] = MAX(0.01f, p_lifetime);
	size[idx] = p_size;
	rot[idx] = 0.0f;
	angular_vel[idx] = 0.0f;
	color[idx] = p_color;
	seed[idx] = p_seed;
	return idx;
}

void AstraParticleSoABuffer::swap_remove(uint32_t p_index) {
	if (count == 0 || p_index >= count) {
		return;
	}
	const uint32_t last = count - 1;
	if (p_index != last) {
		pos[p_index] = pos[last];
		prev_pos[p_index] = prev_pos[last];
		vel[p_index] = vel[last];
		accel[p_index] = accel[last];
		age[p_index] = age[last];
		lifetime[p_index] = lifetime[last];
		size[p_index] = size[last];
		rot[p_index] = rot[last];
		angular_vel[p_index] = angular_vel[last];
		color[p_index] = color[last];
		seed[p_index] = seed[last];
	}
	count--;
}

uint64_t AstraParticleSoABuffer::get_memory_bytes() const {
	const uint64_t per_particle =
			sizeof(Vector3) * 4 + // pos, prev_pos, vel, accel
			sizeof(float) * 5 +   // age, lifetime, size, rot, angular_vel
			sizeof(Color) +
			sizeof(uint32_t);
	return uint64_t(capacity) * per_particle;
}

AstraParticlesEcsWorld::~AstraParticlesEcsWorld() {
	for (uint32_t i = 0; i < emitters.size(); ++i) {
		_free_render_resources(emitters[i]);
		memdelete(emitters[i]);
	}
	emitters.clear();
	id_to_index.clear();
}

float AstraParticlesEcsWorld::_quality_budget_multiplier(AstraParticleQualityTier p_tier) {
	switch (p_tier) {
		case ASTRA_PARTICLE_QUALITY_LOW:
			return 0.25f;
		case ASTRA_PARTICLE_QUALITY_MEDIUM:
			return 0.50f;
		case ASTRA_PARTICLE_QUALITY_HIGH:
			return 0.75f;
		case ASTRA_PARTICLE_QUALITY_EPIC:
		default:
			return 1.0f;
	}
}

uint32_t AstraParticlesEcsWorld::_pcg32(uint32_t &r_state) {
	uint32_t state = r_state;
	r_state = state * 747796405u + 2891336453u;
	uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

float AstraParticlesEcsWorld::_rand_float(uint32_t &r_state, float p_min, float p_max) {
	const float u = float(_pcg32(r_state) >> 8) * (1.0f / 16777216.0f);
	return p_min + (p_max - p_min) * u;
}

Vector3 AstraParticlesEcsWorld::_sample_emitter_shape(const AstraParticleArchetypeDesc &p_desc, uint32_t &r_state, Vector3 &r_out_dir) {
	Vector3 base_dir = p_desc.initial_direction.length_squared() > 0.0001f ? p_desc.initial_direction.normalized() : Vector3(0.0f, 1.0f, 0.0f);

	switch (p_desc.shape) {
		case ASTRA_SHAPE_POINT: {
			r_out_dir = base_dir;
			return Vector3();
		}
		case ASTRA_SHAPE_SPHERE: {
			float z = _rand_float(r_state, -1.0f, 1.0f);
			float phi = _rand_float(r_state, 0.0f, Math::TAU);
			float r = Math::pow(_rand_float(r_state, 0.0f, 1.0f), 1.0f / 3.0f);
			float sin_theta = Math::sqrt(MAX(0.0f, 1.0f - z * z));
			Vector3 unit(sin_theta * Math::cos(phi), z, sin_theta * Math::sin(phi));
			r_out_dir = unit;
			return Vector3(unit.x * p_desc.shape_extents.x, unit.y * p_desc.shape_extents.y, unit.z * p_desc.shape_extents.z) * r;
		}
		case ASTRA_SHAPE_BOX: {
			Vector3 offset(
					_rand_float(r_state, -p_desc.shape_extents.x, p_desc.shape_extents.x),
					_rand_float(r_state, -p_desc.shape_extents.y, p_desc.shape_extents.y),
					_rand_float(r_state, -p_desc.shape_extents.z, p_desc.shape_extents.z));
			r_out_dir = base_dir;
			return offset;
		}
		case ASTRA_SHAPE_CONE: {
			float phi = _rand_float(r_state, 0.0f, Math::TAU);
			float cos_max = Math::cos(CLAMP(p_desc.cone_angle_rad, 0.01f, float(Math::PI) * 0.49f));
			float cos_theta = _rand_float(r_state, cos_max, 1.0f);
			float sin_theta = Math::sqrt(MAX(0.0f, 1.0f - cos_theta * cos_theta));
			Vector3 local_dir(sin_theta * Math::cos(phi), cos_theta, sin_theta * Math::sin(phi));
			r_out_dir = local_dir.normalized();
			float radius = _rand_float(r_state, 0.0f, p_desc.shape_extents.x);
			return Vector3(Math::cos(phi) * radius, 0.0f, Math::sin(phi) * radius);
		}
		case ASTRA_SHAPE_TORUS: {
			float major_r = MAX(0.05f, p_desc.shape_extents.x);
			float minor_r = MAX(0.01f, p_desc.shape_extents.y);
			float u = _rand_float(r_state, 0.0f, Math::TAU);
			float v = _rand_float(r_state, 0.0f, Math::TAU);
			float ring = major_r + minor_r * Math::cos(v);
			Vector3 pos(ring * Math::cos(u), minor_r * Math::sin(v), ring * Math::sin(u));
			r_out_dir = Vector3(Math::cos(u) * Math::cos(v), Math::sin(v), Math::sin(u) * Math::cos(v)).normalized();
			return pos;
		}
		default: {
			r_out_dir = base_dir;
			return Vector3();
		}
	}
}

uint32_t AstraParticlesEcsWorld::create_emitter(const AstraParticleArchetypeDesc &p_desc) {
	AstraParticleEmitter *em = memnew(AstraParticleEmitter);
	em->id = next_emitter_id++;
	em->desc = p_desc;
	em->desc.max_particles = CLAMP(em->desc.max_particles, 16u, 1000000u);
	em->particles.reserve(em->desc.max_particles);
	em->rng_state = 0x9E3779B9u ^ (em->id * 2654435761u);
	em->gpu_active = (p_desc.gpu_preferred || (p_desc.behavior_mask & ASTRA_BEHAVIOR_GPU_COMPUTE) != 0);

	const uint32_t index = emitters.size();
	emitters.push_back(em);
	id_to_index[em->id] = index;
	return em->id;
}

bool AstraParticlesEcsWorld::destroy_emitter(uint32_t p_id) {
	HashMap<uint32_t, uint32_t>::Iterator it = id_to_index.find(p_id);
	if (!it) {
		return false;
	}
	const uint32_t idx = it->value;
	AstraParticleEmitter *em = emitters[idx];
	_free_render_resources(em);
	memdelete(em);

	const uint32_t last = emitters.size() - 1;
	if (idx != last) {
		emitters[idx] = emitters[last];
		id_to_index[emitters[idx]->id] = idx;
	}
	emitters.resize(last);
	id_to_index.erase(p_id);
	return true;
}

AstraParticleEmitter *AstraParticlesEcsWorld::get_emitter(uint32_t p_id) const {
	HashMap<uint32_t, uint32_t>::ConstIterator it = id_to_index.find(p_id);
	if (!it) {
		return nullptr;
	}
	return emitters[it->value];
}

bool AstraParticlesEcsWorld::set_emitter_transform(uint32_t p_id, const Transform3D &p_xform, RID p_scenario) {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	em->world_transform = p_xform;
	if (p_scenario.is_valid()) {
		em->scenario_rid = p_scenario;
	}
	return true;
}

bool AstraParticlesEcsWorld::set_emitter_active(uint32_t p_id, bool p_active) {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	em->active = p_active;
	return true;
}

bool AstraParticlesEcsWorld::set_emitter_paused(uint32_t p_id, bool p_paused) {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	em->paused = p_paused;
	return true;
}

bool AstraParticlesEcsWorld::set_emitter_muted(uint32_t p_id, bool p_muted) {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	em->muted = p_muted;
	return true;
}

bool AstraParticlesEcsWorld::set_emitter_solo(uint32_t p_id, bool p_solo) {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	em->solo = p_solo;
	return true;
}

bool AstraParticlesEcsWorld::set_emitter_desc(uint32_t p_id, const AstraParticleArchetypeDesc &p_desc) {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	em->desc = p_desc;
	em->desc.max_particles = CLAMP(em->desc.max_particles, 16u, 1000000u);
	em->particles.reserve(em->desc.max_particles);
	em->gpu_active = (p_desc.gpu_preferred || (p_desc.behavior_mask & ASTRA_BEHAVIOR_GPU_COMPUTE) != 0);
	em->render_dirty = true;
	return true;
}

bool AstraParticlesEcsWorld::emit_burst(uint32_t p_id, uint32_t p_count, const Vector3 *p_override_pos) {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em || em->muted) {
		return false;
	}
	const float tier_mul = _quality_budget_multiplier(global_quality_tier) * global_quality_scale;
	const uint32_t cap = CLAMP(uint32_t(float(em->desc.max_particles) * tier_mul), 1u, em->desc.max_particles);
	for (uint32_t i = 0; i < p_count; ++i) {
		if (em->particles.count >= cap) {
			break;
		}
		Vector3 dir;
		Vector3 local_pos = _sample_emitter_shape(em->desc, em->rng_state, dir);
		Vector3 spawn_pos = p_override_pos ? *p_override_pos : em->world_transform.xform(local_pos);
		Vector3 world_dir = em->world_transform.basis.xform(dir).normalized();
		float speed = _rand_float(em->rng_state, em->desc.speed_min, em->desc.speed_max);
		float life = _rand_float(em->rng_state, em->desc.lifetime_min, em->desc.lifetime_max);
		em->particles.spawn_one(spawn_pos, world_dir * speed, life, em->desc.size_start, em->desc.color_start, _pcg32(em->rng_state));
		em->render_dirty = true;
	}
	return true;
}

bool AstraParticlesEcsWorld::clear_emitter(uint32_t p_id) {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	em->particles.clear();
	em->emit_accumulator = 0.0f;
	em->render_dirty = true;
	return true;
}

void AstraParticlesEcsWorld::set_global_quality_tier(AstraParticleQualityTier p_tier) {
	global_quality_tier = p_tier;
}

void AstraParticlesEcsWorld::_push_event(const AstraParticleEvent &p_ev) {
	if (event_ring.size() < MAX_EVENT_RING) {
		event_ring.resize(MAX_EVENT_RING);
	}
	event_ring[event_write_cursor] = p_ev;
	event_write_cursor = (event_write_cursor + 1) % MAX_EVENT_RING;
	if (event_count < MAX_EVENT_RING) {
		event_count++;
	}
}

void AstraParticlesEcsWorld::_stage_spawn(AstraParticleEmitter *p_emitter, double p_delta) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	const AstraParticleArchetypeDesc &d = p_emitter->desc;
	const float tier_mul = _quality_budget_multiplier(global_quality_tier) * global_quality_scale;
	const uint32_t budget_cap = CLAMP(uint32_t(float(d.max_particles) * tier_mul), 1u, d.max_particles);

	uint32_t to_spawn = 0;
	if (d.behavior_mask & ASTRA_BEHAVIOR_SPAWN_RATE) {
		p_emitter->emit_accumulator += float(p_delta) * d.emission_rate;
		const uint32_t rate_count = uint32_t(p_emitter->emit_accumulator);
		p_emitter->emit_accumulator -= float(rate_count);
		to_spawn += rate_count;
	}
	if (d.behavior_mask & ASTRA_BEHAVIOR_SPAWN_DISTANCE) {
		const float dist = p_emitter->world_transform.origin.distance_to(p_emitter->prev_world_pos);
		p_emitter->distance_accumulator += dist * d.emission_per_meter;
		const uint32_t dist_count = uint32_t(p_emitter->distance_accumulator);
		p_emitter->distance_accumulator -= float(dist_count);
		to_spawn += dist_count;
	}
	p_emitter->prev_world_pos = p_emitter->world_transform.origin;

	for (uint32_t i = 0; i < to_spawn; ++i) {
		if (p_emitter->particles.count >= budget_cap) {
			break;
		}
		Vector3 dir;
		Vector3 local_pos = _sample_emitter_shape(d, p_emitter->rng_state, dir);
		Vector3 world_pos = p_emitter->world_transform.xform(local_pos);
		Vector3 world_dir = p_emitter->world_transform.basis.xform(dir).normalized();
		float speed = _rand_float(p_emitter->rng_state, d.speed_min, d.speed_max);
		float life = _rand_float(p_emitter->rng_state, d.lifetime_min, d.lifetime_max);
		p_emitter->particles.spawn_one(world_pos, world_dir * speed, life, d.size_start, d.color_start, _pcg32(p_emitter->rng_state));
	}

	p_emitter->spawn_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

void AstraParticlesEcsWorld::_get_force_params(const AstraParticleEmitter *p_emitter, double p_delta, AstraParticleForceParams &r_params) const {
	const AstraParticleArchetypeDesc &d = p_emitter->desc;

	r_params.use_gravity = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_GRAVITY) != 0;
	r_params.use_wind = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_WIND) != 0;
	r_params.use_turb = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_TURBULENCE) != 0;
	r_params.use_vortex = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_VORTEX) != 0;
	r_params.use_attractor = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_ATTRACTOR) != 0;
	r_params.use_drag = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_DRAG) != 0;

	r_params.grav_acc = d.gravity * d.gravity_scale;
	r_params.gravity_scale = d.gravity_scale;
	r_params.grav_srv = d.sample_gravity_server ? AstraGravityServer::get_singleton() : nullptr;
	r_params.wind_vel = global_wind * d.wind_scale;
	r_params.wind_scale = d.wind_scale;
	r_params.wind_srv = d.sample_wind_server ? WindServer::get_singleton() : nullptr;
	r_params.turb_freq = d.turbulence_frequency;
	r_params.turb_str = d.turbulence_strength;
	r_params.turb_phase = float(sim_time) * 1.7f;
	r_params.vortex_origin = p_emitter->world_transform.origin;
	r_params.vortex_axis = d.vortex_axis.length_squared() > 0.0001f ? d.vortex_axis.normalized() : Vector3(0.0f, 0.0f, 1.0f);
	r_params.vortex_strength = d.vortex_strength;
	r_params.attractor_position = d.attractor_position;
	r_params.attractor_strength = d.attractor_strength;
	r_params.drag = d.drag;
	r_params.dt = float(p_delta);
}

// Applies the enabled forces to the velocity of each particle in [p_begin, p_end). Reads and writes
// only those particles, so any split of an emitter into ranges gives the result of one range.
void AstraParticlesEcsWorld::_forces_range(const AstraParticleForceParams &p_params, AstraParticleSoABuffer &r_soa, uint32_t p_begin, uint32_t p_end) {
	for (uint32_t i = p_begin; i < p_end; ++i) {
		Vector3 acc(0.0f, 0.0f, 0.0f);
		if (p_params.use_gravity) {
			acc += p_params.grav_srv ? (p_params.grav_srv->get_gravity(r_soa.pos[i]) * p_params.gravity_scale) : p_params.grav_acc;
		}
		if (p_params.use_wind) {
			const Vector3 wv = p_params.wind_srv ? (p_params.wind_srv->sample(r_soa.pos[i]) * p_params.wind_scale) : p_params.wind_vel;
			acc += (wv - r_soa.vel[i]) * 0.5f;
		}
		if (p_params.use_turb) {
			const Vector3 &p_pos = r_soa.pos[i];
			acc.x += Math::sin(p_pos.y * p_params.turb_freq + p_params.turb_phase) * p_params.turb_str;
			acc.y += Math::cos(p_pos.z * p_params.turb_freq - p_params.turb_phase) * p_params.turb_str;
			acc.z += Math::sin(p_pos.x * p_params.turb_freq + p_params.turb_phase * 0.7f) * p_params.turb_str;
		}
		if (p_params.use_vortex) {
			Vector3 rel = r_soa.pos[i] - p_params.vortex_origin;
			Vector3 tangent = p_params.vortex_axis.cross(rel);
			acc += tangent * p_params.vortex_strength;
		}
		if (p_params.use_attractor) {
			Vector3 to_att = p_params.attractor_position - r_soa.pos[i];
			float dist_sq = MAX(0.05f, to_att.length_squared());
			acc += to_att.normalized() * (p_params.attractor_strength / dist_sq);
		}
		if (p_params.use_drag && p_params.drag > 0.0f) {
			acc -= r_soa.vel[i] * p_params.drag;
		}
		r_soa.vel[i] += acc * p_params.dt;
	}
}

void AstraParticlesEcsWorld::_stage_forces(AstraParticleEmitter *p_emitter, double p_delta) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	AstraParticleSoABuffer &soa = p_emitter->particles;
	if (soa.count == 0) {
		p_emitter->force_us = 0.0;
		return;
	}

	AstraParticleForceParams params;
	_get_force_params(p_emitter, p_delta, params);
	_forces_range(params, soa, 0, soa.count);

	p_emitter->force_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

void AstraParticlesEcsWorld::_integrate_range(AstraParticleSoABuffer &r_soa, float p_dt, uint32_t p_begin, uint32_t p_end) {
	for (uint32_t i = p_begin; i < p_end; ++i) {
		r_soa.age[i] += p_dt;
		const bool dead = r_soa.age[i] >= r_soa.lifetime[i];
		if (!dead) {
			r_soa.prev_pos[i] = r_soa.pos[i];
			r_soa.pos[i] += r_soa.vel[i] * p_dt;
		}
	}
}

// Queues the death of the particle at p_index: its sub-emitter request and its event.
// The caller removes the particle.
void AstraParticlesEcsWorld::_record_death(AstraParticleEmitter *p_emitter, uint32_t p_index) {
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;

	if ((d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_DEATH) != 0 && d.sub_emitter_on_death_id != 0) {
		p_emitter->pending_sub_spawns_death.push_back(soa.pos[p_index]);
	}
	AstraParticleEvent ev;
	ev.type = ASTRA_EVENT_DEATH;
	ev.emitter_id = p_emitter->id;
	ev.position = soa.pos[p_index];
	ev.velocity = soa.vel[p_index];
	ev.color = soa.color[p_index];
	p_emitter->pending_events.push_back(ev);
}

// Whether the particles of this emitter collide with PhysX in this step. Their rays are cast in one
// batch by _cast_collision_rays().
bool AstraParticlesEcsWorld::_uses_physx_collide(const AstraParticleEmitter *p_emitter) const {
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	return (p_emitter->desc.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PHYSX) != 0 && physics_space_rid_u64 != 0;
#else
	return false;
#endif
}

// Response of the particle at p_index to the hit of its PhysX ray: moves it onto the surface, queues
// the event and the sub-emitter request, and returns true when the action removes the particle. The
// caller removes it.
bool AstraParticlesEcsWorld::_apply_physx_hit(AstraParticleEmitter *p_emitter, uint32_t p_index, const AstraParticleRayHit &p_hit, bool p_sub_on_collide) {
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;

	const Vector3 nrm = p_hit.normal;
	soa.pos[p_index] = p_hit.position + nrm * 0.01f;
	if (p_sub_on_collide) {
		p_emitter->pending_sub_spawns_collide.push_back(soa.pos[p_index]);
	}
	AstraParticleEvent ev;
	ev.type = ASTRA_EVENT_COLLIDE;
	ev.emitter_id = p_emitter->id;
	ev.position = soa.pos[p_index];
	ev.velocity = soa.vel[p_index];
	ev.normal = nrm;
	ev.color = soa.color[p_index];
	p_emitter->pending_events.push_back(ev);

	if (d.collision_action == ASTRA_COLLIDE_KILL) {
		return true;
	} else if (d.collision_action == ASTRA_COLLIDE_STICK) {
		soa.vel[p_index] = Vector3();
	} else if (d.collision_action == ASTRA_COLLIDE_BOUNCE) {
		const float vn = soa.vel[p_index].dot(nrm);
		if (vn < 0.0f) {
			const Vector3 v_n = nrm * vn;
			const Vector3 v_t = soa.vel[p_index] - v_n;
			soa.vel[p_index] = v_t * (1.0f - d.collision_friction) - v_n * d.collision_bounce;
		}
	}
	return false;
}

// Collision of the particle at p_index, which has been moved for this step, with the plane. Queues
// the event and the sub-emitter request, applies the response, and returns true when the action
// removed the particle. The caller removes it.
bool AstraParticlesEcsWorld::_collide_plane(AstraParticleEmitter *p_emitter, uint32_t p_index, bool p_sub_on_collide) {
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;

	if (soa.pos[p_index].y <= d.collision_plane_y) {
		soa.pos[p_index].y = d.collision_plane_y;
		if (p_sub_on_collide) {
			p_emitter->pending_sub_spawns_collide.push_back(soa.pos[p_index]);
		}
		AstraParticleEvent ev;
		ev.type = ASTRA_EVENT_COLLIDE;
		ev.emitter_id = p_emitter->id;
		ev.position = soa.pos[p_index];
		ev.velocity = soa.vel[p_index];
		ev.normal = Vector3(0.0f, 1.0f, 0.0f);
		ev.color = soa.color[p_index];
		p_emitter->pending_events.push_back(ev);

		if (d.collision_action == ASTRA_COLLIDE_KILL) {
			return true;
		} else if (d.collision_action == ASTRA_COLLIDE_STICK) {
			soa.vel[p_index] = Vector3();
		} else if (d.collision_action == ASTRA_COLLIDE_BOUNCE) {
			if (soa.vel[p_index].y < 0.0f) {
				soa.vel[p_index].y = -soa.vel[p_index].y * d.collision_bounce;
				soa.vel[p_index].x *= (1.0f - d.collision_friction);
				soa.vel[p_index].z *= (1.0f - d.collision_friction);
			}
		}
	}

	return false;
}

// Casts the PhysX collision rays of every emitter the simulation stage left pending, in one call
// made from the thread that runs step(), then resolves each of those emitters.
//
// The rays aren't cast where the particles move: that runs on worker threads, and an ABI query from
// a worker thread blocks until the physics server thread runs it. Without a physics thread that is
// the main thread, which is waiting for those very workers. One batch per step also replaces one
// queued call per particle with one.
void AstraParticlesEcsWorld::_cast_collision_rays() {
	last_physx_rays = 0;
	last_physx_ray_batches = 0;
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	collision_rays.clear();
	collision_ray_owners.clear();
	bool any_pending = false;
	uint64_t pending_particles = 0;
	for (uint32_t e = 0; e < emitters.size(); ++e) {
		AstraParticleEmitter *em = emitters[e];
		if (!em->physx_collide_pending) {
			continue;
		}
		any_pending = true;
		const AstraParticleSoABuffer &soa = em->particles;
		pending_particles += soa.count;
		em->ray_hits.resize(soa.count);
		for (uint32_t i = 0; i < soa.count; ++i) {
			em->ray_hits[i] = AstraParticleRayHit();
			const Vector3 seg = soa.pos[i] - soa.prev_pos[i];
			const float seg_len = seg.length();
			if (seg_len <= 1e-4f) {
				continue;
			}
			const Vector3 dir = seg / seg_len;
			AstraRayQuery q = {};
			q.origin = { (float)soa.prev_pos[i].x, (float)soa.prev_pos[i].y, (float)soa.prev_pos[i].z };
			q.direction = { (float)dir.x, (float)dir.y, (float)dir.z };
			q.max_distance = seg_len;
			q.collision_mask = 0xFFFFFFFFu;
			// Static and moving bodies. With no flag the query tests neither and never hits.
			q.flags = ASTRA_RAY_INCLUDE_HEIGHTFIELDS | ASTRA_RAY_INCLUDE_DYNAMIC_BODIES;
			collision_rays.push_back(q);
			collision_ray_owners.push_back((uint64_t(e) << 32) | uint64_t(i));
		}
	}
	if (!any_pending) {
		return;
	}

	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const uint32_t ray_count = collision_rays.size();
	if (ray_count > 0) {
		collision_ray_results.resize(ray_count);
		const int32_t hits = astra_physx_raycast_batch(physics_space_rid_u64, collision_rays.ptr(), collision_ray_results.ptr(), int32_t(ray_count));
		last_physx_rays = ray_count;
		last_physx_ray_batches = 1;
		// A negative count means no PhysX server or no such space: no hits.
		if (hits > 0) {
			for (uint32_t r = 0; r < ray_count; ++r) {
				const AstraRayHitResult &res = collision_ray_results[r];
				if (res.flags == 0) {
					continue;
				}
				AstraParticleEmitter *em = emitters[uint32_t(collision_ray_owners[r] >> 32)];
				AstraParticleRayHit &hit = em->ray_hits[uint32_t(collision_ray_owners[r] & 0xFFFFFFFFu)];
				hit.position = Vector3(res.position.x, res.position.y, res.position.z);
				hit.normal = Vector3(res.normal.x, res.normal.y, res.normal.z);
				hit.hit = true;
			}
		}
	}
	// The batch is shared; each emitter is charged a share in proportion to its particles.
	const uint64_t cast_us = OS::get_singleton()->get_ticks_usec() - t0;

	for (uint32_t e = 0; e < emitters.size(); ++e) {
		AstraParticleEmitter *em = emitters[e];
		if (!em->physx_collide_pending) {
			continue;
		}
		const uint64_t e0 = OS::get_singleton()->get_ticks_usec();
		const uint64_t share_us = pending_particles > 0 ? cast_us * em->particles.count / pending_particles : 0;
		_stage_physx_collide(em);
		const uint64_t resolve_us = OS::get_singleton()->get_ticks_usec() - e0 + share_us;
		em->collide_us += double(resolve_us);
		em->sim_us += resolve_us;
		em->physx_collide_pending = false;
	}
#endif
}

// Collision and curves of an emitter that collides with PhysX, once its rays are cast: the PhysX
// hit, then the plane, then the curves over life, as for any other emitter. Walks the particles
// from the last, so that a removal (which moves the last particle into the gap) only moves a
// particle that is already done, and ray_hits[i] still belongs to the particle at i.
void AstraParticlesEcsWorld::_stage_physx_collide(AstraParticleEmitter *p_emitter) {
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;
	const bool use_plane_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PLANE) != 0;
	const bool sub_on_collide = (d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE) != 0 && d.sub_emitter_on_collide_id != 0;
	const bool any_curve = (d.behavior_mask & (ASTRA_BEHAVIOR_COLOR_OVER_LIFE | ASTRA_BEHAVIOR_SIZE_OVER_LIFE)) != 0;

	for (uint32_t i = soa.count; i-- > 0;) {
		const bool hit = i < p_emitter->ray_hits.size() && p_emitter->ray_hits[i].hit;
		if (hit && _apply_physx_hit(p_emitter, i, p_emitter->ray_hits[i], sub_on_collide)) {
			soa.swap_remove(i);
			continue;
		}
		if (use_plane_collide && _collide_plane(p_emitter, i, sub_on_collide)) {
			soa.swap_remove(i);
			continue;
		}
		if (any_curve) {
			_apply_life_curves(p_emitter, i);
		}
	}
}

// Color and size over the lifetime of the particle at p_index.
void AstraParticlesEcsWorld::_apply_life_curves(AstraParticleEmitter *p_emitter, uint32_t p_index) {
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;
	const bool color_over_life = (d.behavior_mask & ASTRA_BEHAVIOR_COLOR_OVER_LIFE) != 0;
	const bool size_over_life = (d.behavior_mask & ASTRA_BEHAVIOR_SIZE_OVER_LIFE) != 0;

	const float t = CLAMP(soa.age[p_index] / soa.lifetime[p_index], 0.0f, 1.0f);
	if (d.use_luts) {
		const float fidx = t * 15.0f;
		const uint32_t i0 = MIN(15u, uint32_t(fidx));
		const uint32_t i1 = MIN(15u, i0 + 1u);
		const float frac = fidx - float(i0);
		if (color_over_life) {
			soa.color[p_index] = d.color_lut[i0].lerp(d.color_lut[i1], frac);
		}
		if (size_over_life) {
			soa.size[p_index] = d.size_start * Math::lerp(d.size_lut[i0], d.size_lut[i1], frac);
		}
	} else {
		if (color_over_life) {
			soa.color[p_index] = d.color_start.lerp(d.color_end, t);
		}
		if (size_over_life) {
			soa.size[p_index] = Math::lerp(d.size_start, d.size_end, t);
		}
	}
}

void AstraParticlesEcsWorld::_stage_integrate_collide(AstraParticleEmitter *p_emitter, double p_delta) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;
	const float dt = float(p_delta);

	// With PhysX collision, collision and curves wait for the batched rays (_cast_collision_rays()).
	const bool defer_collide = _uses_physx_collide(p_emitter);
	const bool use_plane_collide = !defer_collide && (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PLANE) != 0;
	const bool sub_on_collide = (d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE) != 0 && d.sub_emitter_on_collide_id != 0;
	const bool any_curve = !defer_collide && (d.behavior_mask & (ASTRA_BEHAVIOR_COLOR_OVER_LIFE | ASTRA_BEHAVIOR_SIZE_OVER_LIFE)) != 0;

	uint32_t i = 0;
	while (i < soa.count) {
		soa.age[i] += dt;
		if (soa.age[i] >= soa.lifetime[i]) {
			_record_death(p_emitter, i);
			soa.swap_remove(i);
			continue;
		}

		soa.prev_pos[i] = soa.pos[i];
		soa.pos[i] += soa.vel[i] * dt;
		if (use_plane_collide && _collide_plane(p_emitter, i, sub_on_collide)) {
			soa.swap_remove(i);
			continue;
		}

		if (any_curve) {
			_apply_life_curves(p_emitter, i);
		}
		i++;
	}
	p_emitter->physx_collide_pending = defer_collide;

	p_emitter->collide_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

// Serial tail of the block path, run by the calling thread once every block of the emitter is
// complete. The blocks have aged and moved all the particles, so the same loop as the serial step
// without those two parts remains: removal, collision and the curves over life. The death test
// reads the age the blocks wrote, and a particle the blocks left unmoved because it dies this step
// is removed here, exactly as in the serial step.
void AstraParticlesEcsWorld::_stage_resolve(AstraParticleEmitter *p_emitter) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;

	// With PhysX collision, collision and curves wait for the batched rays (_cast_collision_rays()).
	const bool defer_collide = _uses_physx_collide(p_emitter);
	const bool use_plane_collide = !defer_collide && (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PLANE) != 0;
	const bool sub_on_collide = (d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE) != 0 && d.sub_emitter_on_collide_id != 0;
	const bool any_curve = !defer_collide && (d.behavior_mask & (ASTRA_BEHAVIOR_COLOR_OVER_LIFE | ASTRA_BEHAVIOR_SIZE_OVER_LIFE)) != 0;

	uint32_t i = 0;
	while (i < soa.count) {
		if (soa.age[i] >= soa.lifetime[i]) {
			_record_death(p_emitter, i);
			soa.swap_remove(i);
			continue;
		}

		if (use_plane_collide && _collide_plane(p_emitter, i, sub_on_collide)) {
			soa.swap_remove(i);
			continue;
		}

		if (any_curve) {
			_apply_life_curves(p_emitter, i);
		}
		i++;
	}
	p_emitter->physx_collide_pending = defer_collide;

	p_emitter->collide_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

void AstraParticlesEcsWorld::_ensure_render_resources(AstraParticleEmitter *p_emitter) {
	if (headless_render_disabled || p_emitter->render_resources_created) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	p_emitter->multimesh_rid = rs->multimesh_create();
	// Allocated on the first sync with particles, sized to them (_stage_sync_render).
	rs->multimesh_allocate_data(p_emitter->multimesh_rid, 0, RSE::MULTIMESH_TRANSFORM_3D, true, false);
	p_emitter->mm_allocated = 0;
	p_emitter->mm_written = 0;
	p_emitter->instance_rid = rs->instance_create();
	rs->instance_set_base(p_emitter->instance_rid, p_emitter->multimesh_rid);
	if (p_emitter->scenario_rid.is_valid()) {
		rs->instance_set_scenario(p_emitter->instance_rid, p_emitter->scenario_rid);
	}
	p_emitter->render_resources_created = true;
	_apply_render_assets(p_emitter);
}

// Loads or clears the optional mesh and material named by the emitter descriptor. Called every
// render sync, but only touches the RenderingServer when a path actually changed, so updating an
// emitter through update_emitter_config() swaps visuals without rebuilding its particles.
void AstraParticlesEcsWorld::_apply_render_assets(AstraParticleEmitter *p_emitter) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !p_emitter || !p_emitter->multimesh_rid.is_valid()) {
		return;
	}

	if (p_emitter->loaded_mesh_path != p_emitter->desc.render_mesh_path) {
		p_emitter->loaded_mesh_path = p_emitter->desc.render_mesh_path;
		p_emitter->render_mesh.unref();
		if (!p_emitter->loaded_mesh_path.is_empty()) {
			Ref<Resource> res = ResourceLoader::load(p_emitter->loaded_mesh_path);
			p_emitter->render_mesh = res;
			if (p_emitter->render_mesh.is_null()) {
				WARN_PRINT(vformat("AstraParticles: could not load render_mesh_path '%s'.", p_emitter->loaded_mesh_path));
			}
		}
		rs->multimesh_set_mesh(p_emitter->multimesh_rid, p_emitter->render_mesh.is_valid() ? p_emitter->render_mesh->get_rid() : RID());
	}

	if (p_emitter->loaded_material_path != p_emitter->desc.render_material_path) {
		p_emitter->loaded_material_path = p_emitter->desc.render_material_path;
		p_emitter->render_material.unref();
		if (!p_emitter->loaded_material_path.is_empty()) {
			Ref<Resource> res = ResourceLoader::load(p_emitter->loaded_material_path);
			p_emitter->render_material = res;
			if (p_emitter->render_material.is_null()) {
				WARN_PRINT(vformat("AstraParticles: could not load render_material_path '%s'.", p_emitter->loaded_material_path));
			}
		}
		rs->instance_geometry_set_material_override(p_emitter->instance_rid, p_emitter->render_material.is_valid() ? p_emitter->render_material->get_rid() : RID());
	}
}

void AstraParticlesEcsWorld::_free_render_resources(AstraParticleEmitter *p_emitter) {
	if (!p_emitter || !p_emitter->render_resources_created) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs) {
		if (p_emitter->instance_rid.is_valid()) {
			rs->free_rid(p_emitter->instance_rid);
		}
		if (p_emitter->multimesh_rid.is_valid()) {
			rs->free_rid(p_emitter->multimesh_rid);
		}
		if (p_emitter->ribbon_instance_rid.is_valid()) {
			rs->free_rid(p_emitter->ribbon_instance_rid);
		}
		if (p_emitter->ribbon_mesh_rid.is_valid()) {
			rs->free_rid(p_emitter->ribbon_mesh_rid);
		}
	}
	gpu_backend.destroy_emitter(p_emitter->id);
	p_emitter->instance_rid = RID();
	p_emitter->multimesh_rid = RID();
	p_emitter->ribbon_instance_rid = RID();
	p_emitter->ribbon_mesh_rid = RID();
	p_emitter->ribbon_capacity = 0;
	p_emitter->ribbon_written = 0;
	p_emitter->ribbon_vertex_bytes = Vector<uint8_t>();
	p_emitter->ribbon_attrib_bytes = Vector<uint8_t>();
	p_emitter->render_mesh.unref();
	p_emitter->render_material.unref();
	p_emitter->loaded_mesh_path = String();
	p_emitter->loaded_material_path = String();
	p_emitter->render_resources_created = false;
	p_emitter->mm_allocated = 0;
	p_emitter->mm_written = 0;
	p_emitter->render_buffer = PackedFloat32Array();
	p_emitter->render_hidden = false;
	p_emitter->render_dirty = true;
}

// Render sync of one emitter in the main-thread pass of step(). A hidden emitter (inactive, muted,
// left out by solo or culled by distance: _begin_step() sets culled) draws nothing: its MultiMesh is
// set to zero instances once, and nothing is built or uploaded while it stays hidden. A paused one
// keeps drawing its frozen particles from the last upload, and syncs again only when they change.
void AstraParticlesEcsWorld::_sync_render_if_visible(AstraParticleEmitter *p_emitter) {
	if (p_emitter->culled) {
		p_emitter->render_us = 0.0;
		if (!p_emitter->render_hidden) {
			p_emitter->render_hidden = true;
			RenderingServer *rs = RenderingServer::get_singleton();
			if (rs && p_emitter->render_resources_created) {
				if (p_emitter->multimesh_rid.is_valid()) {
					rs->multimesh_set_visible_instances(p_emitter->multimesh_rid, 0);
				}
				if (p_emitter->ribbon_instance_rid.is_valid()) {
					rs->instance_set_visible(p_emitter->ribbon_instance_rid, false);
				}
			}
		}
		return;
	}
	if (p_emitter->paused && !p_emitter->render_dirty && !p_emitter->render_hidden && p_emitter->render_resources_created) {
		p_emitter->render_us = 0.0;
		return;
	}
	if (p_emitter->render_hidden) {
		p_emitter->render_hidden = false;
		RenderingServer *rs = RenderingServer::get_singleton();
		if (rs && p_emitter->ribbon_instance_rid.is_valid()) {
			rs->instance_set_visible(p_emitter->ribbon_instance_rid, true);
		}
	}
	p_emitter->render_dirty = false;
	_stage_sync_render(p_emitter);
}

// Ribbon trail of one emitter: a triangle strip, two vertices per particle. The surface is built once with room
// for a power of two of particles (marked for dynamic update) and rebuilt only when the trail outgrows it; every
// other frame writes the vertices in place with mesh_surface_update_vertex_region / _attribute_region, so a frame
// allocates nothing and the GPU buffers are not freed and recreated. Vertices past the live trail collapse onto
// its last point (zero-area triangles) and the mesh carries the trail's bounds as its custom AABB.
void AstraParticlesEcsWorld::_sync_ribbon(AstraParticleEmitter *p_emitter, RenderingServer *p_rs) {
	const AstraParticleSoABuffer &soa = p_emitter->particles;
	const uint32_t n = soa.count;
	const uint64_t format = RSE::ARRAY_FORMAT_VERTEX | RSE::ARRAY_FORMAT_COLOR | RSE::ARRAY_FORMAT_TEX_UV | RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE;
	if (n > p_emitter->ribbon_capacity) {
		uint32_t cap = Math::next_power_of_2(MAX(n, 32u));
		if (cap > p_emitter->desc.max_particles) {
			cap = MAX(n, p_emitter->desc.max_particles);
		}
		const int vcount = int(cap) * 2;
		PackedVector3Array verts;
		PackedColorArray cols;
		PackedVector2Array uvs;
		verts.resize(vcount);
		cols.resize(vcount);
		uvs.resize(vcount);
		verts.fill(Vector3());
		cols.fill(Color(0, 0, 0, 0));
		uvs.fill(Vector2());
		Array surf;
		surf.resize(RSE::ARRAY_MAX);
		surf[RSE::ARRAY_VERTEX] = verts;
		surf[RSE::ARRAY_COLOR] = cols;
		surf[RSE::ARRAY_TEX_UV] = uvs;
		p_rs->mesh_clear(p_emitter->ribbon_mesh_rid);
		p_rs->mesh_add_surface_from_arrays(p_emitter->ribbon_mesh_rid, RSE::PRIMITIVE_TRIANGLE_STRIP, surf, Array(), Dictionary(), RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE);

		uint32_t offsets[RSE::ARRAY_MAX];
		uint32_t vertex_size = 0, normal_size = 0, attrib_size = 0, skin_size = 0;
		p_rs->mesh_surface_make_offsets_from_format(format, vcount, 0, offsets, vertex_size, normal_size, attrib_size, skin_size);
		p_emitter->ribbon_vertex_stride = vertex_size;
		p_emitter->ribbon_attrib_stride = attrib_size;
		p_emitter->ribbon_color_offset = offsets[RSE::ARRAY_COLOR];
		p_emitter->ribbon_uv_offset = offsets[RSE::ARRAY_TEX_UV];
		p_emitter->ribbon_vertex_bytes.resize(int64_t(vcount) * vertex_size);
		p_emitter->ribbon_attrib_bytes.resize(int64_t(vcount) * attrib_size);
		memset(p_emitter->ribbon_vertex_bytes.ptrw(), 0, p_emitter->ribbon_vertex_bytes.size());
		memset(p_emitter->ribbon_attrib_bytes.ptrw(), 0, p_emitter->ribbon_attrib_bytes.size());
		p_emitter->ribbon_capacity = cap;
		p_emitter->ribbon_written = 0;
		p_emitter->ribbon_surface_builds++;
	}

	const uint32_t vstride = p_emitter->ribbon_vertex_stride;
	const uint32_t astride = p_emitter->ribbon_attrib_stride;
	const uint32_t col_ofs = p_emitter->ribbon_color_offset;
	const uint32_t uv_ofs = p_emitter->ribbon_uv_offset;
	uint8_t *vw = p_emitter->ribbon_vertex_bytes.ptrw();
	uint8_t *aw = p_emitter->ribbon_attrib_bytes.ptrw();
	auto put_vertex = [&](uint32_t p_index, const Vector3 &p_pos, const uint8_t p_color[4], const Vector2 &p_uv) {
		const float pos[3] = { float(p_pos.x), float(p_pos.y), float(p_pos.z) };
		memcpy(vw + size_t(p_index) * vstride, pos, sizeof(pos));
		memcpy(aw + size_t(p_index) * astride + col_ofs, p_color, 4);
		const float uv[2] = { float(p_uv.x), float(p_uv.y) };
		memcpy(aw + size_t(p_index) * astride + uv_ofs, uv, sizeof(uv));
	};

	AABB bounds;
	for (uint32_t i = 0; i < n; ++i) {
		const Vector3 &p = soa.pos[i];
		const Vector3 tangent = (i + 1 < n) ? (soa.pos[i + 1] - p) : (p - soa.pos[i - 1]);
		Vector3 side = tangent.cross(Vector3(0.0f, 1.0f, 0.0f));
		if (side.length_squared() < 1e-5f) {
			side = Vector3(1.0f, 0.0f, 0.0f);
		} else {
			side.normalize();
		}
		const float half_w = soa.size[i] * 0.5f;
		const float u = float(i) / float(n - 1);
		// The same 8-bit conversion mesh_add_surface_from_arrays applies to ARRAY_COLOR.
		const Color &c = soa.color[i];
		const uint8_t color8[4] = {
			uint8_t(CLAMP(c.r * 255.0, 0.0, 255.0)),
			uint8_t(CLAMP(c.g * 255.0, 0.0, 255.0)),
			uint8_t(CLAMP(c.b * 255.0, 0.0, 255.0)),
			uint8_t(CLAMP(c.a * 255.0, 0.0, 255.0))
		};
		const Vector3 a = p - side * half_w;
		const Vector3 b = p + side * half_w;
		put_vertex(i * 2, a, color8, Vector2(u, 0.0f));
		put_vertex(i * 2 + 1, b, color8, Vector2(u, 1.0f));
		if (i == 0) {
			bounds = AABB(a, Vector3());
		} else {
			bounds.expand_to(a);
		}
		bounds.expand_to(b);
	}
	// What the last frame drew past this trail collapses onto its last point.
	const uint32_t prev_points = MIN(p_emitter->ribbon_written, p_emitter->ribbon_capacity);
	if (prev_points > n) {
		const Vector3 last = soa.pos[n - 1];
		const uint8_t clear8[4] = { 0, 0, 0, 0 };
		for (uint32_t v = n * 2; v < prev_points * 2; ++v) {
			put_vertex(v, last, clear8, Vector2(1.0f, 0.0f));
		}
	}
	p_emitter->ribbon_written = n;

	// The whole surface goes up (at most twice the trail, as the capacity is a power of two): a sub-range would
	// need a new byte array every frame. The Vector is copy-on-write, so passing it copies nothing.
	p_rs->mesh_surface_update_vertex_region(p_emitter->ribbon_mesh_rid, 0, 0, p_emitter->ribbon_vertex_bytes);
	p_rs->mesh_surface_update_attribute_region(p_emitter->ribbon_mesh_rid, 0, 0, p_emitter->ribbon_attrib_bytes);
	p_rs->mesh_set_custom_aabb(p_emitter->ribbon_mesh_rid, bounds.grow(0.01f));
}

void AstraParticlesEcsWorld::_stage_sync_render(AstraParticleEmitter *p_emitter) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	if (headless_render_disabled || !p_emitter->scenario_rid.is_valid()) {
		p_emitter->render_us = 0.0;
		return;
	}
	_ensure_render_resources(p_emitter);
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !p_emitter->multimesh_rid.is_valid()) {
		p_emitter->render_us = 0.0;
		return;
	}
	_apply_render_assets(p_emitter);

	const uint32_t n = p_emitter->particles.count;
	const bool is_ribbon = (p_emitter->desc.render_mode == ASTRA_RENDER_RIBBON_TRAIL) || ((p_emitter->desc.behavior_mask & ASTRA_BEHAVIOR_TRAIL_RIBBON) != 0);
	if (is_ribbon && n >= 2) {
		if (!p_emitter->ribbon_mesh_rid.is_valid()) {
			p_emitter->ribbon_mesh_rid = rs->mesh_create();
			p_emitter->ribbon_instance_rid = rs->instance_create();
			rs->instance_set_base(p_emitter->ribbon_instance_rid, p_emitter->ribbon_mesh_rid);
			if (p_emitter->scenario_rid.is_valid()) {
				rs->instance_set_scenario(p_emitter->ribbon_instance_rid, p_emitter->scenario_rid);
			}
		}
		_sync_ribbon(p_emitter, rs);
	}

	// multimesh_set_buffer requires buffer.size() == instances * 16 exactly, where instances is the
	// allocation, not the live count. The allocation grows to the live count (in powers of two, up to
	// max_particles) instead of starting at max_particles, so an emitter uploads what it uses.
	if (n > p_emitter->mm_allocated) {
		uint32_t alloc = Math::next_power_of_2(MAX(n, 64u));
		if (alloc > p_emitter->desc.max_particles) {
			alloc = MAX(n, p_emitter->desc.max_particles);
		}
		rs->multimesh_allocate_data(p_emitter->multimesh_rid, int(alloc), RSE::MULTIMESH_TRANSFORM_3D, true, false);
		p_emitter->mm_allocated = alloc;
		p_emitter->render_buffer.resize(int64_t(alloc) * 16);
		memset(p_emitter->render_buffer.ptrw(), 0, size_t(alloc) * 16 * sizeof(float));
		p_emitter->mm_written = 0;
	}
	rs->multimesh_set_visible_instances(p_emitter->multimesh_rid, int(n));
	if (n > 0 || p_emitter->mm_written > 0) {
		// 12 floats transform + 4 floats color = 16 floats per instance.
		float *w = p_emitter->render_buffer.ptrw();
		const AstraParticleSoABuffer &soa = p_emitter->particles;
		for (uint32_t i = 0; i < n; ++i) {
			const float s = soa.size[i];
			const Vector3 &p = soa.pos[i];
			const Color &c = soa.color[i];
			float *dst = w + i * 16;
			dst[0] = s; dst[1] = 0.0f; dst[2] = 0.0f; dst[3] = p.x;
			dst[4] = 0.0f; dst[5] = s; dst[6] = 0.0f; dst[7] = p.y;
			dst[8] = 0.0f; dst[9] = 0.0f; dst[10] = s; dst[11] = p.z;
			dst[12] = c.r; dst[13] = c.g; dst[14] = c.b; dst[15] = c.a;
		}
		// Instances the last sync wrote past the live count go back to zero, as in a new buffer: they
		// aren't drawn, but the MultiMesh bounds are computed over every instance.
		const uint32_t written = MIN(p_emitter->mm_written, p_emitter->mm_allocated);
		if (written > n) {
			memset(w + size_t(n) * 16, 0, size_t(written - n) * 16 * sizeof(float));
		}
		p_emitter->mm_written = n;
		rs->multimesh_set_buffer(p_emitter->multimesh_rid, p_emitter->render_buffer);
	}
	p_emitter->render_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

// Starts the step of one emitter: drops what the previous step queued, decides whether the emitter
// is simulated (active, not muted, not hidden by solo, not culled by distance) and sets its
// significance tier. Returns false when the emitter is not simulated.
bool AstraParticlesEcsWorld::_begin_step(AstraParticleEmitter *p_emitter, bool p_solo_active) {
	p_emitter->pending_events.clear();
	p_emitter->pending_sub_spawns_death.clear();
	p_emitter->pending_sub_spawns_collide.clear();
	p_emitter->physx_collide_pending = false;

	if (!p_emitter->active || p_emitter->muted || (p_solo_active && !p_emitter->solo)) {
		p_emitter->culled = true;
		p_emitter->spawn_us = 0.0;
		p_emitter->force_us = 0.0;
		p_emitter->collide_us = 0.0;
		p_emitter->render_us = 0.0;
		return false;
	}
	if (has_camera_context) {
		const float dist = p_emitter->world_transform.origin.distance_to(camera_position);
		if (dist > 250.0f) {
			p_emitter->significance_tier = 4; // Culled
			p_emitter->culled = true;
			return false;
		} else if (dist > 140.0f) {
			p_emitter->significance_tier = 3;
		} else if (dist > 75.0f) {
			p_emitter->significance_tier = 2;
		} else if (dist > 30.0f) {
			p_emitter->significance_tier = 1;
		} else {
			p_emitter->significance_tier = 0;
		}
	}
	p_emitter->culled = false;

	return true;
}

void AstraParticlesEcsWorld::_step_emitter(AstraParticleEmitter *p_emitter, double p_delta, bool p_solo_active) {
	if (!_begin_step(p_emitter, p_solo_active) || p_emitter->paused) {
		return;
	}

	_stage_spawn(p_emitter, p_delta);
	_stage_forces(p_emitter, p_delta);
	_stage_integrate_collide(p_emitter, p_delta);
}

void AstraParticlesEcsWorld::_worker_step_callback(void *p_userdata, uint32_t p_index) {
	WorkerContext *ctx = static_cast<WorkerContext *>(p_userdata);
	AstraParticleEmitter *em = ctx->world->emitters[p_index];
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	ctx->world->_step_emitter(em, ctx->delta, ctx->solo_active);
	em->sim_us = OS::get_singleton()->get_ticks_usec() - t0;
}

// Whether the forces and motion of this emitter are split into blocks on the WorkerThreadPool in the
// step about to start. The particle count is the one before the emitter's own spawn stage, so an
// emitter that crosses the threshold by spawning takes the block path from its next step on.
bool AstraParticlesEcsWorld::_use_blocks(const AstraParticleEmitter *p_emitter) const {
	// Every sample of the wind server takes its mutex, so blocks that sample it for each particle
	// would queue on that mutex. Such an emitter keeps the serial step.
	if (!particle_blocks_enabled || p_emitter->desc.sample_wind_server || p_emitter->particles.count < ASTRA_PARTICLE_BLOCK_MIN_PARTICLES) {
		return false;
	}
	const WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	return pool && pool->get_thread_count() >= int(ASTRA_PARTICLE_BLOCK_MIN_THREADS);
}

// Issues the blocks of one emitter: forces, then motion, each over its own range of particles.
void AstraParticlesEcsWorld::_issue_blocks(AstraParticleEmitter *p_emitter, double p_delta) {
	AstraParticleBlockContext &ctx = p_emitter->block_ctx;
	ctx.soa = &p_emitter->particles;
	ctx.count = p_emitter->particles.count;
	ctx.dt = float(p_delta);
	_get_force_params(p_emitter, p_delta, ctx.params);
	ctx.last_block_us.store(0, std::memory_order_relaxed);

	const int block_count = int((ctx.count + ASTRA_PARTICLE_BLOCK_SIZE - 1) / ASTRA_PARTICLE_BLOCK_SIZE);
	// One pulling task per block at most, so that a small group wakes no idle thread.
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	const int tasks = MIN(block_count, MAX(1, pool->get_thread_count()));
	ctx.issue_us = OS::get_singleton()->get_ticks_usec();
	p_emitter->block_group = pool->add_native_group_task(_worker_block_callback, &ctx, block_count, tasks, true, block_task_name);
}

void AstraParticlesEcsWorld::_worker_block_callback(void *p_userdata, uint32_t p_block) {
	AstraParticleBlockContext *ctx = static_cast<AstraParticleBlockContext *>(p_userdata);
	const uint32_t begin = p_block * ASTRA_PARTICLE_BLOCK_SIZE;
	const uint32_t end = MIN(begin + ASTRA_PARTICLE_BLOCK_SIZE, ctx->count);

	_forces_range(ctx->params, *ctx->soa, begin, end);
	_integrate_range(*ctx->soa, ctx->dt, begin, end);

	// Latest end of a block. Relaxed is enough: the issuing thread reads it only after the pool has
	// completed the group, which also makes the particle data of every block visible to it.
	uint64_t latest = ctx->last_block_us.load(std::memory_order_relaxed);
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	while (now > latest && !ctx->last_block_us.compare_exchange_weak(latest, now, std::memory_order_relaxed)) {
	}
}

// Runs the simulation stage with the forces and motion of every emitter above the block threshold
// split into blocks on the WorkerThreadPool. Returns false, having done nothing, when no emitter
// takes the block path, so that step() keeps its per-emitter path.
//
// The pool has one queue and a thread waiting for a group sleeps instead of helping, so the order is
// this: the block group of each large emitter is issued as soon as its own spawn stage is done; the
// other emitters run their whole simulation on the calling thread while the workers process the
// blocks; all groups are waited for once; last the serial tail of the large emitters (removal,
// collision, sub-emitter requests, curves over life) runs on the calling thread. Every part reads
// and writes only its own emitter or its own particles, so the result does not depend on the order
// in which the workers finish.
bool AstraParticlesEcsWorld::_step_with_blocks(double p_delta, bool p_solo_active) {
	last_block_emitters = 0;

	bool any_blocks = false;
	for (uint32_t i = 0; i < emitters.size() && !any_blocks; ++i) {
		any_blocks = _use_blocks(emitters[i]);
	}
	if (!any_blocks) {
		return false;
	}

	// 1. Begin every emitter and issue the blocks of each large one.
	for (uint32_t i = 0; i < emitters.size(); ++i) {
		AstraParticleEmitter *em = emitters[i];
		em->block_group = -1;
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		if (_begin_step(em, p_solo_active) && !em->paused && _use_blocks(em)) {
			_stage_spawn(em, p_delta);
			_issue_blocks(em, p_delta);
		}
		em->sim_us = OS::get_singleton()->get_ticks_usec() - t0;
	}

	// 2. While the workers process the blocks, the other emitters take the serial path here.
	for (uint32_t i = 0; i < emitters.size(); ++i) {
		AstraParticleEmitter *em = emitters[i];
		if (em->block_group >= 0 || em->culled || em->paused) {
			continue;
		}
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		_stage_spawn(em, p_delta);
		_stage_forces(em, p_delta);
		_stage_integrate_collide(em, p_delta);
		em->sim_us = OS::get_singleton()->get_ticks_usec() - t0;
	}

	// 3. One wait for every group of this step.
	for (uint32_t i = 0; i < emitters.size(); ++i) {
		if (emitters[i]->block_group >= 0) {
			WorkerThreadPool::get_singleton()->wait_for_group_task_completion(emitters[i]->block_group);
		}
	}

	// 4. Serial tail of the large emitters.
	for (uint32_t i = 0; i < emitters.size(); ++i) {
		AstraParticleEmitter *em = emitters[i];
		if (em->block_group < 0) {
			continue;
		}
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		_stage_resolve(em);
		const uint64_t tail_us = OS::get_singleton()->get_ticks_usec() - t0;
		const uint64_t blocks_us = em->block_ctx.last_block_us.load(std::memory_order_relaxed) - em->block_ctx.issue_us;
		em->force_us = double(blocks_us);
		em->sim_us += blocks_us + tail_us;
		last_block_emitters++;
	}

	return true;
}

void AstraParticlesEcsWorld::step(double p_delta) {
	const uint64_t frame_t0 = Time::get_singleton()->get_ticks_usec();
	sim_time += p_delta;

	bool solo_active = false;
	for (uint32_t i = 0; i < emitters.size(); ++i) {
		if (emitters[i]->solo) {
			solo_active = true;
			break;
		}
	}

	if (!_step_with_blocks(p_delta, solo_active)) {
		if (emitters.size() > 1 && WorkerThreadPool::get_singleton()) {
			WorkerContext ctx;
			ctx.world = this;
			ctx.delta = p_delta;
			ctx.solo_active = solo_active;
			WorkerThreadPool::GroupID gid = WorkerThreadPool::get_singleton()->add_native_group_task(
					_worker_step_callback, &ctx, int(emitters.size()), -1, true, "AstraParticlesEcsStep");
			WorkerThreadPool::get_singleton()->wait_for_group_task_completion(gid);
		} else {
			for (uint32_t i = 0; i < emitters.size(); ++i) {
				const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
				_step_emitter(emitters[i], p_delta, solo_active);
				emitters[i]->sim_us = OS::get_singleton()->get_ticks_usec() - t0;
			}
		}
	}

	// PhysX collision of every emitter that has it, in one ray batch from this thread.
	_cast_collision_rays();

	// Main-thread pass: flush events, trigger sub-emitters, sync RenderingServer, aggregate telemetry.
	AstraParticleTelemetry telem;
	telem.quality_tier = uint32_t(global_quality_tier);

	for (uint32_t i = 0; i < emitters.size(); ++i) {
		AstraParticleEmitter *em = emitters[i];
		const uint64_t pass_t0 = OS::get_singleton()->get_ticks_usec();

		for (uint32_t e = 0; e < em->pending_events.size(); ++e) {
			_push_event(em->pending_events[e]);
			if (em->pending_events[e].type == ASTRA_EVENT_COLLIDE) {
				telem.collision_events++;
			}
		}
		for (uint32_t s = 0; s < em->pending_sub_spawns_death.size(); ++s) {
			if (emit_burst(em->desc.sub_emitter_on_death_id, em->desc.sub_emitter_burst_count, &em->pending_sub_spawns_death[s])) {
				telem.sub_emitter_spawns += em->desc.sub_emitter_burst_count;
			}
		}
		for (uint32_t s = 0; s < em->pending_sub_spawns_collide.size(); ++s) {
			if (emit_burst(em->desc.sub_emitter_on_collide_id, em->desc.sub_emitter_burst_count, &em->pending_sub_spawns_collide[s])) {
				telem.sub_emitter_spawns += em->desc.sub_emitter_burst_count;
			}
		}

		_sync_render_if_visible(em);

		if (em->active && !em->muted && !em->culled) {
			telem.active_emitters++;
		}
		if (em->culled) {
			telem.culled_emitters++;
		}
		if (em->gpu_active) {
			telem.gpu_emitters++;
			if (!headless_render_disabled && gpu_backend.is_rd_available() &&
					gpu_backend.ensure_emitter(em->id, em->desc.max_particles, uint32_t(global_quality_tier))) {
				telem.gpu_sim_us += gpu_backend.dispatch_compute(
						em->id, p_delta, sim_time, em->desc, global_wind, uint32_t(global_quality_tier));
			}
		}
		telem.active_particles += em->particles.count;
		telem.total_capacity += em->particles.capacity;
		telem.spawn_us += em->spawn_us;
		telem.force_us += em->force_us;
		telem.collide_us += em->collide_us;
		telem.render_sync_us += em->render_us;
		telem.memory_bytes += em->particles.get_memory_bytes();

		// Simulation part plus this pass is the emitter's whole share of the step. Written in place.
		em->last_step_us = em->sim_us + (OS::get_singleton()->get_ticks_usec() - pass_t0);
		astra_particles_smooth_timing(em->avg_step_us, em->last_step_us);
	}

	telem.cpu_sim_us = double(Time::get_singleton()->get_ticks_usec() - frame_t0);
	last_telemetry = telem;
}

void AstraParticlesEcsWorld::get_emitter_ids(LocalVector<uint32_t> &r_ids) const {
	r_ids.resize(emitters.size());
	for (uint32_t i = 0; i < emitters.size(); ++i) {
		r_ids[i] = emitters[i]->id;
	}
}

bool AstraParticlesEcsWorld::get_emitter_audit(uint32_t p_id, AstraParticleEmitterAudit &r_out) const {
	AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	r_out.emitter_id = em->id;
	r_out.name = em->desc.name;
	r_out.active_particles = em->particles.count;
	r_out.max_particles = em->particles.capacity;
	r_out.behavior_mask = em->desc.behavior_mask;
	r_out.render_mode = uint32_t(em->desc.render_mode);
	r_out.significance_tier = em->significance_tier;
	r_out.active = em->active;
	r_out.paused = em->paused;
	r_out.muted = em->muted;
	r_out.solo = em->solo;
	r_out.culled = em->culled;
	r_out.gpu_active = em->gpu_active;
	r_out.spawn_us = em->spawn_us;
	r_out.force_us = em->force_us;
	r_out.collide_us = em->collide_us;
	r_out.render_us = em->render_us;
	r_out.total_us = em->spawn_us + em->force_us + em->collide_us + em->render_us;
	r_out.memory_bytes = em->particles.get_memory_bytes();
	return true;
}

bool AstraParticlesEcsWorld::get_emitter_timing(uint32_t p_id, AstraParticleEmitterTiming &r_out) const {
	const AstraParticleEmitter *em = get_emitter(p_id);
	if (!em) {
		return false;
	}
	r_out.emitter_id = em->id;
	r_out.particles = em->particles.count;
	r_out.last_step_us = em->last_step_us;
	r_out.avg_step_us = em->avg_step_us;
	// Indirect render submissions are timed by the GPU backend, which owns the emitter's buffers.
	gpu_backend.get_emitter_render_timing(p_id, r_out.last_render_us, r_out.avg_render_us);
	return true;
}

uint32_t AstraParticlesEcsWorld::poll_events(AstraParticleEvent *p_out, uint32_t p_max_events) {
	if (!p_out || p_max_events == 0 || event_count == 0) {
		return 0;
	}
	const uint32_t to_read = MIN(event_count, p_max_events);
	const uint32_t start = (event_write_cursor + MAX_EVENT_RING - event_count) % MAX_EVENT_RING;
	for (uint32_t i = 0; i < to_read; ++i) {
		p_out[i] = event_ring[(start + i) % MAX_EVENT_RING];
	}
	event_count -= to_read;
	return to_read;
}
