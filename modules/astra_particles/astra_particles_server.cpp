#include "astra_particles_server.h"

#include "core/io/json.h"
#include "core/object/class_db.h"

AstraParticlesServer *AstraParticlesServer::singleton = nullptr;

AstraParticlesServer::AstraParticlesServer() {
	singleton = this;
}

AstraParticlesServer::~AstraParticlesServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

AstraParticleArchetypeDesc AstraParticlesServer::dict_to_desc(const Dictionary &p_config, const AstraParticleArchetypeDesc &p_base) {
	AstraParticleArchetypeDesc d = p_base;
	if (p_config.has("name")) {
		d.name = StringName(p_config["name"]);
	}
	if (p_config.has("max_particles")) {
		d.max_particles = uint32_t(MAX(16, int(p_config["max_particles"])));
	}
	if (p_config.has("behavior_mask")) {
		d.behavior_mask = uint32_t(int64_t(p_config["behavior_mask"]));
	}
	if (p_config.has("shape")) {
		d.shape = AstraParticleEmitterShape(int(p_config["shape"]));
	}
	if (p_config.has("shape_extents")) {
		d.shape_extents = p_config["shape_extents"];
	}
	if (p_config.has("cone_angle_rad")) {
		d.cone_angle_rad = float(p_config["cone_angle_rad"]);
	}
	if (p_config.has("emission_rate")) {
		d.emission_rate = float(p_config["emission_rate"]);
	}
	if (p_config.has("emission_per_meter")) {
		d.emission_per_meter = float(p_config["emission_per_meter"]);
	}
	if (p_config.has("burst_count")) {
		d.burst_count = uint32_t(MAX(0, int(p_config["burst_count"])));
	}
	if (p_config.has("lifetime_min")) {
		d.lifetime_min = float(p_config["lifetime_min"]);
	}
	if (p_config.has("lifetime_max")) {
		d.lifetime_max = float(p_config["lifetime_max"]);
	}
	if (p_config.has("speed_min")) {
		d.speed_min = float(p_config["speed_min"]);
	}
	if (p_config.has("speed_max")) {
		d.speed_max = float(p_config["speed_max"]);
	}
	if (p_config.has("initial_direction")) {
		d.initial_direction = p_config["initial_direction"];
	}
	if (p_config.has("size_start")) {
		d.size_start = float(p_config["size_start"]);
	}
	if (p_config.has("size_end")) {
		d.size_end = float(p_config["size_end"]);
	}
	if (p_config.has("color_start")) {
		d.color_start = p_config["color_start"];
	}
	if (p_config.has("color_end")) {
		d.color_end = p_config["color_end"];
	}
	if (p_config.has("gravity")) {
		d.gravity = p_config["gravity"];
	}
	if (p_config.has("gravity_scale")) {
		d.gravity_scale = float(p_config["gravity_scale"]);
	}
	if (p_config.has("wind_scale")) {
		d.wind_scale = float(p_config["wind_scale"]);
	}
	if (p_config.has("drag")) {
		d.drag = float(p_config["drag"]);
	}
	if (p_config.has("turbulence_strength")) {
		d.turbulence_strength = float(p_config["turbulence_strength"]);
	}
	if (p_config.has("turbulence_frequency")) {
		d.turbulence_frequency = float(p_config["turbulence_frequency"]);
	}
	if (p_config.has("vortex_axis")) {
		d.vortex_axis = p_config["vortex_axis"];
	}
	if (p_config.has("vortex_strength")) {
		d.vortex_strength = float(p_config["vortex_strength"]);
	}
	if (p_config.has("attractor_position")) {
		d.attractor_position = p_config["attractor_position"];
	}
	if (p_config.has("attractor_strength")) {
		d.attractor_strength = float(p_config["attractor_strength"]);
	}
	if (p_config.has("collision_action")) {
		d.collision_action = AstraParticleCollisionAction(int(p_config["collision_action"]));
	}
	if (p_config.has("collision_plane_y")) {
		d.collision_plane_y = float(p_config["collision_plane_y"]);
	}
	if (p_config.has("collision_bounce")) {
		d.collision_bounce = float(p_config["collision_bounce"]);
	}
	if (p_config.has("collision_friction")) {
		d.collision_friction = float(p_config["collision_friction"]);
	}
	if (p_config.has("sub_emitter_on_death_id")) {
		d.sub_emitter_on_death_id = uint32_t(MAX(0, int(p_config["sub_emitter_on_death_id"])));
	}
	if (p_config.has("sub_emitter_on_collide_id")) {
		d.sub_emitter_on_collide_id = uint32_t(MAX(0, int(p_config["sub_emitter_on_collide_id"])));
	}
	if (p_config.has("sub_emitter_burst_count")) {
		d.sub_emitter_burst_count = uint32_t(MAX(1, int(p_config["sub_emitter_burst_count"])));
	}
	if (p_config.has("render_mode")) {
		d.render_mode = AstraParticleRenderMode(int(p_config["render_mode"]));
	}
	if (p_config.has("gpu_preferred")) {
		d.gpu_preferred = bool(p_config["gpu_preferred"]);
	}
	return d;
}

uint32_t AstraParticlesServer::create_emitter(const Dictionary &p_config) {
	return ecs_world.create_emitter(dict_to_desc(p_config));
}

bool AstraParticlesServer::destroy_emitter(uint32_t p_id) {
	return ecs_world.destroy_emitter(p_id);
}

bool AstraParticlesServer::set_emitter_transform(uint32_t p_id, const Transform3D &p_xform, RID p_scenario) {
	return ecs_world.set_emitter_transform(p_id, p_xform, p_scenario);
}

bool AstraParticlesServer::set_emitter_active(uint32_t p_id, bool p_active) {
	return ecs_world.set_emitter_active(p_id, p_active);
}

bool AstraParticlesServer::set_emitter_paused(uint32_t p_id, bool p_paused) {
	return ecs_world.set_emitter_paused(p_id, p_paused);
}

bool AstraParticlesServer::set_emitter_muted(uint32_t p_id, bool p_muted) {
	return ecs_world.set_emitter_muted(p_id, p_muted);
}

bool AstraParticlesServer::set_emitter_solo(uint32_t p_id, bool p_solo) {
	return ecs_world.set_emitter_solo(p_id, p_solo);
}

bool AstraParticlesServer::update_emitter_config(uint32_t p_id, const Dictionary &p_config) {
	AstraParticleEmitter *em = ecs_world.get_emitter(p_id);
	if (!em) {
		return false;
	}
	return ecs_world.set_emitter_desc(p_id, dict_to_desc(p_config, em->desc));
}

bool AstraParticlesServer::emit_burst(uint32_t p_id, uint32_t p_count) {
	return ecs_world.emit_burst(p_id, p_count);
}

bool AstraParticlesServer::clear_emitter(uint32_t p_id) {
	return ecs_world.clear_emitter(p_id);
}

void AstraParticlesServer::step_simulation(double p_delta) {
	ecs_world.step(p_delta);
}

uint32_t AstraParticlesServer::render_gpu_indirect(RID p_framebuffer, const Transform3D &p_cam_xform, const Projection &p_view_proj) {
	return ecs_world.get_gpu_backend().render_all_indirect(p_framebuffer, p_cam_xform, p_view_proj, uint32_t(ecs_world.get_global_quality_tier()));
}

void AstraParticlesServer::set_global_quality_tier(int p_tier) {
	ecs_world.set_global_quality_tier(AstraParticleQualityTier(CLAMP(p_tier, 0, 3)));
}

int AstraParticlesServer::get_global_quality_tier() const {
	return int(ecs_world.get_global_quality_tier());
}

void AstraParticlesServer::set_global_quality_scale(float p_scale) {
	ecs_world.set_global_quality_scale(p_scale);
}

float AstraParticlesServer::get_global_quality_scale() const {
	return ecs_world.get_global_quality_scale();
}

void AstraParticlesServer::set_global_wind(const Vector3 &p_wind) {
	ecs_world.set_global_wind(p_wind);
}

Vector3 AstraParticlesServer::get_global_wind() const {
	return ecs_world.get_global_wind();
}

void AstraParticlesServer::set_headless_render_disabled(bool p_disabled) {
	ecs_world.set_headless_render_disabled(p_disabled);
}

void AstraParticlesServer::set_physics_space_rid(RID p_space) {
	ecs_world.set_physics_space_rid(p_space.get_id());
}

void AstraParticlesServer::set_camera_position(const Vector3 &p_pos, bool p_enabled) {
	ecs_world.set_camera_position(p_pos, p_enabled);
}

void AstraParticlesServer::set_particle_blocks_enabled(bool p_enabled) {
	ecs_world.set_particle_blocks_enabled(p_enabled);
}

bool AstraParticlesServer::is_particle_blocks_enabled() const {
	return ecs_world.is_particle_blocks_enabled();
}

Dictionary AstraParticlesServer::get_telemetry() const {
	const AstraParticleTelemetry t = ecs_world.get_telemetry();
	Dictionary d;
	d["active_emitters"] = t.active_emitters;
	d["active_particles"] = t.active_particles;
	d["total_capacity"] = t.total_capacity;
	d["culled_emitters"] = t.culled_emitters;
	d["gpu_emitters"] = t.gpu_emitters;
	d["collision_events"] = t.collision_events;
	d["sub_emitter_spawns"] = t.sub_emitter_spawns;
	d["quality_tier"] = t.quality_tier;
	d["cpu_sim_us"] = t.cpu_sim_us;
	d["gpu_sim_us"] = t.gpu_sim_us;
	d["spawn_us"] = t.spawn_us;
	d["force_us"] = t.force_us;
	d["collide_us"] = t.collide_us;
	d["render_sync_us"] = t.render_sync_us;
	d["memory_bytes"] = t.memory_bytes;
	return d;
}

PackedInt32Array AstraParticlesServer::get_emitter_ids() const {
	LocalVector<uint32_t> ids;
	ecs_world.get_emitter_ids(ids);
	PackedInt32Array arr;
	arr.resize(int(ids.size()));
	for (uint32_t i = 0; i < ids.size(); ++i) {
		arr.set(int(i), int32_t(ids[i]));
	}
	return arr;
}

Dictionary AstraParticlesServer::get_emitter_audit(uint32_t p_id) const {
	AstraParticleEmitterAudit a;
	Dictionary d;
	if (!ecs_world.get_emitter_audit(p_id, a)) {
		return d;
	}
	d["emitter_id"] = a.emitter_id;
	d["name"] = a.name;
	d["active_particles"] = a.active_particles;
	d["max_particles"] = a.max_particles;
	d["behavior_mask"] = a.behavior_mask;
	d["render_mode"] = a.render_mode;
	d["significance_tier"] = a.significance_tier;
	d["active"] = a.active;
	d["paused"] = a.paused;
	d["muted"] = a.muted;
	d["solo"] = a.solo;
	d["culled"] = a.culled;
	d["gpu_active"] = a.gpu_active;
	d["spawn_us"] = a.spawn_us;
	d["force_us"] = a.force_us;
	d["collide_us"] = a.collide_us;
	d["render_us"] = a.render_us;
	d["total_us"] = a.total_us;
	d["memory_bytes"] = a.memory_bytes;
	d["multimesh_buffer_bytes"] = a.multimesh_buffer_bytes;
	d["multimesh_set_buffer_calls_last_frame"] = a.multimesh_set_buffer_calls_last_frame;
	d["ribbon_buffer_bytes"] = a.ribbon_buffer_bytes;
	d["ribbon_uploads_last_frame"] = a.ribbon_uploads_last_frame;
	return d;
}

TypedArray<Dictionary> AstraParticlesServer::get_all_emitter_audits() const {
	LocalVector<uint32_t> ids;
	ecs_world.get_emitter_ids(ids);
	TypedArray<Dictionary> out;
	for (uint32_t i = 0; i < ids.size(); ++i) {
		Dictionary d = get_emitter_audit(ids[i]);
		if (!d.is_empty()) {
			out.push_back(d);
		}
	}
	return out;
}

// Shared by the three timing readers so that every output carries the same keys.
static Dictionary _make_timing_dict(const AstraParticleEmitterTiming &p_timing) {
	Dictionary d;
	d["id"] = p_timing.emitter_id;
	d["particles"] = p_timing.particles;
	d["last_step_us"] = p_timing.last_step_us;
	d["avg_step_us"] = p_timing.avg_step_us;
	d["last_render_us"] = p_timing.last_render_us;
	d["avg_render_us"] = p_timing.avg_render_us;
	return d;
}

Dictionary AstraParticlesServer::get_emitter_timing(uint32_t p_id) const {
	AstraParticleEmitterTiming timing;
	Dictionary d;
	if (!ecs_world.get_emitter_timing(p_id, timing)) {
		return d; // Unknown emitter id, reported like get_emitter_audit: an empty Dictionary.
	}
	return _make_timing_dict(timing);
}

TypedArray<Dictionary> AstraParticlesServer::get_all_emitter_timings() const {
	LocalVector<uint32_t> ids;
	ecs_world.get_emitter_ids(ids);
	TypedArray<Dictionary> out;
	for (uint32_t i = 0; i < ids.size(); ++i) {
		AstraParticleEmitterTiming timing;
		if (ecs_world.get_emitter_timing(ids[i], timing)) {
			out.push_back(_make_timing_dict(timing));
		}
	}
	return out;
}

String AstraParticlesServer::get_all_emitter_timings_json() const {
	// The same records as get_all_emitter_timings(), for callers that cannot read Godot Variants.
	const Array timings = get_all_emitter_timings();
	return JSON::stringify(timings);
}

uint32_t AstraParticlesServer::drain_events_typed(AstraParticleEvent *p_out, uint32_t p_max_events) {
	return ecs_world.poll_events(p_out, p_max_events);
}

TypedArray<Dictionary> AstraParticlesServer::poll_events(int p_max_events) {
	const uint32_t cap = uint32_t(CLAMP(p_max_events, 1, 1024));
	if (event_scratch.size() < int64_t(cap)) {
		event_scratch.resize(cap);
	}
	const uint32_t count = ecs_world.poll_events(event_scratch.ptr(), cap);
	TypedArray<Dictionary> out;
	for (uint32_t i = 0; i < count; ++i) {
		Dictionary d;
		d["type"] = int(event_scratch[i].type);
		d["emitter_id"] = event_scratch[i].emitter_id;
		d["position"] = event_scratch[i].position;
		d["velocity"] = event_scratch[i].velocity;
		d["normal"] = event_scratch[i].normal;
		d["color"] = event_scratch[i].color;
		out.push_back(d);
	}
	return out;
}

void AstraParticlesServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("create_emitter", "config"), &AstraParticlesServer::create_emitter);
	ClassDB::bind_method(D_METHOD("destroy_emitter", "id"), &AstraParticlesServer::destroy_emitter);
	ClassDB::bind_method(D_METHOD("set_emitter_transform", "id", "transform", "scenario"), &AstraParticlesServer::set_emitter_transform, DEFVAL(RID()));
	ClassDB::bind_method(D_METHOD("set_emitter_active", "id", "active"), &AstraParticlesServer::set_emitter_active);
	ClassDB::bind_method(D_METHOD("set_emitter_paused", "id", "paused"), &AstraParticlesServer::set_emitter_paused);
	ClassDB::bind_method(D_METHOD("set_emitter_muted", "id", "muted"), &AstraParticlesServer::set_emitter_muted);
	ClassDB::bind_method(D_METHOD("set_emitter_solo", "id", "solo"), &AstraParticlesServer::set_emitter_solo);
	ClassDB::bind_method(D_METHOD("update_emitter_config", "id", "config"), &AstraParticlesServer::update_emitter_config);
	ClassDB::bind_method(D_METHOD("emit_burst", "id", "count"), &AstraParticlesServer::emit_burst);
	ClassDB::bind_method(D_METHOD("clear_emitter", "id"), &AstraParticlesServer::clear_emitter);
	ClassDB::bind_method(D_METHOD("step_simulation", "delta"), &AstraParticlesServer::step_simulation);

	ClassDB::bind_method(D_METHOD("set_global_quality_tier", "tier"), &AstraParticlesServer::set_global_quality_tier);
	ClassDB::bind_method(D_METHOD("get_global_quality_tier"), &AstraParticlesServer::get_global_quality_tier);
	ClassDB::bind_method(D_METHOD("set_global_quality_scale", "scale"), &AstraParticlesServer::set_global_quality_scale);
	ClassDB::bind_method(D_METHOD("get_global_quality_scale"), &AstraParticlesServer::get_global_quality_scale);
	ClassDB::bind_method(D_METHOD("set_global_wind", "wind"), &AstraParticlesServer::set_global_wind);
	ClassDB::bind_method(D_METHOD("get_global_wind"), &AstraParticlesServer::get_global_wind);
	ClassDB::bind_method(D_METHOD("set_headless_render_disabled", "disabled"), &AstraParticlesServer::set_headless_render_disabled);
	ClassDB::bind_method(D_METHOD("set_physics_space_rid", "space"), &AstraParticlesServer::set_physics_space_rid);
	ClassDB::bind_method(D_METHOD("set_camera_position", "position", "enabled"), &AstraParticlesServer::set_camera_position, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("set_particle_blocks_enabled", "enabled"), &AstraParticlesServer::set_particle_blocks_enabled);
	ClassDB::bind_method(D_METHOD("is_particle_blocks_enabled"), &AstraParticlesServer::is_particle_blocks_enabled);

	ClassDB::bind_method(D_METHOD("get_telemetry"), &AstraParticlesServer::get_telemetry);
	ClassDB::bind_method(D_METHOD("get_emitter_ids"), &AstraParticlesServer::get_emitter_ids);
	ClassDB::bind_method(D_METHOD("get_emitter_audit", "id"), &AstraParticlesServer::get_emitter_audit);
	ClassDB::bind_method(D_METHOD("get_all_emitter_audits"), &AstraParticlesServer::get_all_emitter_audits);
	ClassDB::bind_method(D_METHOD("get_emitter_timing", "id"), &AstraParticlesServer::get_emitter_timing);
	ClassDB::bind_method(D_METHOD("get_all_emitter_timings"), &AstraParticlesServer::get_all_emitter_timings);
	ClassDB::bind_method(D_METHOD("get_all_emitter_timings_json"), &AstraParticlesServer::get_all_emitter_timings_json);
	ClassDB::bind_method(D_METHOD("poll_events", "max_events"), &AstraParticlesServer::poll_events, DEFVAL(64));
}
