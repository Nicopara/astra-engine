#pragma once

#include "tests/test_macros.h"

#include "../astra_particles_abi.h"
#include "../astra_particles_ecs.h"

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

} // namespace TestAstraParticles
