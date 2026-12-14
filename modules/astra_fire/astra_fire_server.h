#pragma once

#include "astra_fire_types.h"

#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/typed_array.h"
#include "modules/astra_core/astra_spatial_hash_3d.h"

class AstraFireServer : public Object {
	GDCLASS(AstraFireServer, Object);

public:
	static constexpr uint32_t FIRE_LAYER_FLAMMABLE = 1u << 0;

private:
	static AstraFireServer *singleton;

	struct CellTable {
		LocalVector<uint32_t> id;
		LocalVector<StringName> name;
		LocalVector<Vector3> position;
		LocalVector<float> radius;
		LocalVector<float> temperature;
		LocalVector<float> ignition_temp;
		LocalVector<float> ambient_temp;
		LocalVector<float> fuel;
		LocalVector<float> max_fuel;
		LocalVector<float> moisture;
		LocalVector<float> burn_rate;
		LocalVector<float> conductivity;
		LocalVector<float> heat_output;
		LocalVector<AstraFireCellState> state;
		LocalVector<uint32_t> particle_emitter_id;
		LocalVector<uint32_t> steam_emitter_id;

		uint32_t count = 0;
	} cells;

	HashMap<uint32_t, uint32_t> id_to_index;
	uint32_t next_cell_id = 1;
	Ref<AstraSpatialHash3D> spatial_hash;

	double step_accumulator = 0.0;
	double fixed_step_hz = 15.0;
	float buoyancy_weight = 1.0f;
	float wind_weight = 0.85f;
	float spread_distance = 3.5f;
	float spread_cone_cos = 0.35f;

	Vector3 override_gravity = Vector3(0.0f, -9.81f, 0.0f);
	bool use_gravity_server = true;
	Vector3 override_wind = Vector3();
	bool use_wind_server = true;
	bool spawn_visual_emitters = true;

	AstraFireTelemetry last_telemetry;
	// Per-cell heat added during the fixed step in progress. Reused across steps: grown only when
	// the cell count grows, zeroed at the start of each step.
	LocalVector<float> heat_delta;
	uint32_t pending_fluid_extinguishes = 0;
	uint32_t pending_fluid_fuel_ignitions = 0;
	uint32_t pending_ember_ignitions = 0;
	bool spatial_hash_dirty = false;

	void _ensure_spatial_hash() const;

	Vector3 _sample_gravity(const Vector3 &p_pos) const;
	Vector3 _sample_wind(const Vector3 &p_pos) const;
	void _ensure_cell_emitters(uint32_t p_idx);
	void _sync_cell_emitters(uint32_t p_idx);
	void _step_fixed(double p_dt);

protected:
	static void _bind_methods();

public:
	static AstraFireServer *get_singleton() { return singleton; }

	AstraFireServer();
	~AstraFireServer() override;

	uint32_t register_cell(const AstraFireCellDesc &p_desc);
	uint32_t register_cell_dict(const Dictionary &p_config);
	bool unregister_cell(uint32_t p_id);
	bool set_cell_position(uint32_t p_id, const Vector3 &p_pos);

	bool ignite_cell(uint32_t p_id, float p_heat_boost = 350.0f);
	uint32_t ignite_radius(const Vector3 &p_center, float p_radius, float p_heat_boost = 350.0f);
	uint32_t extinguish_radius(const Vector3 &p_center, float p_radius, float p_cooling = 400.0f, float p_moisture_add = 0.6f);

	uint32_t process_fluid_particles(const PackedVector3Array &p_positions, int p_fluid_kind, float p_interaction_radius = 1.0f);
	uint32_t process_particle_ember_events();

	void step(double p_delta);
	void step_immediate(double p_dt);

	void set_use_gravity_server(bool p_use) { use_gravity_server = p_use; }
	void set_override_gravity(const Vector3 &p_grav) { override_gravity = p_grav; }
	void set_use_wind_server(bool p_use) { use_wind_server = p_use; }
	void set_override_wind(const Vector3 &p_wind) { override_wind = p_wind; }
	void set_spawn_visual_emitters(bool p_spawn) { spawn_visual_emitters = p_spawn; }
	void set_fixed_step_hz(double p_hz) { fixed_step_hz = MAX(1.0, p_hz); }

	AstraFireTelemetry get_telemetry_pod() const { return last_telemetry; }
	Dictionary get_telemetry() const;
	Dictionary get_cell_info(uint32_t p_id) const;
	TypedArray<Dictionary> get_all_cells() const;
};
