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

void AstraParticlesEcsWorld::_stage_spawn(AstraParticleEmitter *p_emitter, double p_delta, uint32_t p_budget_cap) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	const AstraParticleArchetypeDesc &d = p_emitter->desc;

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
		if (p_emitter->particles.count >= p_budget_cap) {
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

void AstraParticlesEcsWorld::_stage_forces(AstraParticleEmitter *p_emitter, double p_delta) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;
	const uint32_t n = soa.count;
	if (n == 0) {
		p_emitter->force_us = 0.0;
		return;
	}

	const bool use_gravity = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_GRAVITY) != 0;
	const bool use_wind = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_WIND) != 0;
	const bool use_turb = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_TURBULENCE) != 0;
	const bool use_vortex = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_VORTEX) != 0;
	const bool use_attractor = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_ATTRACTOR) != 0;
	const bool use_drag = (d.behavior_mask & ASTRA_BEHAVIOR_FORCE_DRAG) != 0;

	const Vector3 grav_acc = d.gravity * d.gravity_scale;
	const Vector3 wind_vel = global_wind * d.wind_scale;
	const WindServer *wind_srv = d.sample_wind_server ? WindServer::get_singleton() : nullptr;
	const AstraGravityServer *grav_srv = d.sample_gravity_server ? AstraGravityServer::get_singleton() : nullptr;
	const float turb_freq = d.turbulence_frequency;
	const float turb_str = d.turbulence_strength;
	const Vector3 vortex_origin = p_emitter->world_transform.origin;
	const Vector3 vortex_axis = d.vortex_axis.length_squared() > 0.0001f ? d.vortex_axis.normalized() : Vector3(0.0f, 1.0f, 0.0f);
	const float dt = float(p_delta);

	for (uint32_t i = 0; i < n; ++i) {
		Vector3 acc;
		if (use_gravity) {
			acc += grav_srv ? (grav_srv->get_gravity(soa.pos[i]) * d.gravity_scale) : grav_acc;
		}
		if (use_wind) {
			const Vector3 wv = wind_srv ? (wind_srv->sample(soa.pos[i]) * d.wind_scale) : wind_vel;
			acc += (wv - soa.vel[i]) * 0.5f;
		}
		if (use_turb) {
			const Vector3 &p = soa.pos[i];
			const float phase = float(sim_time) * 1.7f;
			acc.x += Math::sin(p.y * turb_freq + phase) * turb_str;
			acc.y += Math::cos(p.z * turb_freq - phase) * turb_str;
			acc.z += Math::sin(p.x * turb_freq + phase * 0.7f) * turb_str;
		}
		if (use_vortex) {
			Vector3 rel = soa.pos[i] - vortex_origin;
			Vector3 tangent = vortex_axis.cross(rel);
			acc += tangent * d.vortex_strength;
		}
		if (use_attractor) {
			Vector3 to_att = d.attractor_position - soa.pos[i];
			float dist_sq = MAX(0.05f, to_att.length_squared());
			acc += to_att.normalized() * (d.attractor_strength / dist_sq);
		}
		if (use_drag && d.drag > 0.0f) {
			acc -= soa.vel[i] * d.drag;
		}
		soa.vel[i] += acc * dt;
	}

	p_emitter->force_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

void AstraParticlesEcsWorld::_stage_integrate_collide(AstraParticleEmitter *p_emitter, double p_delta) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	AstraParticleSoABuffer &soa = p_emitter->particles;
	const AstraParticleArchetypeDesc &d = p_emitter->desc;
	const float dt = float(p_delta);

	const bool use_plane_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PLANE) != 0;
	const bool use_physx_collide = (d.behavior_mask & ASTRA_BEHAVIOR_COLLIDE_PHYSX) != 0 && physics_space_rid_u64 != 0;
	const bool sub_on_death = (d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_DEATH) != 0 && d.sub_emitter_on_death_id != 0;
	const bool sub_on_collide = (d.behavior_mask & ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE) != 0 && d.sub_emitter_on_collide_id != 0;
	const bool color_over_life = (d.behavior_mask & ASTRA_BEHAVIOR_COLOR_OVER_LIFE) != 0;
	const bool size_over_life = (d.behavior_mask & ASTRA_BEHAVIOR_SIZE_OVER_LIFE) != 0;

	uint32_t i = 0;
	while (i < soa.count) {
		soa.age[i] += dt;
		if (soa.age[i] >= soa.lifetime[i]) {
			if (sub_on_death) {
				p_emitter->pending_sub_spawns_death.push_back(soa.pos[i]);
			}
			AstraParticleEvent ev;
			ev.type = ASTRA_EVENT_DEATH;
			ev.emitter_id = p_emitter->id;
			ev.position = soa.pos[i];
			ev.velocity = soa.vel[i];
			ev.color = soa.color[i];
			p_emitter->pending_events.push_back(ev);
			soa.swap_remove(i);
			continue;
		}

		soa.prev_pos[i] = soa.pos[i];
		soa.pos[i] += soa.vel[i] * dt;

#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
		if (use_physx_collide) {
			Vector3 seg = soa.pos[i] - soa.prev_pos[i];
			float seg_len = seg.length();
			if (seg_len > 1e-4f) {
				AstraRayQuery q = {};
				q.origin = { (float)soa.prev_pos[i].x, (float)soa.prev_pos[i].y, (float)soa.prev_pos[i].z };
				Vector3 dir = seg / seg_len;
				q.direction = { (float)dir.x, (float)dir.y, (float)dir.z };
				q.max_distance = seg_len;
				q.collision_mask = 0xFFFFFFFFu;
				AstraRayHitResult hit = {};
				if (astra_physx_raycast_batch(physics_space_rid_u64, &q, &hit, 1) > 0 && hit.flags != 0) {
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
						soa.swap_remove(i);
						continue;
					} else if (d.collision_action == ASTRA_COLLIDE_STICK) {
						soa.vel[i] = Vector3();
					} else if (d.collision_action == ASTRA_COLLIDE_BOUNCE) {
						float vn = soa.vel[i].dot(nrm);
						if (vn < 0.0f) {
							Vector3 v_n = nrm * vn;
							Vector3 v_t = soa.vel[i] - v_n;
							soa.vel[i] = v_t * (1.0f - d.collision_friction) - v_n * d.collision_bounce;
						}
					}
				}
			}
		}
#endif

		if (use_plane_collide && soa.pos[i].y <= d.collision_plane_y) {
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
				soa.swap_remove(i);
				continue;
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

		const float t = CLAMP(soa.age[i] / soa.lifetime[i], 0.0f, 1.0f);
		if (d.use_luts) {
			const float fidx = t * 15.0f;
			const uint32_t i0 = MIN(15u, uint32_t(fidx));
			const uint32_t i1 = MIN(15u, i0 + 1u);
			const float frac = fidx - float(i0);
			if (color_over_life) {
				soa.color[i] = d.color_lut[i0].lerp(d.color_lut[i1], frac);
			}
			if (size_over_life) {
				soa.size[i] = d.size_start * Math::lerp(d.size_lut[i0], d.size_lut[i1], frac);
			}
		} else {
			if (color_over_life) {
				soa.color[i] = d.color_start.lerp(d.color_end, t);
			}
			if (size_over_life) {
				soa.size[i] = Math::lerp(d.size_start, d.size_end, t);
			}
		}
		i++;
	}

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
		PackedVector3Array verts;
		PackedColorArray cols;
		PackedVector2Array uvs;
		verts.resize(int64_t(n) * 2);
		cols.resize(int64_t(n) * 2);
		uvs.resize(int64_t(n) * 2);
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
	}

	// multimesh_set_buffer requires buffer.size() == instances * 16 exactly, where
	// instances is the allocation (not the live particle count). Writing n*16 was
	// rejected by the renderer every frame once n != capacity.
	const int mm_instances = rs->multimesh_get_instance_count(p_emitter->multimesh_rid);
	rs->multimesh_set_visible_instances(p_emitter->multimesh_rid, MIN(int(n), mm_instances));
	if (n > 0 && mm_instances > 0 && int(n) <= mm_instances) {
		// 12 floats transform + 4 floats color = 16 floats per instance.
		PackedFloat32Array buf;
		buf.resize(int64_t(mm_instances) * 16);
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
		rs->multimesh_set_buffer(p_emitter->multimesh_rid, buf);
	}
	p_emitter->render_us = double(Time::get_singleton()->get_ticks_usec() - t0);
}

void AstraParticlesEcsWorld::_step_emitter(AstraParticleEmitter *p_emitter, double p_delta, bool p_solo_active) {
	p_emitter->pending_events.clear();
	p_emitter->pending_sub_spawns_death.clear();
	p_emitter->pending_sub_spawns_collide.clear();

	if (!p_emitter->active || p_emitter->muted || (p_solo_active && !p_emitter->solo)) {
		p_emitter->culled = true;
		p_emitter->spawn_us = 0.0;
		p_emitter->force_us = 0.0;
		p_emitter->collide_us = 0.0;
		p_emitter->render_us = 0.0;
		return;
	}
	if (has_camera_context) {
		const float dist = p_emitter->world_transform.origin.distance_to(camera_position);
		if (dist > 250.0f) {
			p_emitter->significance_tier = 4; // Culled
			p_emitter->culled = true;
			return;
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

	if (!p_emitter->paused) {
		const float tier_mul = _quality_budget_multiplier(global_quality_tier) * global_quality_scale;
		const uint32_t budget_cap = CLAMP(uint32_t(float(p_emitter->desc.max_particles) * tier_mul), 1u, p_emitter->desc.max_particles);
		_stage_spawn(p_emitter, p_delta, budget_cap);
		_stage_forces(p_emitter, p_delta);
		_stage_integrate_collide(p_emitter, p_delta);
	}
}

void AstraParticlesEcsWorld::_worker_step_callback(void *p_userdata, uint32_t p_index) {
	WorkerContext *ctx = static_cast<WorkerContext *>(p_userdata);
	AstraParticleEmitter *em = ctx->world->emitters[p_index];
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	ctx->world->_step_emitter(em, ctx->delta, ctx->solo_active);
	em->sim_us = OS::get_singleton()->get_ticks_usec() - t0;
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
