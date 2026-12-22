#pragma once

#include "tests/test_macros.h"

#include "../astra_particles_abi.h"
#include "../astra_particles_ecs.h"
#include "../astra_particles_server.h"

#include "core/io/json.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/string/print_string.h"
#include "servers/rendering/rendering_server.h"

#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
#include "core/config/project_settings.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_manager.h"
#endif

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

namespace {

// Tolerance of the comparison between the two paths, on every per-particle value: metres for the
// positions, metres per second for the velocities, seconds for the ages.
constexpr double BLOCK_TOLERANCE = 1e-4;

// Raises r_worst to the absolute difference of two values that must agree. A NaN counts as larger
// than any number.
void _track_difference(double &r_worst, double p_a, double p_b) {
	const double d = Math::abs(p_a - p_b);
	if (!(d <= r_worst)) {
		r_worst = d;
	}
}

void _track_difference(double &r_worst, const Vector3 &p_a, const Vector3 &p_b) {
	_track_difference(r_worst, p_a.x, p_b.x);
	_track_difference(r_worst, p_a.y, p_b.y);
	_track_difference(r_worst, p_a.z, p_b.z);
}

void _track_difference(double &r_worst, const Color &p_a, const Color &p_b) {
	_track_difference(r_worst, p_a.r, p_b.r);
	_track_difference(r_worst, p_a.g, p_b.g);
	_track_difference(r_worst, p_a.b, p_b.b);
	_track_difference(r_worst, p_a.a, p_b.a);
}

// Largest difference between two emitters that must hold the same particles, over position,
// previous position, velocity, age, lifetime, size, rotation and color.
double _particle_difference(const AstraParticleSoABuffer &p_a, const AstraParticleSoABuffer &p_b) {
	if (p_a.count != p_b.count) {
		return INFINITY;
	}
	double worst = 0.0;
	for (uint32_t i = 0; i < p_a.count; ++i) {
		_track_difference(worst, p_a.pos[i], p_b.pos[i]);
		_track_difference(worst, p_a.prev_pos[i], p_b.prev_pos[i]);
		_track_difference(worst, p_a.vel[i], p_b.vel[i]);
		_track_difference(worst, p_a.age[i], p_b.age[i]);
		_track_difference(worst, p_a.lifetime[i], p_b.lifetime[i]);
		_track_difference(worst, p_a.size[i], p_b.size[i]);
		_track_difference(worst, p_a.rot[i], p_b.rot[i]);
		_track_difference(worst, p_a.angular_vel[i], p_b.angular_vel[i]);
		_track_difference(worst, p_a.color[i], p_b.color[i]);
	}
	return worst;
}

// Largest difference between two events of the same type. Death events carry no normal.
double _event_difference(const AstraParticleEvent &p_a, const AstraParticleEvent &p_b) {
	double worst = 0.0;
	_track_difference(worst, p_a.position, p_b.position);
	_track_difference(worst, p_a.velocity, p_b.velocity);
	_track_difference(worst, p_a.color, p_b.color);
	if (p_a.type == ASTRA_EVENT_COLLIDE) {
		_track_difference(worst, p_a.normal, p_b.normal);
	}
	return worst;
}

// Steps one emitter of p_particles particles along two equal worlds, one on the serial path and one
// on the block path, p_steps times each, in four rounds that alternate the order of the two paths so
// that a drift of the clock rate during the run weighs on both paths alike. Gravity, wind and
// turbulence; nothing dies and nothing collides, so every step moves the same particles. Prints the
// step times of both paths and returns whether both end on the same particles.
bool _measure_block_timing(uint32_t p_particles, int p_steps) {
	AstraParticleArchetypeDesc desc;
	desc.name = StringName("block_timing");
	desc.max_particles = p_particles;
	desc.emission_rate = 0.0f;
	desc.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_FORCE_WIND | ASTRA_BEHAVIOR_FORCE_TURBULENCE;
	desc.lifetime_min = 1000.0f;
	desc.lifetime_max = 1000.0f;

	AstraParticlesEcsWorld worlds[2]; // [0]: serial path, [1]: block path.
	uint32_t ids[2] = { 0, 0 };
	for (int w = 0; w < 2; ++w) {
		worlds[w].set_headless_render_disabled(true);
		worlds[w].set_global_quality_tier(ASTRA_PARTICLE_QUALITY_EPIC); // Full budget, so that the burst reaches p_particles.
		ids[w] = worlds[w].create_emitter(desc);
		REQUIRE(ids[w] > 0u);
		REQUIRE(worlds[w].emit_burst(ids[w], p_particles));
		REQUIRE(worlds[w].get_emitter(ids[w])->particles.count == p_particles);
	}
	worlds[0].set_particle_blocks_enabled(false);
	// Both worlds rolled the same particles.
	REQUIRE(_particle_difference(worlds[0].get_emitter(ids[0])->particles, worlds[1].get_emitter(ids[1])->particles) == 0.0);

	double sum_us[2] = { 0.0, 0.0 };
	double best_us[2] = { 1.0e12, 1.0e12 };
	const int rounds = 4;
	REQUIRE(p_steps % rounds == 0);
	for (int r = 0; r < rounds; ++r) {
		for (int k = 0; k < 2; ++k) {
			const int w = (r % 2 == 0) ? k : 1 - k;
			for (int s = 0; s < p_steps / rounds; ++s) {
				const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
				worlds[w].step(1.0 / 60.0);
				const double us = double(Time::get_singleton()->get_ticks_usec() - t0);
				sum_us[w] += us;
				best_us[w] = MIN(best_us[w], us);
			}
		}
	}

	// Each path ran its own way, and both end on the same particles.
	REQUIRE(worlds[0].get_last_block_emitters() == 0u);
	REQUIRE(worlds[1].get_last_block_emitters() == 1u);
	REQUIRE(worlds[0].get_emitter(ids[0])->particles.count == p_particles);
	REQUIRE(worlds[1].get_emitter(ids[1])->particles.count == p_particles);
	const double worst = _particle_difference(worlds[0].get_emitter(ids[0])->particles, worlds[1].get_emitter(ids[1])->particles);

	AstraParticleEmitterAudit serial_audit;
	AstraParticleEmitterAudit block_audit;
	REQUIRE(worlds[0].get_emitter_audit(ids[0], serial_audit));
	REQUIRE(worlds[1].get_emitter_audit(ids[1], block_audit));
	const double serial_ms = sum_us[0] / (1000.0 * double(p_steps));
	const double block_ms = sum_us[1] / (1000.0 * double(p_steps));
	print_line(vformat("[AstraParticles] %d particles, %d steps per path at 1/60 s: serial %.3f ms per step (best %.3f), blocks %.3f ms per step (best %.3f): %.1f%% less step time, %.2fx. Largest difference between the two paths %s. Last step: serial spawn %.0f us, force %.0f us, collide %.0f us; blocks spawn %.0f us, force %.0f us, collide %.0f us.",
			int(p_particles), p_steps, serial_ms, best_us[0] / 1000.0, block_ms, best_us[1] / 1000.0,
			100.0 * (1.0 - block_ms / serial_ms), serial_ms / block_ms, String::num_scientific(worst),
			serial_audit.spawn_us, serial_audit.force_us, serial_audit.collide_us,
			block_audit.spawn_us, block_audit.force_us, block_audit.collide_us));

	return worst <= BLOCK_TOLERANCE;
}

} // namespace

TEST_CASE("[AstraParticles] Worker-thread blocks give the same step as the serial path") {
	// Enough particles for several blocks, and deaths, plane collisions, sub-emitter requests and
	// curves over life, so that the serial tail of the block path (removal, collision, events) is
	// compared as well as its blocks (forces and motion).
	const uint32_t particles = 20000;
	const int steps = 150;

	AstraParticleArchetypeDesc sub_desc;
	sub_desc.name = StringName("block_sub");
	sub_desc.max_particles = 1024;
	sub_desc.emission_rate = 0.0f;
	sub_desc.lifetime_min = 2.0f;
	sub_desc.lifetime_max = 4.0f;
	sub_desc.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_COLOR_OVER_LIFE;

	AstraParticleArchetypeDesc main_desc;
	main_desc.name = StringName("block_main");
	main_desc.max_particles = particles;
	main_desc.emission_rate = 0.0f;
	main_desc.behavior_mask =
			ASTRA_BEHAVIOR_FORCE_GRAVITY |
			ASTRA_BEHAVIOR_FORCE_WIND |
			ASTRA_BEHAVIOR_FORCE_TURBULENCE |
			ASTRA_BEHAVIOR_FORCE_DRAG |
			ASTRA_BEHAVIOR_COLLIDE_PLANE |
			ASTRA_BEHAVIOR_SUBEMITTER_COLLIDE |
			ASTRA_BEHAVIOR_SUBEMITTER_DEATH |
			ASTRA_BEHAVIOR_COLOR_OVER_LIFE |
			ASTRA_BEHAVIOR_SIZE_OVER_LIFE;
	main_desc.collision_plane_y = 1.0f; // Particles start below it and are held on it.
	main_desc.collision_action = ASTRA_COLLIDE_BOUNCE;
	main_desc.sub_emitter_burst_count = 3;
	main_desc.lifetime_min = 0.5f;
	main_desc.lifetime_max = 2.0f; // Deaths spread over most of the run.
	main_desc.speed_min = 4.0f;
	main_desc.speed_max = 9.0f;
	main_desc.use_luts = true;
	for (int i = 0; i < 16; ++i) {
		main_desc.color_lut[i] = Color(1.0f - 0.05f * float(i), 0.2f + 0.04f * float(i), 0.9f, 1.0f);
		main_desc.size_lut[i] = 1.0f - 0.5f * (float(i) / 15.0f);
	}

	// Two equal worlds with a large and a small emitter each. Without blocks, two emitters take the
	// per-emitter worker path of step(). With blocks, the large emitter runs on blocks and the
	// small one on the calling thread.
	AstraParticlesEcsWorld serial_world;
	AstraParticlesEcsWorld block_world;
	AstraParticlesEcsWorld *worlds[2] = { &serial_world, &block_world };
	uint32_t sub_ids[2] = { 0, 0 };
	uint32_t main_ids[2] = { 0, 0 };
	for (int w = 0; w < 2; ++w) {
		worlds[w]->set_headless_render_disabled(true);
		worlds[w]->set_global_quality_tier(ASTRA_PARTICLE_QUALITY_EPIC);
		sub_ids[w] = worlds[w]->create_emitter(sub_desc);
		REQUIRE(sub_ids[w] > 0u);
		main_desc.sub_emitter_on_death_id = sub_ids[w];
		main_desc.sub_emitter_on_collide_id = sub_ids[w];
		main_ids[w] = worlds[w]->create_emitter(main_desc);
		REQUIRE(main_ids[w] > 0u);
		REQUIRE(worlds[w]->emit_burst(main_ids[w], particles));
		REQUIRE(worlds[w]->get_emitter(main_ids[w])->particles.count == particles);
	}
	serial_world.set_particle_blocks_enabled(false);

	LocalVector<AstraParticleEvent> events[2];
	for (int w = 0; w < 2; ++w) {
		events[w].resize(AstraParticlesEcsWorld::MAX_EVENT_RING);
	}

	double worst = 0.0;
	uint64_t compared_particles = 0;
	uint32_t compared_events = 0;
	uint32_t collision_events = 0;
	uint32_t death_events = 0;
	for (int s = 0; s < steps; ++s) {
		serial_world.step(1.0 / 60.0);
		block_world.step(1.0 / 60.0);

		// The same particles in the same slots, in both emitters.
		for (int m = 0; m < 2; ++m) {
			const AstraParticleSoABuffer &serial_particles = serial_world.get_emitter(m == 0 ? main_ids[0] : sub_ids[0])->particles;
			const AstraParticleSoABuffer &block_particles = block_world.get_emitter(m == 0 ? main_ids[1] : sub_ids[1])->particles;
			REQUIRE(serial_particles.count == block_particles.count);
			_track_difference(worst, _particle_difference(serial_particles, block_particles), 0.0);
			compared_particles += serial_particles.count;
		}

		// The same events, in the same order.
		const uint32_t serial_event_count = serial_world.poll_events(events[0].ptr(), AstraParticlesEcsWorld::MAX_EVENT_RING);
		const uint32_t block_event_count = block_world.poll_events(events[1].ptr(), AstraParticlesEcsWorld::MAX_EVENT_RING);
		REQUIRE(serial_event_count == block_event_count);
		for (uint32_t e = 0; e < serial_event_count; ++e) {
			REQUIRE(events[0][e].type == events[1][e].type);
			REQUIRE(events[0][e].emitter_id == events[1][e].emitter_id);
			_track_difference(worst, _event_difference(events[0][e], events[1][e]), 0.0);
			if (events[0][e].type == ASTRA_EVENT_COLLIDE) {
				collision_events++;
			} else if (events[0][e].type == ASTRA_EVENT_DEATH) {
				death_events++;
			}
		}
		compared_events += serial_event_count;

		if (s == 0) {
			// Each world took the path it was set up for.
			REQUIRE(serial_world.get_last_block_emitters() == 0u);
			REQUIRE(block_world.get_last_block_emitters() == 1u);
		}
	}

	// The run had something to compare.
	CHECK(compared_particles > 1000000u);
	CHECK(collision_events > 1000u);
	CHECK(death_events > 1000u);
	CHECK(worst <= BLOCK_TOLERANCE);
	print_line(vformat("[AstraParticles] Serial path against worker-thread blocks: %d particles over %d steps, %s particle states and %d events (%d collisions, %d deaths) compared, largest difference %s.",
			int(particles), steps, String::num_uint64(compared_particles), int(compared_events), int(collision_events), int(death_events), String::num_scientific(worst)));
}

TEST_CASE("[AstraParticles] Step time of one large emitter: serial path against worker-thread blocks") {
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	const int threads = pool ? pool->get_thread_count() : 0;
	if (threads < int(ASTRA_PARTICLE_BLOCK_MIN_THREADS)) {
		print_line("[AstraParticles] Block timing skipped: the WorkerThreadPool has fewer than two threads here.");
		return;
	}
	print_line(vformat("[AstraParticles] Block timing on %d worker threads, %d processors, CPU: %s",
			threads, OS::get_singleton()->get_processor_count(), OS::get_singleton()->get_processor_name().strip_edges()));

	// The measurement asked for: one emitter, 200000 particles, gravity, wind and turbulence, 120
	// steps per path.
	CHECK(_measure_block_timing(200000u, 120));
	// The same around the block threshold of 4096 particles, for the decision on the default.
	CHECK(_measure_block_timing(4096u, 120));
	CHECK(_measure_block_timing(16384u, 120));
	CHECK(_measure_block_timing(65536u, 120));
}

TEST_CASE("[AstraParticles] Serial fallback of the worker-thread blocks") {
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	const bool two_threads = pool && pool->get_thread_count() >= int(ASTRA_PARTICLE_BLOCK_MIN_THREADS);

	AstraParticleArchetypeDesc desc;
	desc.name = StringName("fallback");
	desc.max_particles = ASTRA_PARTICLE_BLOCK_MIN_PARTICLES;
	desc.emission_rate = 0.0f;
	desc.lifetime_min = 10.0f;
	desc.lifetime_max = 10.0f;

	AstraParticlesEcsWorld world;
	world.set_headless_render_disabled(true);
	world.set_global_quality_tier(ASTRA_PARTICLE_QUALITY_EPIC);
	const uint32_t id = world.create_emitter(desc);
	REQUIRE(id > 0u);
	CHECK(world.is_particle_blocks_enabled());

	// One particle below the threshold the step is serial; at the threshold it takes the blocks.
	REQUIRE(world.emit_burst(id, ASTRA_PARTICLE_BLOCK_MIN_PARTICLES - 1u));
	world.step(1.0 / 60.0);
	CHECK(world.get_last_block_emitters() == 0u);
	REQUIRE(world.emit_burst(id, 1));
	world.step(1.0 / 60.0);
	CHECK(world.get_last_block_emitters() == (two_threads ? 1u : 0u));

	// An emitter that samples the wind server for each particle keeps the serial step.
	AstraParticleArchetypeDesc wind_desc = desc;
	wind_desc.sample_wind_server = true;
	REQUIRE(world.set_emitter_desc(id, wind_desc));
	world.step(1.0 / 60.0);
	CHECK(world.get_last_block_emitters() == 0u);
	REQUIRE(world.set_emitter_desc(id, desc));
	world.step(1.0 / 60.0);
	CHECK(world.get_last_block_emitters() == (two_threads ? 1u : 0u));

	// Switched off, through the world and through the server.
	world.set_particle_blocks_enabled(false);
	world.step(1.0 / 60.0);
	CHECK(world.get_last_block_emitters() == 0u);
	world.set_particle_blocks_enabled(true);
	world.step(1.0 / 60.0);
	CHECK(world.get_last_block_emitters() == (two_threads ? 1u : 0u));

	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	REQUIRE(srv != nullptr);
	const bool server_before = srv->is_particle_blocks_enabled();
	srv->set_particle_blocks_enabled(false);
	CHECK_FALSE(srv->is_particle_blocks_enabled());
	CHECK_FALSE(srv->get_ecs_world().is_particle_blocks_enabled());
	srv->set_particle_blocks_enabled(true);
	CHECK(srv->is_particle_blocks_enabled());
	srv->set_particle_blocks_enabled(server_before);
}

// The dummy renderer of the test runner stores no MultiMesh data, so this checks what the emitter
// records about its uploads.
TEST_CASE("[AstraParticles] Render sync: sized to the live count, skipped while hidden") {
	RenderingServer *rs = RenderingServer::get_singleton();
	REQUIRE(rs != nullptr);
	const RID scenario = rs->scenario_create();

	AstraParticlesEcsWorld world;
	world.set_headless_render_disabled(false);

	AstraParticleArchetypeDesc desc;
	desc.name = StringName("render_sync");
	desc.max_particles = 100000;
	desc.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY;
	desc.emission_rate = 0.0f;
	desc.lifetime_min = 100.0f;
	desc.lifetime_max = 100.0f;
	const uint32_t id = world.create_emitter(desc);
	REQUIRE(world.set_emitter_transform(id, Transform3D(), scenario));
	AstraParticleEmitter *em = world.get_emitter(id);

	REQUIRE(world.emit_burst(id, 100));
	world.step(1.0 / 60.0);
	REQUIRE(em->render_resources_created);
	// 100 particles: 128 instances, not max_particles.
	CHECK(em->mm_allocated == 128u);
	CHECK(em->render_buffer.size() == 128 * 16);
	CHECK(em->mm_written == 100u);
	CHECK_FALSE(em->render_hidden);

	REQUIRE(world.emit_burst(id, 100));
	world.step(1.0 / 60.0);
	CHECK(em->mm_allocated == 256u);
	CHECK(em->mm_written == 200u);

	// Hidden: nothing written while it stays so.
	world.set_emitter_active(id, false);
	world.step(1.0 / 60.0);
	CHECK(em->render_hidden);
	CHECK(em->render_us == 0.0);
	em->mm_written = 150; // A sync would overwrite it.
	world.step(1.0 / 60.0);
	CHECK(em->mm_written == 150u);

	world.set_emitter_active(id, true);
	world.step(1.0 / 60.0);
	CHECK_FALSE(em->render_hidden);
	CHECK(em->mm_written == 200u);

	// Paused: no sync until the particles change.
	world.set_emitter_paused(id, true);
	world.step(1.0 / 60.0);
	em->mm_written = 150;
	world.step(1.0 / 60.0);
	CHECK(em->mm_written == 150u);
	REQUIRE(world.clear_emitter(id));
	world.step(1.0 / 60.0);
	CHECK(em->mm_written == 0u);
	CHECK(em->mm_allocated == 256u); // The allocation doesn't shrink.

	world.destroy_emitter(id);
	rs->free_rid(scenario);
}

#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
// A PhysX server with no physics thread and a static floor whose top is at y = 0, the most common
// setup: the main thread runs the physics server's queue, so a ray cast from a worker thread that
// the main thread waits on could never return.
struct ParticlePhysXFloor {
	PhysicsServer3D *server = nullptr;
	RID space;
	RID shape;
	RID body;

	ParticlePhysXFloor() {
		ProjectSettings *settings = ProjectSettings::get_singleton();
		const StringName setting = "physics/3d/run_on_separate_thread";
		const Variant old_value = settings->has_setting(setting) ? settings->get_setting(setting) : Variant(false);
		settings->set_setting(setting, false);
		server = PhysicsServer3DManager::get_singleton()->new_server("PhysX");
		settings->set_setting(setting, old_value);
		if (!server) {
			return;
		}
		server->init();
		server->set_active(true);
		space = server->space_create();
		server->space_set_active(space, true);
		shape = server->box_shape_create();
		server->shape_set_data(shape, Vector3(50.0, 0.5, 50.0));
		body = server->body_create();
		server->body_set_mode(body, PS3DE::BODY_MODE_STATIC);
		server->body_add_shape(body, shape);
		server->body_set_state(body, PS3DE::BODY_STATE_TRANSFORM, Transform3D(Basis(), Vector3(0.0, -0.5, 0.0)));
		server->body_set_space(body, space);
	}

	~ParticlePhysXFloor() {
		if (!server) {
			return;
		}
		server->free_rid(body);
		server->free_rid(shape);
		server->free_rid(space);
		server->finish();
		memdelete(server);
	}
};

static AstraParticleArchetypeDesc physx_drop_desc(const char *p_name, uint32_t p_max_particles) {
	AstraParticleArchetypeDesc desc;
	desc.name = StringName(p_name);
	desc.max_particles = p_max_particles;
	desc.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_COLLIDE_PHYSX | ASTRA_BEHAVIOR_COLOR_OVER_LIFE;
	desc.emission_rate = 0.0f;
	desc.speed_min = 0.0f;
	desc.speed_max = 0.0f;
	desc.lifetime_min = 10.0f;
	desc.lifetime_max = 10.0f;
	desc.collision_action = ASTRA_COLLIDE_KILL;
	return desc;
}

// Drops the particles of every emitter onto the floor from y = 1 and checks that every one of them
// hits it (the KILL action removes it), that none falls through, and that each step casts its rays
// in one batch.
static void check_particles_land_on_physx_floor(AstraParticlesEcsWorld &p_world, const LocalVector<uint32_t> &p_ids, uint32_t p_spawned) {
	uint32_t collisions = 0;
	uint32_t max_rays = 0;
	for (int step = 0; step < 90; ++step) {
		p_world.step(1.0 / 60.0);
		collisions += p_world.get_telemetry().collision_events;
		CHECK(p_world.get_last_physx_ray_batches() <= 1u);
		if (p_world.get_last_physx_rays() > 0) {
			CHECK(p_world.get_last_physx_ray_batches() == 1u);
		}
		max_rays = MAX(max_rays, p_world.get_last_physx_rays());
		for (uint32_t id : p_ids) {
			const AstraParticleSoABuffer &soa = p_world.get_emitter(id)->particles;
			for (uint32_t i = 0; i < soa.count; ++i) {
				CHECK(soa.pos[i].y > -0.05f);
			}
		}
	}
	CHECK(max_rays == p_spawned);
	CHECK(collisions == p_spawned);
	for (uint32_t id : p_ids) {
		CHECK(p_world.get_emitter(id)->particles.count == 0u);
	}
}

TEST_CASE("[AstraParticles] PhysX collision rays hit, cast in one batch per step") {
	ParticlePhysXFloor floor;
	REQUIRE(floor.server != nullptr);

	AstraParticlesEcsWorld world;
	world.set_headless_render_disabled(true);
	world.set_physics_space_rid(floor.space.get_id());
	const Vector3 drop_pos(0.0f, 1.0f, 0.0f);

	SUBCASE("Serial step, one emitter") {
		LocalVector<uint32_t> ids;
		ids.push_back(world.create_emitter(physx_drop_desc("physx_drop", 256)));
		REQUIRE(world.emit_burst(ids[0], 100, &drop_pos));
		check_particles_land_on_physx_floor(world, ids, 100);
	}

	SUBCASE("Emitters stepped on worker threads") {
		LocalVector<uint32_t> ids;
		ids.push_back(world.create_emitter(physx_drop_desc("physx_drop_a", 256)));
		ids.push_back(world.create_emitter(physx_drop_desc("physx_drop_b", 256)));
		ids.push_back(world.create_emitter(physx_drop_desc("physx_drop_c", 256)));
		for (uint32_t id : ids) {
			REQUIRE(world.emit_burst(id, 100, &drop_pos));
		}
		check_particles_land_on_physx_floor(world, ids, 300);
	}

	SUBCASE("Worker-thread blocks") {
		const uint32_t particles = ASTRA_PARTICLE_BLOCK_MIN_PARTICLES + 1000;
		LocalVector<uint32_t> ids;
		// Twice the burst: the default quality tier caps an emitter below its max_particles.
		ids.push_back(world.create_emitter(physx_drop_desc("physx_drop_blocks", particles * 2)));
		ids.push_back(world.create_emitter(physx_drop_desc("physx_drop_small", 256)));
		REQUIRE(world.emit_burst(ids[0], particles, &drop_pos));
		REQUIRE(world.emit_burst(ids[1], 100, &drop_pos));
		check_particles_land_on_physx_floor(world, ids, particles + 100);
	}
}
#endif // MODULE_ASTRA_PHYSX_ABI_ENABLED

TEST_CASE("[AstraParticles] Ribbon: the surface is built once and updated in place") {
	RenderingServer *rs = RenderingServer::get_singleton();
	REQUIRE(rs != nullptr);
	const RID scenario = rs->scenario_create();

	AstraParticlesEcsWorld world;
	world.set_headless_render_disabled(false);

	AstraParticleArchetypeDesc desc;
	desc.name = StringName("ribbon");
	desc.max_particles = 4096;
	desc.render_mode = ASTRA_RENDER_RIBBON_TRAIL;
	desc.behavior_mask = 0;
	desc.emission_rate = 0.0f;
	desc.lifetime_min = 100.0f;
	desc.lifetime_max = 100.0f;
	const uint32_t id = world.create_emitter(desc);
	REQUIRE(world.set_emitter_transform(id, Transform3D(), scenario));
	AstraParticleEmitter *em = world.get_emitter(id);

	REQUIRE(world.emit_burst(id, 20));
	world.step(1.0 / 60.0);
	REQUIRE(em->ribbon_mesh_rid.is_valid());
	CHECK(em->ribbon_surface_builds == 1u);
	CHECK(em->ribbon_capacity == 32u);
	// Position stream: 3 floats; attributes: RGBA8 color then 2 float UV.
	CHECK(em->ribbon_vertex_stride == 12u);
	CHECK(em->ribbon_attrib_stride == 12u);
	CHECK(em->ribbon_vertex_bytes.size() == 32 * 2 * 12);

	// Steady frames: no rebuild.
	for (int i = 0; i < 10; i++) {
		world.step(1.0 / 60.0);
	}
	CHECK(em->ribbon_surface_builds == 1u);
	CHECK(em->ribbon_written == 20u);

	// The first vertex is the first particle's left edge, as the old rebuild wrote it.
	const AstraParticleSoABuffer &soa = em->particles;
	const Vector3 tangent = soa.pos[1] - soa.pos[0];
	Vector3 side = tangent.cross(Vector3(0, 1, 0));
	side = side.length_squared() < 1e-5f ? Vector3(1, 0, 0) : side.normalized();
	const Vector3 expected = soa.pos[0] - side * (soa.size[0] * 0.5f);
	float v0[3];
	memcpy(v0, em->ribbon_vertex_bytes.ptr(), sizeof(v0));
	CHECK(Vector3(v0[0], v0[1], v0[2]).is_equal_approx(expected));

	// Outgrowing the surface rebuilds it once, at the next power of two.
	REQUIRE(world.emit_burst(id, 30));
	world.step(1.0 / 60.0);
	CHECK(em->ribbon_surface_builds == 2u);
	CHECK(em->ribbon_capacity == 64u);
	world.step(1.0 / 60.0);
	CHECK(em->ribbon_surface_builds == 2u);

	world.destroy_emitter(id);
	rs->free_rid(scenario);
}

} // namespace TestAstraParticles
