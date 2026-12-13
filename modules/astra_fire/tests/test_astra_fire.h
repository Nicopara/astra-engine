#pragma once

#include "tests/test_macros.h"

#include "../astra_fire_abi.h"
#include "../astra_fire_server.h"
#include "../../astra_particles/astra_particles_server.h"
#include "../../astra_particles/astra_particles_types.h"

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

TEST_CASE("[AstraFire] Ember collision events are drained typed and ignite the cell") {
	AstraParticlesServer *ps = AstraParticlesServer::get_singleton();
	REQUIRE(ps != nullptr);
	const bool headless_before = ps->get_ecs_world().is_headless_render_disabled();
	ps->set_headless_render_disabled(true);

	// Drop whatever the earlier tests left in the shared ring: this test drives the drain with
	// its own emitter's events.
	LocalVector<AstraParticleEvent> discard;
	discard.resize(AstraParticlesEcsWorld::MAX_EVENT_RING);
	while (ps->drain_events_typed(discard.ptr(), AstraParticlesEcsWorld::MAX_EVENT_RING) > 0u) {
	}

	AstraFireServer server;
	server.set_spawn_visual_emitters(false);
	server.set_use_gravity_server(false);
	server.set_use_wind_server(false);
	server.set_override_gravity(Vector3(0.0f, -9.81f, 0.0f));

	// A dry, unlit cell far from the origin, so that only the collisions of this test's own
	// particles can reach it.
	AstraFireCellDesc cell;
	cell.name = StringName("ember_target");
	cell.position = Vector3(50.0f, 0.0f, 50.0f);
	cell.radius = 1.5f;
	cell.moisture = 0.0f;
	const uint32_t cell_id = server.register_cell(cell);
	CHECK(cell_id > 0u);

	Dictionary cfg;
	cfg["name"] = "ember_source";
	cfg["max_particles"] = 128;
	cfg["behavior_mask"] = int64_t(ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_COLLIDE_PLANE);
	cfg["shape"] = int(ASTRA_SHAPE_POINT);
	cfg["emission_rate"] = 0.0f;
	cfg["lifetime_min"] = 10.0f;
	cfg["lifetime_max"] = 10.0f;
	cfg["speed_min"] = 10.0f;
	cfg["speed_max"] = 10.0f;
	cfg["initial_direction"] = Vector3(0.0f, -1.0f, 0.0f);
	cfg["collision_plane_y"] = 0.0f;
	cfg["collision_action"] = int(ASTRA_COLLIDE_KILL);

	// Phase 1: the same falling particles with no ember processing, so the typed drain of this
	// test sees every event: one COLLIDE per particle (COLLIDE_KILL), nothing else.
	const uint32_t count_emitter = ps->create_emitter(cfg);
	REQUIRE(count_emitter > 0u);
	CHECK(ps->set_emitter_transform(count_emitter, Transform3D(Basis(), Vector3(50.0f, 0.5f, 50.0f))));
	CHECK(ps->emit_burst(count_emitter, 16));
	for (int s = 0; s < 30; ++s) {
		ps->step_simulation(1.0 / 60.0);
	}
	uint32_t my_collides = 0;
	uint32_t my_events = 0;
	LocalVector<AstraParticleEvent> evs;
	evs.resize(64);
	uint32_t got_events;
	do {
		got_events = ps->drain_events_typed(evs.ptr(), 64);
		for (uint32_t i = 0; i < got_events; ++i) {
			if (evs[i].emitter_id != count_emitter) {
				continue;
			}
			my_events++;
			if (evs[i].type == ASTRA_EVENT_COLLIDE) {
				my_collides++;
			}
		}
	} while (got_events > 0u);
	CHECK(my_events == 16u);
	CHECK(my_collides == 16u);
	CHECK(ps->destroy_emitter(count_emitter));

	// Phase 2: a second burst, and the fire server's own typed drain of those events: each
	// collide event ignites the cell, and every one of the 16 lands on it.
	const uint32_t emitter_id = ps->create_emitter(cfg);
	REQUIRE(emitter_id > 0u);
	CHECK(ps->set_emitter_transform(emitter_id, Transform3D(Basis(), Vector3(50.0f, 0.5f, 50.0f))));
	CHECK(ps->emit_burst(emitter_id, 16));
	uint32_t ignited_total = 0;
	for (int s = 0; s < 30; ++s) {
		ps->step_simulation(1.0 / 60.0);
		ignited_total += server.process_particle_ember_events();
	}
	CHECK(ignited_total == 16u);

	Dictionary info = server.get_cell_info(cell_id);
	CHECK(int(info["state"]) == int(ASTRA_FIRE_BURNING));

	// A fixed step of the same server folds the pending ember ignitions into the telemetry, on
	// top of the heat buffer the server now reuses across steps.
	server.step_immediate(1.0 / 15.0);
	Dictionary telem = server.get_telemetry();
	CHECK(uint32_t(telem["ember_ignitions"]) >= 1u);
	CHECK(double(telem["step_us"]) > 0.0);

	CHECK(ps->destroy_emitter(emitter_id));
	ps->set_headless_render_disabled(headless_before);
}

} // namespace TestAstraFire
