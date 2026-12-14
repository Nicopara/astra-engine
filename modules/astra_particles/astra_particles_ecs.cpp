#include "astra_particles_ecs.h"

#include "core/math/math_funcs.h"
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

// Collision of the particle at p_index, which has been moved for this step: the PhysX raycast, then
// the plane. Queues the events and the sub-emitter requests, applies the response, and returns true
// when the action removed the particle. The caller removes it.
bool AstraParticlesEcsWorld::_collide_particle(AstraParticleEmitter *p_emitter, uint32_t p_index, bool p_use_physx_collide, bool p_use_plane_collide, bool p_sub_on_collide) {
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;

#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	if (p_use_physx_collide) {
		Vector3 seg = soa.pos[p_index] - soa.prev_pos[p_index];
		float seg_len = seg.length();
		if (seg_len > 1e-4f) {
			AstraRayQuery q = {};
			q.origin = { (float)soa.prev_pos[p_index].x, (float)soa.prev_pos[p_index].y, (float)soa.prev_pos[p_index].z };
			Vector3 dir = seg / seg_len;
			q.direction = { (float)dir.x, (float)dir.y, (float)dir.z };
			q.max_distance = seg_len;
			q.collision_mask = 0xFFFFFFFFu;
			AstraRayHitResult hit = {};
			if (astra_physx_raycast_batch(physics_space_rid_u64, &q, &hit, 1) > 0 && hit.flags != 0) {
				Vector3 nrm(hit.normal.x, hit.normal.y, hit.normal.z);
				soa.pos[p_index] = Vector3(hit.position.x, hit.position.y, hit.position.z) + nrm * 0.01f;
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
					float vn = soa.vel[p_index].dot(nrm);
					if (vn < 0.0f) {
						Vector3 v_n = nrm * vn;
						Vector3 v_t = soa.vel[p_index] - v_n;
						soa.vel[p_index] = v_t * (1.0f - d.collision_friction) - v_n * d.collision_bounce;
					}
				}
			}
		}
	}
#endif

	if (p_use_plane_collide && soa.pos[p_index].y <= d.collision_plane_y) {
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

// Ages and moves the particles of one emitter, without touching death removal, collision or the
// curves over life: the first half of the step, split out so the collision stage can run on its
// own, once every emitter has moved (see _stage_collide_resolve and step()).
void AstraParticlesEcsWorld::_stage_integrate(AstraParticleEmitter *p_emitter, double p_delta) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const float dt = float(p_delta);
	for (uint32_t i = 0; i < soa.count; ++i) {
		soa.age[i] += dt;
		if (soa.age[i] < soa.lifetime[i]) {
			soa.prev_pos[i] = soa.pos[i];
			soa.pos[i] += soa.vel[i] * dt;
		}
	}
	p_emitter->collide_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

void AstraParticlesEcsWorld::_stage_integrate_collide(AstraParticleEmitter *p_emitter, double p_delta) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;
	const float dt = float(p_delta);

	const bool use_plane_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PLANE) != 0;
	const bool use_physx_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PHYSX) != 0 && physics_space_rid_u64 != 0;
	const bool sub_on_collide = (d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE) != 0 && d.sub_emitter_on_collide_id != 0;
	// With neither, the two helpers below would leave every particle unchanged.
	const bool any_collision = use_physx_collide || use_plane_collide;
	const bool any_curve = (d.behavior_mask & (ASTRA_BEHAVIOR_COLOR_OVER_LIFE | ASTRA_BEHAVIOR_SIZE_OVER_LIFE)) != 0;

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
		if (any_collision && _collide_particle(p_emitter, i, use_physx_collide, use_plane_collide, sub_on_collide)) {
			soa.swap_remove(i);
			continue;
		}

		if (any_curve) {
			_apply_life_curves(p_emitter, i);
		}
		i++;
	}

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

	const bool use_plane_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PLANE) != 0;
	const bool use_physx_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PHYSX) != 0 && physics_space_rid_u64 != 0;
	const bool sub_on_collide = (d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE) != 0 && d.sub_emitter_on_collide_id != 0;
	// With neither, the two helpers below would leave every particle unchanged.
	const bool any_collision = use_physx_collide || use_plane_collide;
	const bool any_curve = (d.behavior_mask & (ASTRA_BEHAVIOR_COLOR_OVER_LIFE | ASTRA_BEHAVIOR_SIZE_OVER_LIFE)) != 0;

	uint32_t i = 0;
	while (i < soa.count) {
		if (soa.age[i] >= soa.lifetime[i]) {
			_record_death(p_emitter, i);
			soa.swap_remove(i);
			continue;
		}

		if (any_collision && _collide_particle(p_emitter, i, use_physx_collide, use_plane_collide, sub_on_collide)) {
			soa.swap_remove(i);
			continue;
		}

		if (any_curve) {
			_apply_life_curves(p_emitter, i);
		}
		i++;
	}

	p_emitter->collide_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

// Removes the particle at p_index, keeping the pass's per-slot physx hit result in place with it,
// so the sweep keeps reading the hit of whatever particle swap_remove moves into the slot.
void AstraParticlesEcsWorld::_remove_particle(AstraParticleEmitter *p_emitter, uint32_t p_index) {
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	const uint32_t last = p_emitter->particles.count - 1;
	// The hit vector exists only when a PhysX collision batch ran this pass.
	if (p_index != last && p_emitter->physx_hits.size() > int64_t(last)) {
		p_emitter->physx_hits[p_index] = p_emitter->physx_hits[last];
	}
#endif
	p_emitter->particles.swap_remove(p_index);
}

// The collision stage of the step, run by the calling thread: removes the dead particles, applies
// the collision responses and queues the events and the sub-emitter requests, and applies the
// curves over life to the survivors.
//
// With the batched stage (the default), the PhysX part of the pass is one raycast batch over
// every particle in the emitter's buffer, issued before the sweep: the N per-particle calls the
// legacy stage made become one call, and the results are resolved in the same slot order the
// per-particle stage checked them, so the events come out in the same order.
//
// Thread contract: astra_physx_raycast_batch resolves through GodotPhysXServer3D::
// run_on_physics_thread with the wait flag set, so the call blocks until the physics thread has
// run the query: the return value and the per-slot results are valid synchronously, from any
// thread. The batched stage still runs on the calling thread only (step() and the serial tail of
// the block path): the workers integrate but never wait on the physics thread, and the N
// per-particle waits of the legacy stage become one wait per emitter per collision pass.
void AstraParticlesEcsWorld::_stage_collide_resolve(AstraParticleEmitter *p_emitter) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;

	const bool use_plane_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PLANE) != 0;
	const bool use_physx_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PHYSX) != 0 && physics_space_rid_u64 != 0;
	const bool sub_on_collide = (d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE) != 0 && d.sub_emitter_on_collide_id != 0;
	const bool any_curve = (d.behavior_mask & (ASTRA_BEHAVIOR_COLOR_OVER_LIFE | ASTRA_BEHAVIOR_SIZE_OVER_LIFE)) != 0;

	bool physx_resolved = false;
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	// An emitter with no live particle issues no batch and reports zero for the frame.
	if (use_physx_collide && soa.count > 0) {
		const uint32_t n = soa.count;
		// Grow-only: a steady-state pass reuses the same query and result storage.
		if (p_emitter->physx_queries.size() < int64_t(n)) {
			p_emitter->physx_queries.resize(n);
			p_emitter->physx_hits.resize(n);
		}
		AstraRayQuery *qs = p_emitter->physx_queries.ptr();
		AstraRayHitResult *hs = p_emitter->physx_hits.ptr();
		for (uint32_t i = 0; i < n; ++i) {
			const Vector3 seg = soa.pos[i] - soa.prev_pos[i];
			const float seg_len = seg.length();
			qs[i] = AstraRayQuery{}; // Zeroed, exactly like the per-particle stage's query.
			qs[i].origin = { (float)soa.prev_pos[i].x, (float)soa.prev_pos[i].y, (float)soa.prev_pos[i].z };
			const Vector3 dir = seg_len > 0.0f ? seg / seg_len : Vector3(0.0f, 1.0f, 0.0f);
			qs[i].direction = { (float)dir.x, (float)dir.y, (float)dir.z };
			// A particle that barely moved queries no distance, like the per-particle stage's
			// seg_len > 1e-4f gate (the batch skips queries of zero distance and keeps the
			// zeroed result of that slot, so the stage never collides what the legacy stage
			// did not query).
			qs[i].max_distance = seg_len > 1e-4f ? seg_len : 0.0f;
			qs[i].collision_mask = 0xFFFFFFFFu;
			qs[i].flags = 0u; // The per-particle stage's query, field for field.
			hs[i] = AstraRayHitResult{};
		}
		// One batch for the whole emitter, once per collision pass.
		const int32_t batch = astra_physx_raycast_batch(physics_space_rid_u64, qs, hs, int32_t(n));
		physx_resolved = p_emitter->physx_batch_hit = batch > 0;
		physx_batches_last_frame++;
	}
#endif

	uint32_t i = 0;
	while (i < soa.count) {
		if (soa.age[i] >= soa.lifetime[i]) {
			_record_death(p_emitter, i);
			_remove_particle(p_emitter, i);
			continue;
		}

		bool killed = false;
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
		if (physx_resolved && p_emitter->physx_hits[i].flags != 0) {
			// The hit response the per-particle stage applied, read from the batch's result.
			const AstraRayHitResult &hit = p_emitter->physx_hits[i];
			Vector3 nrm(hit.normal.x, hit.normal.y, hit.normal.z);
			soa.pos[i] = Vector3(hit.position.x, hit.position.y, hit.position.z) + nrm * 0.01f;
			if (sub_on_collide) {
				p_emitter->pending_sub_spawns_collide.push_back(soa.pos[i]);
			}
			AstraParticleEvent ev;
			ev.type = ASTRA_EVENT_COLLIDE;
			ev.emitter_id = p_emitter->id;
			ev.position = soa.pos[i];
			ev.velocity = soa.vel[i];
			ev.normal = nrm;
			ev.color = soa.color[i];
			p_emitter->pending_events.push_back(ev);

			if (d.collision_action == ASTRA_COLLIDE_KILL) {
				killed = true;
			} else if (d.collision_action == ASTRA_COLLIDE_STICK) {
				soa.vel[i] = Vector3();
			} else if (d.collision_action == ASTRA_COLLIDE_BOUNCE) {
				const float vn = soa.vel[i].dot(nrm);
				if (vn < 0.0f) {
					const Vector3 v_n = nrm * vn;
					const Vector3 v_t = soa.vel[i] - v_n;
					soa.vel[i] = v_t * (1.0f - d.collision_friction) - v_n * d.collision_bounce;
				}
			}
		}
#endif
		if (!killed && use_plane_collide && soa.pos[i].y <= d.collision_plane_y) {
			soa.pos[i].y = d.collision_plane_y;
			if (sub_on_collide) {
				p_emitter->pending_sub_spawns_collide.push_back(soa.pos[i]);
			}
			AstraParticleEvent ev;
			ev.type = ASTRA_EVENT_COLLIDE;
			ev.emitter_id = p_emitter->id;
			ev.position = soa.pos[i];
			ev.velocity = soa.vel[i];
			ev.normal = Vector3(0.0f, 1.0f, 0.0f);
			ev.color = soa.color[i];
			p_emitter->pending_events.push_back(ev);

			if (d.collision_action == ASTRA_COLLIDE_KILL) {
				killed = true;
			} else if (d.collision_action == ASTRA_COLLIDE_STICK) {
				soa.vel[i] = Vector3();
			} else if (d.collision_action == ASTRA_COLLIDE_BOUNCE) {
				if (soa.vel[i].y < 0.0f) {
					soa.vel[i].y = -soa.vel[i].y * d.collision_bounce;
					soa.vel[i].x *= (1.0f - d.collision_friction);
					soa.vel[i].z *= (1.0f - d.collision_friction);
				}
			}
		}

		if (killed) {
			_remove_particle(p_emitter, i);
			continue;
		}
		if (any_curve) {
			_apply_life_curves(p_emitter, i);
		}
		i++;
	}

	p_emitter->collide_us += double(Time::get_singleton()->get_ticks_usec() - t0);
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
	rs->multimesh_allocate_data(p_emitter->multimesh_rid, p_emitter->desc.max_particles, RSE::MULTIMESH_TRANSFORM_3D, true, false);
	p_emitter->instance_rid = rs->instance_create();
	rs->instance_set_base(p_emitter->instance_rid, p_emitter->multimesh_rid);
	if (p_emitter->scenario_rid.is_valid()) {
		rs->instance_set_scenario(p_emitter->instance_rid, p_emitter->scenario_rid);
	}
	p_emitter->render_resources_created = true;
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
	p_emitter->render_resources_created = false;
}

void AstraParticlesEcsWorld::_stage_sync_render(AstraParticleEmitter *p_emitter) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	p_emitter->multimesh_set_buffer_calls_last_frame = 0;
	p_emitter->ribbon_uploads_last_frame = 0;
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
		rs->mesh_clear(p_emitter->ribbon_mesh_rid);
		const AstraParticleSoABuffer &soa = p_emitter->particles;
		// The ribbon's vertex, color and UV storage lives in the emitter: it grows only when the
		// trail grows past its peak, and a frame with a shorter trail reuses the same storage.
		PackedVector3Array &verts = p_emitter->ribbon_verts;
		PackedColorArray &cols = p_emitter->ribbon_cols;
		PackedVector2Array &uvs = p_emitter->ribbon_uvs;
		const int64_t need = int64_t(n) * 2;
		if (verts.size() != need) {
			verts.resize(need);
			cols.resize(need);
			uvs.resize(need);
		}
		Vector3 *vw = verts.ptrw();
		Color *cw = cols.ptrw();
		Vector2 *uw = uvs.ptrw();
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
			vw[i * 2] = p - side * half_w;
			vw[i * 2 + 1] = p + side * half_w;
			cw[i * 2] = soa.color[i];
			cw[i * 2 + 1] = soa.color[i];
			uw[i * 2] = Vector2(u, 0.0f);
			uw[i * 2 + 1] = Vector2(u, 1.0f);
		}
		Array surf;
		surf.resize(RSE::ARRAY_MAX);
		surf[RSE::ARRAY_VERTEX] = verts;
		surf[RSE::ARRAY_COLOR] = cols;
		surf[RSE::ARRAY_TEX_UV] = uvs;
		rs->mesh_add_surface_from_arrays(p_emitter->ribbon_mesh_rid, RSE::PRIMITIVE_TRIANGLE_STRIP, surf);
		p_emitter->ribbon_uploads_last_frame = 1;
	}

	// multimesh_set_buffer requires buffer.size() == instances * 16 exactly, where
	// instances is the allocation (not the live particle count). Writing n*16 was
	// rejected by the renderer every frame once n != capacity.
	const int mm_instances = rs->multimesh_get_instance_count(p_emitter->multimesh_rid);
	rs->multimesh_set_visible_instances(p_emitter->multimesh_rid, MIN(int(n), mm_instances));
	if (n > 0 && mm_instances > 0 && int(n) <= mm_instances) {
		// 12 floats transform + 4 floats color = 16 floats per instance. The buffer lives in the
		// emitter and keeps the allocation's full size: it is allocated once, at the emitter's
		// capacity, and never again. The instances beyond the live particles are invisible, and
		// their floats are kept zero so the unused tail is always clean.
		PackedFloat32Array &buf = p_emitter->multimesh_buffer;
		const int64_t full = int64_t(mm_instances) * 16;
		if (buf.size() != full) {
			buf.resize(full);
		}
		float *w = buf.ptrw();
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
		for (int64_t f = int64_t(n) * 16; f < full; ++f) {
			w[f] = 0.0f;
		}
		// The one and only upload of the frame for this multimesh.
		rs->multimesh_set_buffer(p_emitter->multimesh_rid, buf);
		p_emitter->multimesh_set_buffer_calls_last_frame = 1;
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
		p_emitter->simulated_this_step = false;
		return;
	}

	_stage_spawn(p_emitter, p_delta);
	_stage_forces(p_emitter, p_delta);
	if (legacy_collision_stage) {
		_stage_integrate_collide(p_emitter, p_delta);
	} else {
		_stage_integrate(p_emitter, p_delta);
		// Its collision stage runs on the calling thread after this emitter's stages (see step()).
		p_emitter->simulated_this_step = true;
	}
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
		if (legacy_collision_stage) {
			_stage_integrate_collide(em, p_delta);
		} else {
			_stage_integrate(em, p_delta);
			em->simulated_this_step = true; // Its collision runs in the tail pass below, on this thread.
		}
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
		if (legacy_collision_stage) {
			_stage_resolve(em);
		} else {
			_stage_collide_resolve(em);
		}
		const uint64_t tail_us = OS::get_singleton()->get_ticks_usec() - t0;
		const uint64_t blocks_us = em->block_ctx.last_block_us.load(std::memory_order_relaxed) - em->block_ctx.issue_us;
		em->force_us = double(blocks_us);
		em->sim_us += blocks_us + tail_us;
		last_block_emitters++;
	}

	// 5. The batched collision stage of the small emitters that ran serially above, on this thread.
	if (!legacy_collision_stage) {
		for (uint32_t i = 0; i < emitters.size(); ++i) {
			AstraParticleEmitter *em = emitters[i];
			if (!em->simulated_this_step) {
				continue;
			}
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			_stage_collide_resolve(em);
			em->sim_us += OS::get_singleton()->get_ticks_usec() - t0;
		}
	}

	return true;
}

void AstraParticlesEcsWorld::step(double p_delta) {
	const uint64_t frame_t0 = Time::get_singleton()->get_ticks_usec();
	sim_time += p_delta;
	physx_batches_last_frame = 0;

	bool solo_active = false;
	for (uint32_t i = 0; i < emitters.size(); ++i) {
		emitters[i]->simulated_this_step = false;
		// Every audit timing is one step, including paused and culled emitters.
		emitters[i]->spawn_us = 0.0;
		emitters[i]->force_us = 0.0;
		emitters[i]->collide_us = 0.0;
		emitters[i]->render_us = 0.0;
		if (emitters[i]->solo) {
			solo_active = true;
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

		// The batched collision stage of this step, for every emitter that ran its simulation
		// stages above: one raycast batch per emitter, always on this thread. The workers never
		// issue the batch (see the thread contract of _stage_collide_resolve).
		if (!legacy_collision_stage) {
			for (uint32_t i = 0; i < emitters.size(); ++i) {
				AstraParticleEmitter *em = emitters[i];
				if (!em->simulated_this_step) {
					continue;
				}
				const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
				_stage_collide_resolve(em);
				em->sim_us += OS::get_singleton()->get_ticks_usec() - t0;
			}
		}
	}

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

		_stage_sync_render(em);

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
	r_out.multimesh_buffer_bytes = uint64_t(em->multimesh_buffer.size()) * sizeof(float);
	r_out.multimesh_set_buffer_calls_last_frame = em->multimesh_set_buffer_calls_last_frame;
	r_out.ribbon_buffer_bytes =
			uint64_t(em->ribbon_verts.size()) * sizeof(Vector3) +
			uint64_t(em->ribbon_cols.size()) * sizeof(Color) +
			uint64_t(em->ribbon_uvs.size()) * sizeof(Vector2);
	r_out.ribbon_uploads_last_frame = em->ribbon_uploads_last_frame;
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
