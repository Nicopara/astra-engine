#pragma once

#include "tests/test_macros.h"

#include "../astra_fire_abi.h"
#include "../astra_fire_server.h"

namespace TestAstraFire {

TEST_CASE("[AstraFire] Gravity Buoyancy Spread, Water Fluid Extinguish & Fuel Spill Ignition") {
	AstraFireServer server;
	server.set_spawn_visual_emitters(false);
	server.set_use_gravity_server(false);
	server.set_use_wind_server(false);
	server.set_override_gravity(Vector3(0.0f, -9.81f, 0.0f));
	server.set_override_wind(Vector3(2.0f, 0.0f, 0.0f));

	AstraFireCellDesc src;
	src.name = StringName("source_log");
	src.position = Vector3(0.0f, 0.0f, 0.0f);
	src.radius = 1.5f;
	src.moisture = 0.0f;
	src.start_lit = true;
	const uint32_t src_id = server.register_cell(src);
	CHECK(src_id > 0u);

	// Downwind + above cell should ignite from plume cone.
	AstraFireCellDesc downwind;
	downwind.name = StringName("downwind_brush");
	downwind.position = Vector3(1.5f, 1.5f, 0.0f);
	downwind.radius = 1.5f;
	downwind.moisture = 0.0f;
	downwind.conductivity = 1.2f;
	const uint32_t dw_id = server.register_cell(downwind);

	for (int i = 0; i < 20; ++i) {
		server.step_immediate(0.1);
	}

	Dictionary dw_info = server.get_cell_info(dw_id);
	CHECK(int(dw_info["state"]) == int(ASTRA_FIRE_BURNING));

	// Water fluid particles extinguish burning cells locally without putting out source_log.
	PackedVector3Array water;
	water.push_back(Vector3(1.5f, 1.5f, 0.0f));
	const uint32_t ext_hits = server.process_fluid_particles(water, int(ASTRA_FLUID_WATER), 0.5f);
	CHECK(ext_hits >= 1u);

	dw_info = server.get_cell_info(dw_id);
	CHECK(int(dw_info["state"]) == int(ASTRA_FIRE_EXTINGUISHED));

	// Fuel fluid particles near source_log carry fire downhill along gravity.
	AstraFireCellDesc below;
	below.name = StringName("below_puddle");
	below.position = Vector3(0.0f, -2.0f, 0.0f);
	below.radius = 1.5f;
	below.moisture = 0.0f;
	const uint32_t below_id = server.register_cell(below);

	PackedVector3Array fuel;
	fuel.push_back(Vector3(0.0f, -0.5f, 0.0f));
	const uint32_t fuel_hits = server.process_fluid_particles(fuel, int(ASTRA_FLUID_FUEL), 1.5f);
	CHECK(fuel_hits >= 1u);

	Dictionary below_info = server.get_cell_info(below_id);
	CHECK(int(below_info["state"]) == int(ASTRA_FIRE_BURNING));
	CHECK(astra_fire_abi_version() == 1u);
}

} // namespace TestAstraFire
