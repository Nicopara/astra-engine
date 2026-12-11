#pragma once

#include "tests/test_macros.h"

#include "../astra_particles_abi.h"
#include "../astra_particles_ecs.h"
#include "../astra_particles_server.h"

#include "core/io/json.h"

namespace TestAstraParticles {

TEST_CASE("[AstraParticles] ECS Spawn, Forces, Collision, and Sub-Emitter") {
	AstraParticlesEcsWorld world;
	world.set_headless_render_disabled(true);

	AstraParticleArchetypeDesc sub_desc;
	sub_desc.name = StringName("spark_sub");
	sub_desc.max_particles = 128;
	sub_desc.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_COLOR_OVER_LIFE;
	sub_desc.emission_rate = 0.0f;
	sub_desc.lifetime_min = 0.5f;
	sub_desc.lifetime_max = 0.5f;
	const uint32_t sub_id = world.create_emitter(sub_desc);
	CHECK(sub_id > 0u);

	AstraParticleArchetypeDesc main_desc;
	main_desc.name = StringName("impact_main");
	main_desc.max_particles = 256;
	main_desc.behavior_mask =
			ASTRA_BEHAVIOR_SPAWN_RATE |
			ASTRA_BEHAVIOR_FORCE_GRAVITY |
			ASTRA_BEHAVIOR_FORCE_WIND |
			ASTRA_BEHAVIOR_FORCE_TURBULENCE |
			ASTRA_BEHAVIOR_COLLIDE_PLANE |
			ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE;
	main_desc.emission_rate = 0.0f;
	main_desc.collision_plane_y = 0.0f;
	main_desc.collision_action = ASTRA_COLLIDE_BOUNCE;
	main_desc.sub_emitter_on_collide_id = sub_id;
	main_desc.sub_emitter_burst_count = 3;
	const uint32_t main_id = world.create_emitter(main_desc);
	CHECK(main_id > 0u);

	Vector3 spawn_pos(0.0f, 0.05f, 0.0f);
	CHECK(world.emit_burst(main_id, 10, &spawn_pos));

	for (int i = 0; i < 15; ++i) {
		world.step(1.0 / 60.0);
	}

	AstraParticleTelemetry telem = world.get_telemetry();
	CHECK(telem.active_emitters == 2u);
	CHECK(telem.collision_events > 0u);
	CHECK(telem.sub_emitter_spawns > 0u);

	AstraParticleEvent events[32];
	const uint32_t polled = world.poll_events(events, 32);
	CHECK(polled > 0u);
}

TEST_CASE("[AstraParticles] Quality Tier Budget Scaling & Solo/Mute") {
	AstraParticlesEcsWorld world;
	world.set_headless_render_disabled(true);

	AstraParticleArchetypeDesc d1;
	d1.name = StringName("emitter_a");
	d1.max_particles = 100;
	d1.emission_rate = 0.0f;
	const uint32_t id1 = world.create_emitter(d1);

	AstraParticleArchetypeDesc d2;
	d2.name = StringName("emitter_b");
	d2.max_particles = 100;
	d2.emission_rate = 0.0f;
	const uint32_t id2 = world.create_emitter(d2);

	world.set_global_quality_tier(ASTRA_PARTICLE_QUALITY_LOW); // 25% of 100 = 25 max
	world.emit_burst(id1, 80);
	world.emit_burst(id2, 80);

	AstraParticleEmitterAudit a1;
	CHECK(world.get_emitter_audit(id1, a1));
	CHECK(a1.active_particles == 25u);

	world.set_emitter_solo(id1, true);
	world.step(1.0 / 60.0);
	AstraParticleTelemetry telem = world.get_telemetry();
	CHECK(telem.active_emitters == 1u);
	CHECK(telem.culled_emitters == 1u);

	CHECK(astra_particles_abi_version() == 1u);
}

TEST_CASE("[AstraParticles] Per-Emitter Step Timing") {
	AstraParticlesEcsWorld world;
	world.set_headless_render_disabled(true);

	// Enough particles for one step to cost far more than the microsecond resolution of the timer.
	AstraParticleArchetypeDesc d1;
	d1.name = StringName("timed_a");
	d1.max_particles = 4096;
	d1.emission_rate = 0.0f;
	d1.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_FORCE_WIND | ASTRA_BEHAVIOR_FORCE_TURBULENCE | ASTRA_BEHAVIOR_FORCE_DRAG;
	const uint32_t id1 = world.create_emitter(d1);
	CHECK(id1 > 0u);

	AstraParticleArchetypeDesc d2;
	d2.name = StringName("timed_b");
	d2.max_particles = 4096;
	d2.emission_rate = 0.0f;
	d2.behavior_mask = d1.behavior_mask | ASTRA_BEHAVIOR_COLOR_OVER_LIFE | ASTRA_BEHAVIOR_SIZE_OVER_LIFE;
	const uint32_t id2 = world.create_emitter(d2);
	CHECK(id2 > 0u);

	// Two emitters also select the WorkerThreadPool path of step().
	CHECK(world.emit_burst(id1, 2048));
	CHECK(world.emit_burst(id2, 2048));

	AstraParticleEmitterTiming cold;
	CHECK(world.get_emitter_timing(id1, cold));
	CHECK(cold.last_step_us == 0u); // No step taken yet, so there is no sample.
	CHECK(cold.particles == 2048u);

	for (int i = 0; i < 30; ++i) {
		world.step(1.0 / 60.0);
	}

	LocalVector<uint32_t> ids;
	world.get_emitter_ids(ids);
	REQUIRE(ids.size() == 2u);
	for (uint32_t i = 0; i < ids.size(); ++i) {
		AstraParticleEmitterTiming t;
		REQUIRE(world.get_emitter_timing(ids[i], t));
		CHECK(t.emitter_id == ids[i]);
		CHECK(t.particles > 0u);
		CHECK(t.last_step_us > 0u);
		CHECK(t.avg_step_us > 0.0);

		// The timing reports the same live count as the audit.
		AstraParticleEmitterAudit audit;
		REQUIRE(world.get_emitter_audit(ids[i], audit));
		CHECK(t.particles == audit.active_particles);
	}

	AstraParticleEmitterTiming unknown;
	CHECK_FALSE(world.get_emitter_timing(999999u, unknown));

	// The server publishes the same numbers as Variants and as a JSON string.
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	REQUIRE(srv != nullptr);
	const int emitters_before = srv->get_emitter_ids().size();
	Dictionary cfg;
	cfg["name"] = "timed_server";
	cfg["max_particles"] = 2048;
	const uint32_t s1 = srv->create_emitter(cfg);
	const uint32_t s2 = srv->create_emitter(cfg);
	REQUIRE(s1 > 0u);
	REQUIRE(s2 > 0u);
	CHECK(srv->emit_burst(s1, 1024));
	CHECK(srv->emit_burst(s2, 1024));
	for (int i = 0; i < 10; ++i) {
		srv->step_simulation(1.0 / 60.0);
	}

	const Dictionary one = srv->get_emitter_timing(s1);
	CHECK(one.size() == 6);
	CHECK(int64_t(one["id"]) == int64_t(s1));
	CHECK(int64_t(one["particles"]) > 0);
	CHECK(int64_t(one["last_step_us"]) > 0);
	CHECK(double(one["avg_step_us"]) > 0.0);
	CHECK(one.has("last_render_us"));
	CHECK(one.has("avg_render_us"));
	CHECK(srv->get_emitter_timing(999999u).is_empty());

	const TypedArray<Dictionary> all = srv->get_all_emitter_timings();
	CHECK(all.size() == emitters_before + 2);

	const String json = srv->get_all_emitter_timings_json();
	const Array parsed = JSON::parse_string(json);
	CHECK(parsed.size() == emitters_before + 2);
	CHECK(json.contains("last_step_us"));
	CHECK(json.contains("avg_render_us"));

	CHECK(srv->destroy_emitter(s1));
	CHECK(srv->destroy_emitter(s2));
}

} // namespace TestAstraParticles
