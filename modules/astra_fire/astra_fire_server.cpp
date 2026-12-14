#include "astra_fire_server.h"

#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/os/time.h"
#include "modules/astra_core/astra_gravity_server.h"
#include "modules/astra_particles/astra_particles_server.h"
#include "modules/astra_particles/astra_particles_types.h"
#include "modules/weather/wind/wind_server.h"

AstraFireServer *AstraFireServer::singleton = nullptr;

AstraFireServer::AstraFireServer() {
	singleton = this;
	spatial_hash.instantiate();
}

AstraFireServer::~AstraFireServer() {
	if (AstraParticlesServer *ps = AstraParticlesServer::get_singleton()) {
		for (uint32_t i = 0; i < cells.count; ++i) {
			if (cells.particle_emitter_id[i] != 0) {
				ps->destroy_emitter(cells.particle_emitter_id[i]);
			}
			if (cells.steam_emitter_id[i] != 0) {
				ps->destroy_emitter(cells.steam_emitter_id[i]);
			}
		}
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

Vector3 AstraFireServer::_sample_gravity(const Vector3 &p_pos) const {
	if (use_gravity_server && AstraGravityServer::get_singleton()) {
		return AstraGravityServer::get_singleton()->get_gravity(p_pos);
	}
	return override_gravity;
}

Vector3 AstraFireServer::_sample_wind(const Vector3 &p_pos) const {
	if (use_wind_server && WindServer::get_singleton()) {
		return WindServer::get_singleton()->sample(p_pos);
	}
	return override_wind;
}

void AstraFireServer::_ensure_cell_emitters(uint32_t p_idx) {
	if (!spawn_visual_emitters || cells.particle_emitter_id[p_idx] != 0) {
		return;
	}
	AstraParticlesServer *ps = AstraParticlesServer::get_singleton();
	if (!ps) {
		return;
	}
	Dictionary flame_cfg;
	flame_cfg["name"] = StringName(String(cells.name[p_idx]) + "_flame");
	flame_cfg["max_particles"] = 256;
	flame_cfg["behavior_mask"] = int64_t(
			ASTRA_BEHAVIOR_SPAWN_RATE |
			ASTRA_BEHAVIOR_FORCE_GRAVITY |
			ASTRA_BEHAVIOR_FORCE_WIND |
			ASTRA_BEHAVIOR_FORCE_TURBULENCE |
			ASTRA_BEHAVIOR_COLOR_OVER_LIFE |
			ASTRA_BEHAVIOR_SIZE_OVER_LIFE);
	flame_cfg["shape"] = int(ASTRA_SHAPE_SPHERE);
	flame_cfg["shape_extents"] = Vector3(cells.radius[p_idx] * 0.5f, 0.25f, cells.radius[p_idx] * 0.5f);
	flame_cfg["emission_rate"] = 0.0f;
	flame_cfg["gravity_scale"] = -0.35f; // buoyant flames
	flame_cfg["sample_wind_server"] = use_wind_server;
	flame_cfg["sample_gravity_server"] = use_gravity_server;
	uint32_t eid = ps->create_emitter(flame_cfg);
	ps->set_emitter_transform(eid, Transform3D(Basis(), cells.position[p_idx]));
	ps->set_emitter_active(eid, false);
	cells.particle_emitter_id[p_idx] = eid;
}

void AstraFireServer::_sync_cell_emitters(uint32_t p_idx) {
	AstraParticlesServer *ps = AstraParticlesServer::get_singleton();
	if (!ps || cells.particle_emitter_id[p_idx] == 0) {
		return;
	}
	const bool burning = (cells.state[p_idx] == ASTRA_FIRE_BURNING || cells.state[p_idx] == ASTRA_FIRE_SMOLDERING);
	ps->set_emitter_active(cells.particle_emitter_id[p_idx], burning);
	if (burning) {
		const float fuel_ratio = cells.max_fuel[p_idx] > 0.0f ? CLAMP(cells.fuel[p_idx] / cells.max_fuel[p_idx], 0.1f, 1.0f) : 0.0f;
		Dictionary upd;
		upd["emission_rate"] = (cells.state[p_idx] == ASTRA_FIRE_BURNING ? 65.0f : 15.0f) * fuel_ratio;
		ps->update_emitter_config(cells.particle_emitter_id[p_idx], upd);
	}
}

void AstraFireServer::_ensure_spatial_hash() const {
	if (!spatial_hash_dirty) {
		return;
	}
	const_cast<AstraFireServer *>(this)->spatial_hash_dirty = false;
	spatial_hash->clear();
	for (uint32_t i = 0; i < cells.count; ++i) {
		spatial_hash->insert(int(cells.id[i]), cells.position[i].x, cells.position[i].y, cells.position[i].z, cells.radius[i], FIRE_LAYER_FLAMMABLE);
	}
}

uint32_t AstraFireServer::register_cell(const AstraFireCellDesc &p_desc) {
	const uint32_t id = next_cell_id++;
	const uint32_t idx = cells.count++;

	cells.id.push_back(id);
	cells.name.push_back(p_desc.name);
	cells.position.push_back(p_desc.position);
	cells.radius.push_back(MAX(0.1f, p_desc.radius));
	cells.temperature.push_back(p_desc.start_lit ? MAX(p_desc.ignition_temp + 80.0f, p_desc.ambient_temp) : p_desc.ambient_temp);
	cells.ignition_temp.push_back(MAX(50.0f, p_desc.ignition_temp));
	cells.ambient_temp.push_back(p_desc.ambient_temp);
	cells.fuel.push_back(MAX(0.0f, p_desc.fuel));
	cells.max_fuel.push_back(MAX(0.01f, p_desc.fuel));
	cells.moisture.push_back(CLAMP(p_desc.moisture, 0.0f, 1.0f));
	cells.burn_rate.push_back(MAX(0.1f, p_desc.burn_rate));
	cells.conductivity.push_back(CLAMP(p_desc.conductivity, 0.0f, 2.0f));
	cells.heat_output.push_back(MAX(0.0f, p_desc.heat_output));
	cells.state.push_back(p_desc.start_lit ? ASTRA_FIRE_BURNING : ASTRA_FIRE_UNLIT);
	cells.particle_emitter_id.push_back(0);
	cells.steam_emitter_id.push_back(0);

	id_to_index[id] = idx;
	spatial_hash_dirty = true;
	if (p_desc.start_lit) {
		_ensure_cell_emitters(idx);
		_sync_cell_emitters(idx);
	}
	return id;
}

uint32_t AstraFireServer::register_cell_dict(const Dictionary &p_config) {
	AstraFireCellDesc d;
	if (p_config.has("name")) d.name = StringName(p_config["name"]);
	if (p_config.has("position")) d.position = p_config["position"];
	if (p_config.has("radius")) d.radius = float(p_config["radius"]);
	if (p_config.has("ignition_temp")) d.ignition_temp = float(p_config["ignition_temp"]);
	if (p_config.has("ambient_temp")) d.ambient_temp = float(p_config["ambient_temp"]);
	if (p_config.has("fuel")) d.fuel = float(p_config["fuel"]);
	if (p_config.has("moisture")) d.moisture = float(p_config["moisture"]);
	if (p_config.has("burn_rate")) d.burn_rate = float(p_config["burn_rate"]);
	if (p_config.has("conductivity")) d.conductivity = float(p_config["conductivity"]);
	if (p_config.has("heat_output")) d.heat_output = float(p_config["heat_output"]);
	if (p_config.has("start_lit")) d.start_lit = bool(p_config["start_lit"]);
	return register_cell(d);
}

bool AstraFireServer::unregister_cell(uint32_t p_id) {
	HashMap<uint32_t, uint32_t>::Iterator it = id_to_index.find(p_id);
	if (!it) {
		return false;
	}
	const uint32_t idx = it->value;
	if (AstraParticlesServer *ps = AstraParticlesServer::get_singleton()) {
		if (cells.particle_emitter_id[idx] != 0) ps->destroy_emitter(cells.particle_emitter_id[idx]);
		if (cells.steam_emitter_id[idx] != 0) ps->destroy_emitter(cells.steam_emitter_id[idx]);
	}
	spatial_hash_dirty = true;

	const uint32_t last = cells.count - 1;
	if (idx != last) {
		cells.id[idx] = cells.id[last];
		cells.name[idx] = cells.name[last];
		cells.position[idx] = cells.position[last];
		cells.radius[idx] = cells.radius[last];
		cells.temperature[idx] = cells.temperature[last];
		cells.ignition_temp[idx] = cells.ignition_temp[last];
		cells.ambient_temp[idx] = cells.ambient_temp[last];
		cells.fuel[idx] = cells.fuel[last];
		cells.max_fuel[idx] = cells.max_fuel[last];
		cells.moisture[idx] = cells.moisture[last];
		cells.burn_rate[idx] = cells.burn_rate[last];
		cells.conductivity[idx] = cells.conductivity[last];
		cells.heat_output[idx] = cells.heat_output[last];
		cells.state[idx] = cells.state[last];
		cells.particle_emitter_id[idx] = cells.particle_emitter_id[last];
		cells.steam_emitter_id[idx] = cells.steam_emitter_id[last];
		id_to_index[cells.id[idx]] = idx;
	}
	cells.count--;
	cells.id.resize(cells.count);
	cells.name.resize(cells.count);
	cells.position.resize(cells.count);
	cells.radius.resize(cells.count);
	cells.temperature.resize(cells.count);
	cells.ignition_temp.resize(cells.count);
	cells.ambient_temp.resize(cells.count);
	cells.fuel.resize(cells.count);
	cells.max_fuel.resize(cells.count);
	cells.moisture.resize(cells.count);
	cells.burn_rate.resize(cells.count);
	cells.conductivity.resize(cells.count);
	cells.heat_output.resize(cells.count);
	cells.state.resize(cells.count);
	cells.particle_emitter_id.resize(cells.count);
	cells.steam_emitter_id.resize(cells.count);

	id_to_index.erase(p_id);
	return true;
}

bool AstraFireServer::set_cell_position(uint32_t p_id, const Vector3 &p_pos) {
	HashMap<uint32_t, uint32_t>::Iterator it = id_to_index.find(p_id);
	if (!it) {
		return false;
	}
	const uint32_t idx = it->value;
	cells.position[idx] = p_pos;
	spatial_hash_dirty = true;
	if (AstraParticlesServer *ps = AstraParticlesServer::get_singleton()) {
		if (cells.particle_emitter_id[idx] != 0) {
			ps->set_emitter_transform(cells.particle_emitter_id[idx], Transform3D(Basis(), p_pos));
		}
	}
	return true;
}

bool AstraFireServer::ignite_cell(uint32_t p_id, float p_heat_boost) {
	HashMap<uint32_t, uint32_t>::Iterator it = id_to_index.find(p_id);
	if (!it) {
		return false;
	}
	const uint32_t idx = it->value;
	if (cells.fuel[idx] <= 0.0f) {
		return false;
	}
	cells.temperature[idx] = MAX(cells.temperature[idx] + p_heat_boost, cells.ignition_temp[idx] + 40.0f);
	cells.moisture[idx] = 0.0f;
	cells.state[idx] = ASTRA_FIRE_BURNING;
	_ensure_cell_emitters(idx);
	_sync_cell_emitters(idx);
	return true;
}

uint32_t AstraFireServer::ignite_radius(const Vector3 &p_center, float p_radius, float p_heat_boost) {
	_ensure_spatial_hash();
	PackedInt32Array hits = spatial_hash->query_radius(p_center.x, p_center.y, p_center.z, p_radius, FIRE_LAYER_FLAMMABLE);
	uint32_t ignited = 0;
	for (int i = 0; i < hits.size(); ++i) {
		if (ignite_cell(uint32_t(hits[i]), p_heat_boost)) {
			ignited++;
		}
	}
	return ignited;
}

uint32_t AstraFireServer::extinguish_radius(const Vector3 &p_center, float p_radius, float p_cooling, float p_moisture_add) {
	_ensure_spatial_hash();
	PackedInt32Array hits = spatial_hash->query_radius(p_center.x, p_center.y, p_center.z, p_radius, FIRE_LAYER_FLAMMABLE);
	uint32_t ext = 0;
	for (int i = 0; i < hits.size(); ++i) {
		HashMap<uint32_t, uint32_t>::Iterator it = id_to_index.find(uint32_t(hits[i]));
		if (!it) continue;
		const uint32_t idx = it->value;
		cells.temperature[idx] = MAX(cells.ambient_temp[idx], cells.temperature[idx] - p_cooling);
		cells.moisture[idx] = CLAMP(cells.moisture[idx] + p_moisture_add, 0.0f, 1.0f);
		if (cells.state[idx] == ASTRA_FIRE_BURNING || cells.state[idx] == ASTRA_FIRE_SMOLDERING || cells.state[idx] == ASTRA_FIRE_HEATING) {
			cells.state[idx] = ASTRA_FIRE_EXTINGUISHED;
			_sync_cell_emitters(idx);
			ext++;
		}
	}
	return ext;
}

uint32_t AstraFireServer::process_fluid_particles(const PackedVector3Array &p_positions, int p_fluid_kind, float p_interaction_radius) {
	if (p_positions.is_empty() || cells.count == 0) {
		return 0u;
	}
	_ensure_spatial_hash();
	uint32_t affected = 0;
	const int step_stride = p_positions.size() > 256 ? (p_positions.size() / 256) : 1;

	for (int i = 0; i < p_positions.size(); i += step_stride) {
		const Vector3 &fp = p_positions[i];
		if (p_fluid_kind == int(ASTRA_FLUID_WATER)) {
			uint32_t ext = extinguish_radius(fp, p_interaction_radius, 300.0f, 0.5f);
			if (ext > 0) {
				affected += ext;
				pending_fluid_extinguishes += ext;
			}
		} else if (p_fluid_kind == int(ASTRA_FLUID_FUEL)) {
			PackedInt32Array hits = spatial_hash->query_radius(fp.x, fp.y, fp.z, p_interaction_radius, FIRE_LAYER_FLAMMABLE);
			bool near_fire = false;
			for (int h = 0; h < hits.size(); ++h) {
				HashMap<uint32_t, uint32_t>::Iterator it = id_to_index.find(uint32_t(hits[h]));
				if (it && cells.state[it->value] == ASTRA_FIRE_BURNING) {
					near_fire = true;
					break;
				}
			}
			if (near_fire) {
				// Fuel particle carries fire downhill along gravity to nearby unlit cells.
				Vector3 grav = _sample_gravity(fp);
				Vector3 down_dir = grav.length_squared() > 0.001f ? grav.normalized() : Vector3(0.0f, -1.0f, 0.0f);
				PackedInt32Array targets = spatial_hash->query_cone(fp.x, fp.y, fp.z, down_dir, p_interaction_radius * 2.5f, 0.25f, FIRE_LAYER_FLAMMABLE);
				for (int t = 0; t < targets.size(); ++t) {
					HashMap<uint32_t, uint32_t>::Iterator it = id_to_index.find(uint32_t(targets[t]));
					if (it && cells.state[it->value] == ASTRA_FIRE_UNLIT && ignite_cell(uint32_t(targets[t]), 300.0f)) {
						affected++;
						pending_fluid_fuel_ignitions++;
					}
				}
			}
		}
	}
	return affected;
}

uint32_t AstraFireServer::process_particle_ember_events() {
	AstraParticlesServer *ps = AstraParticlesServer::get_singleton();
	if (!ps || cells.count == 0) {
		return 0u;
	}
	// The typed drain reads at most 64 events in order, from the caller's own stack buffer: no
	// Dictionary per event. The 64-event cap of one call is preserved: whatever the particles
	// world still holds unread stays queued for the next call and is not dropped.
	AstraParticleEvent evs[64];
	const uint32_t drained = ps->drain_events_typed(evs, 64);
	uint32_t ignited = 0;
	for (uint32_t i = 0; i < drained; ++i) {
		if (evs[i].type == ASTRA_EVENT_COLLIDE) {
			const uint32_t n = ignite_radius(evs[i].position, 1.25f, 180.0f);
			ignited += n;
			pending_ember_ignitions += n;
		}
	}
	return ignited;
}

void AstraFireServer::_step_fixed(double p_dt) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	const float dt = float(p_dt);
	_ensure_spatial_hash();

	process_particle_ember_events();

	// Reuse the server's heat buffer across fixed steps, zeroing it each step as before.
	if (heat_delta.size() < (int64_t)cells.count) {
		heat_delta.resize(cells.count);
	}
	for (uint32_t i = 0; i < cells.count; ++i) {
		heat_delta[i] = 0.0f;
	}

	// 1. Heat propagation (Gravity buoyancy + Wind plume cone + isotropic radiation).
	for (uint32_t i = 0; i < cells.count; ++i) {
		if (cells.state[i] != ASTRA_FIRE_BURNING) {
			continue;
		}
		const Vector3 &pos = cells.position[i];
		const Vector3 grav = _sample_gravity(pos);
		const Vector3 wind = _sample_wind(pos);
		const bool zero_g = grav.length_squared() < 1e-4f;
		const Vector3 up = zero_g ? Vector3() : (-grav.normalized());
		const Vector3 plume = up * buoyancy_weight + wind * wind_weight;

		const float radius_reach = cells.radius[i] + spread_distance;
		PackedInt32Array neighbors;
		if (plume.length_squared() > 0.01f) {
			neighbors = spatial_hash->query_cone(pos.x, pos.y, pos.z, plume.normalized(), radius_reach, spread_cone_cos, FIRE_LAYER_FLAMMABLE);
		} else {
			// Zero-G isotropic fireball spread
			neighbors = spatial_hash->query_radius(pos.x, pos.y, pos.z, radius_reach, FIRE_LAYER_FLAMMABLE);
		}

		for (int n = 0; n < neighbors.size(); ++n) {
			const uint32_t nid = uint32_t(neighbors[n]);
			if (nid == cells.id[i]) continue;
			HashMap<uint32_t, uint32_t>::Iterator it = id_to_index.find(nid);
			if (!it) continue;
			const uint32_t j = it->value;
			if (cells.fuel[j] <= 0.0f) continue;

			const float dist = MAX(0.25f, pos.distance_to(cells.position[j]));
			const float falloff = 1.0f / (1.0f + dist * dist * 0.25f);
			heat_delta[j] += cells.heat_output[i] * cells.conductivity[j] * falloff * dt;
		}
	}

	// 2. Integrate cell temperature, moisture evaporation, fuel burn, and state transitions.
	AstraFireTelemetry telem;
	telem.total_cells = cells.count;
	telem.fluid_extinguish_hits = pending_fluid_extinguishes;
	telem.fluid_fuel_ignitions = pending_fluid_fuel_ignitions;
	telem.ember_ignitions = pending_ember_ignitions;
	pending_fluid_extinguishes = 0;
	pending_fluid_fuel_ignitions = 0;
	pending_ember_ignitions = 0;

	for (uint32_t i = 0; i < cells.count; ++i) {
		cells.temperature[i] += heat_delta[i];

		// Ambient cooling when not actively burning.
		if (cells.state[i] != ASTRA_FIRE_BURNING) {
			cells.temperature[i] = Math::lerp(cells.temperature[i], cells.ambient_temp[i], MIN(1.0f, 0.35f * dt));
		}

		// Moisture evaporation above 100C before ignition can occur.
		if (cells.temperature[i] > 100.0f && cells.moisture[i] > 0.0f) {
			const float evap = MIN(cells.moisture[i], 0.5f * dt);
			cells.moisture[i] -= evap;
			cells.temperature[i] -= evap * 120.0f;
		}

		if (cells.state[i] == ASTRA_FIRE_UNLIT || cells.state[i] == ASTRA_FIRE_HEATING || cells.state[i] == ASTRA_FIRE_EXTINGUISHED) {
			if (cells.fuel[i] > 0.0f && cells.moisture[i] <= 0.05f && cells.temperature[i] >= cells.ignition_temp[i]) {
				cells.state[i] = ASTRA_FIRE_BURNING;
				_ensure_cell_emitters(i);
			} else if (cells.temperature[i] > cells.ambient_temp[i] + 15.0f) {
				cells.state[i] = ASTRA_FIRE_HEATING;
			} else if (cells.state[i] != ASTRA_FIRE_EXTINGUISHED) {
				cells.state[i] = ASTRA_FIRE_UNLIT;
			}
		} else if (cells.state[i] == ASTRA_FIRE_BURNING) {
			cells.fuel[i] = MAX(0.0f, cells.fuel[i] - cells.burn_rate[i] * dt);
			if (cells.fuel[i] <= 0.0f) {
				cells.state[i] = ASTRA_FIRE_SMOLDERING;
			}
		} else if (cells.state[i] == ASTRA_FIRE_SMOLDERING) {
			cells.temperature[i] = Math::lerp(cells.temperature[i], cells.ambient_temp[i], MIN(1.0f, 0.8f * dt));
			if (cells.temperature[i] <= cells.ambient_temp[i] + 10.0f) {
				cells.state[i] = ASTRA_FIRE_EXTINGUISHED;
			}
		}

		_sync_cell_emitters(i);

		switch (cells.state[i]) {
			case ASTRA_FIRE_HEATING: telem.heating_cells++; break;
			case ASTRA_FIRE_BURNING: telem.burning_cells++; break;
			case ASTRA_FIRE_SMOLDERING: telem.smoldering_cells++; break;
			case ASTRA_FIRE_EXTINGUISHED: telem.extinguished_cells++; break;
			default: break;
		}
	}

	telem.step_us = double(Time::get_singleton()->get_ticks_usec() - t0);
	last_telemetry = telem;
}

void AstraFireServer::step(double p_delta) {
	if (p_delta <= 0.0 || cells.count == 0) {
		return;
	}
	const double fixed_dt = 1.0 / fixed_step_hz;
	step_accumulator += MIN(p_delta, 0.25);
	while (step_accumulator >= fixed_dt) {
		step_accumulator -= fixed_dt;
		_step_fixed(fixed_dt);
	}
}

void AstraFireServer::step_immediate(double p_dt) {
	_step_fixed(p_dt);
}

Dictionary AstraFireServer::get_telemetry() const {
	Dictionary d;
	d["total_cells"] = last_telemetry.total_cells;
	d["heating_cells"] = last_telemetry.heating_cells;
	d["burning_cells"] = last_telemetry.burning_cells;
	d["smoldering_cells"] = last_telemetry.smoldering_cells;
	d["extinguished_cells"] = last_telemetry.extinguished_cells;
	d["fluid_extinguish_hits"] = last_telemetry.fluid_extinguish_hits;
	d["fluid_fuel_ignitions"] = last_telemetry.fluid_fuel_ignitions;
	d["ember_ignitions"] = last_telemetry.ember_ignitions;
	d["step_us"] = last_telemetry.step_us;
	return d;
}

Dictionary AstraFireServer::get_cell_info(uint32_t p_id) const {
	Dictionary d;
	HashMap<uint32_t, uint32_t>::ConstIterator it = id_to_index.find(p_id);
	if (!it) {
		return d;
	}
	const uint32_t idx = it->value;
	d["cell_id"] = cells.id[idx];
	d["name"] = cells.name[idx];
	d["position"] = cells.position[idx];
	d["temperature"] = cells.temperature[idx];
	d["fuel"] = cells.fuel[idx];
	d["moisture"] = cells.moisture[idx];
	d["state"] = int(cells.state[idx]);
	return d;
}

TypedArray<Dictionary> AstraFireServer::get_all_cells() const {
	TypedArray<Dictionary> out;
	for (uint32_t i = 0; i < cells.count; ++i) {
		out.push_back(get_cell_info(cells.id[i]));
	}
	return out;
}

void AstraFireServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("register_cell_dict", "config"), &AstraFireServer::register_cell_dict);
	ClassDB::bind_method(D_METHOD("unregister_cell", "id"), &AstraFireServer::unregister_cell);
	ClassDB::bind_method(D_METHOD("set_cell_position", "id", "position"), &AstraFireServer::set_cell_position);
	ClassDB::bind_method(D_METHOD("ignite_cell", "id", "heat_boost"), &AstraFireServer::ignite_cell, DEFVAL(350.0f));
	ClassDB::bind_method(D_METHOD("ignite_radius", "center", "radius", "heat_boost"), &AstraFireServer::ignite_radius, DEFVAL(350.0f));
	ClassDB::bind_method(D_METHOD("extinguish_radius", "center", "radius", "cooling", "moisture_add"), &AstraFireServer::extinguish_radius, DEFVAL(400.0f), DEFVAL(0.6f));
	ClassDB::bind_method(D_METHOD("process_fluid_particles", "positions", "fluid_kind", "interaction_radius"), &AstraFireServer::process_fluid_particles, DEFVAL(1.0f));
	ClassDB::bind_method(D_METHOD("process_particle_ember_events"), &AstraFireServer::process_particle_ember_events);
	ClassDB::bind_method(D_METHOD("step", "delta"), &AstraFireServer::step);
	ClassDB::bind_method(D_METHOD("step_immediate", "delta"), &AstraFireServer::step_immediate);
	ClassDB::bind_method(D_METHOD("get_telemetry"), &AstraFireServer::get_telemetry);
	ClassDB::bind_method(D_METHOD("get_cell_info", "id"), &AstraFireServer::get_cell_info);
	ClassDB::bind_method(D_METHOD("get_all_cells"), &AstraFireServer::get_all_cells);
}
