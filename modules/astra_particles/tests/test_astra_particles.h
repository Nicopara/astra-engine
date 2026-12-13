#pragma once

#include "tests/test_macros.h"

#include "../astra_particles_abi.h"
#include "../astra_particles_ecs.h"
#include "../astra_particles_server.h"

#include "core/io/json.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/string/print_string.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_server.h"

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
	AstraParticleEmitterTiming serial_timing;
	AstraParticleEmitterTiming block_timing;
	REQUIRE(worlds[0].get_emitter_audit(ids[0], serial_audit));
	REQUIRE(worlds[1].get_emitter_audit(ids[1], block_audit));
	REQUIRE(worlds[0].get_emitter_timing(ids[0], serial_timing));
	REQUIRE(worlds[1].get_emitter_timing(ids[1], block_timing));
	// A per-stage audit is one step, not a running total across steps.
	CHECK(serial_audit.total_us <= serial_timing.last_step_us + 10u);
	CHECK(block_audit.total_us <= block_timing.last_step_us + 10u);
	CHECK(block_audit.collide_us <= block_audit.total_us + 10u);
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

TEST_CASE("[AstraParticles] One raycast batch per emitter collision pass, not one per particle") {
	AstraParticlesEcsWorld world;
	world.set_headless_render_disabled(true);
	world.set_global_quality_tier(ASTRA_PARTICLE_QUALITY_EPIC);

	// A valid space RID: with it, an emitter with the PhysX collide behavior makes the collision
	// stage issue its batch once per pass.
	PhysicsServer3D *ps3d = PhysicsServer3D::get_singleton();
	const RID space = ps3d ? ps3d->space_create() : RID();
	CHECK(space.is_valid() == (ps3d != nullptr));
	if (space.is_valid()) {
		world.set_physics_space_rid(space.get_id());
	}

	AstraParticleArchetypeDesc d;
	d.name = StringName("batch_main");
	d.max_particles = 1024;
	d.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_COLLIDE_PLANE;
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	d.behavior_mask |= ASTRA_BEHAVIOR_COLLIDE_PHYSX;
#endif
	d.shape = ASTRA_SHAPE_POINT;
	d.emission_rate = 0.0f;
	d.lifetime_min = 1.0f;
	d.lifetime_max = 1.0f;
	d.speed_min = 10.0f;
	d.speed_max = 10.0f;
	d.initial_direction = Vector3(0.0f, -1.0f, 0.0f);
	d.collision_plane_y = 0.0f;
	d.collision_action = ASTRA_COLLIDE_KILL;
	const uint32_t id = world.create_emitter(d);
	REQUIRE(id > 0u);
	CHECK(world.set_emitter_transform(id, Transform3D(Basis(), Vector3(0.0f, 0.5f, 0.0f))));
	// 512 identical particles falling at 10 m/s: each crosses the plane once and is killed, so the
	// pass resolves many collisions out of the same one batch.
	REQUIRE(world.emit_burst(id, 512));

	AstraParticleEvent evs[512];
	uint32_t collide_total = 0;
	uint32_t batched_steps = 0;
	for (int s = 0; s < 12; ++s) {
		AstraParticleEmitterAudit before;
		REQUIRE(world.get_emitter_audit(id, before));
		world.step(1.0 / 60.0);
		const uint32_t batches = world.get_physx_batches_last_frame();
		if (before.active_particles > 0u) {
			// Whatever the live particle count, one pass is one batch when physics is available.
			CHECK(batches == (space.is_valid() ? 1u : 0u));
			batched_steps++;
		} else {
			// An empty emitter issues no batch at all.
			CHECK(batches == 0u);
		}
		const uint32_t got = world.poll_events(evs, 512);
		for (uint32_t i = 0; i < got; ++i) {
			if (evs[i].type == ASTRA_EVENT_COLLIDE) {
				collide_total++;
			}
		}
	}
	// The fall at 10 m/s from 0.5 m crosses the plane after a few frames, and every one of the
	// passes with live particles batched.
	CHECK(batched_steps >= 3u);
	// COLLIDE_KILL: every particle collided exactly once.
	CHECK(collide_total == 512u);
	// And the ring is left empty.
	CHECK(world.poll_events(evs, 512) == 0u);

	// The legacy stage steps its collisions per particle, inline with the integration: the batch
	// counter stays at zero while the collisions still happen.
	world.set_legacy_collision_stage(true);
	CHECK(world.is_legacy_collision_stage());
	REQUIRE(world.emit_burst(id, 128));
	uint32_t legacy_collide = 0;
	for (int s = 0; s < 6; ++s) {
		world.step(1.0 / 60.0);
		CHECK(world.get_physx_batches_last_frame() == 0u);
		const uint32_t got = world.poll_events(evs, 512);
		for (uint32_t i = 0; i < got; ++i) {
			if (evs[i].type == ASTRA_EVENT_COLLIDE) {
				legacy_collide++;
			}
		}
	}
	CHECK(legacy_collide == 128u);
	world.set_legacy_collision_stage(false);

	if (ps3d) {
		ps3d->free_rid(space);
	}
}

TEST_CASE("[AstraParticles] Legacy per-particle stage and batched stage give the same step") {
	// Two identical worlds: one on the legacy stage (one raycast per particle, inline with the
	// integration) and one on the batched stage (one raycast batch per emitter per pass). Deaths,
	// plane collisions, sub-emitter requests and curves over life, so every part of the step is
	// compared. The large emitter takes the worker-thread block path when the pool allows it, so
	// the batched stage is compared in both its block tail and its serial small-emitter pass.
	const uint32_t particles = 8192;
	const int steps = 120;

	AstraParticleArchetypeDesc sub_desc;
	sub_desc.name = StringName("parity_sub");
	sub_desc.max_particles = 1024;
	sub_desc.emission_rate = 0.0f;
	sub_desc.lifetime_min = 2.0f;
	sub_desc.lifetime_max = 4.0f;
	sub_desc.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY | ASTRA_BEHAVIOR_COLOR_OVER_LIFE;

	AstraParticleArchetypeDesc main_desc;
	main_desc.name = StringName("parity_main");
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

	AstraParticlesEcsWorld legacy_world;
	AstraParticlesEcsWorld batched_world;
	AstraParticlesEcsWorld *worlds[2] = { &legacy_world, &batched_world };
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
	legacy_world.set_legacy_collision_stage(true);
	CHECK_FALSE(batched_world.is_legacy_collision_stage()); // The batched stage is the default.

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
		legacy_world.step(1.0 / 60.0);
		batched_world.step(1.0 / 60.0);

		// The same particles in the same slots, in both emitters.
		for (int m = 0; m < 2; ++m) {
			const AstraParticleSoABuffer &legacy_particles = legacy_world.get_emitter(m == 0 ? main_ids[0] : sub_ids[0])->particles;
			const AstraParticleSoABuffer &batched_particles = batched_world.get_emitter(m == 0 ? main_ids[1] : sub_ids[1])->particles;
			REQUIRE(legacy_particles.count == batched_particles.count);
			_track_difference(worst, _particle_difference(legacy_particles, batched_particles), 0.0);
			compared_particles += legacy_particles.count;
		}

		// The same events, in the same order.
		const uint32_t legacy_event_count = legacy_world.poll_events(events[0].ptr(), AstraParticlesEcsWorld::MAX_EVENT_RING);
		const uint32_t batched_event_count = batched_world.poll_events(events[1].ptr(), AstraParticlesEcsWorld::MAX_EVENT_RING);
		REQUIRE(legacy_event_count == batched_event_count);
		for (uint32_t e = 0; e < legacy_event_count; ++e) {
			REQUIRE(events[0][e].type == events[1][e].type);
			REQUIRE(events[0][e].emitter_id == events[1][e].emitter_id);
			_track_difference(worst, _event_difference(events[0][e], events[1][e]), 0.0);
			if (events[0][e].type == ASTRA_EVENT_COLLIDE) {
				collision_events++;
			} else if (events[0][e].type == ASTRA_EVENT_DEATH) {
				death_events++;
			}
		}
		compared_events += legacy_event_count;
	}

	// The run had something to compare.
	CHECK(compared_particles > 500000u);
	CHECK(collision_events > 1000u);
	CHECK(death_events > 3000u);
	CHECK(worst <= BLOCK_TOLERANCE);
	print_line(vformat("[AstraParticles] Legacy per-particle stage against batched stage: %d particles over %d steps, %s particle states and %d events (%d collisions, %d deaths) compared, largest difference %s.",
			int(particles), steps, String::num_uint64(compared_particles), int(compared_events), int(collision_events), int(death_events), String::num_scientific(worst)));
}

TEST_CASE("[AstraParticles] Typed event drain keeps the order of the overflow beyond one read") {
	// 100 identical trajectories, all dying on the same step: 100 death events, more than the
	// 64 events of one read. Two equal worlds roll the same sequence; one keeps it as the
	// reference, the other drains it in chunks of 64 or less, and every chunk must come out in
	// the original order, the overflowed events included.
	AstraParticleArchetypeDesc d;
	d.name = StringName("drain_main");
	d.max_particles = 256;
	d.shape = ASTRA_SHAPE_POINT;
	d.emission_rate = 0.0f;
	d.behavior_mask = ASTRA_BEHAVIOR_FORCE_GRAVITY;
	d.lifetime_min = 0.5f;
	d.lifetime_max = 0.5f;
	d.speed_min = 1.0f;
	d.speed_max = 1.0f;
	d.initial_direction = Vector3(0.0f, -1.0f, 0.0f);

	AstraParticlesEcsWorld worlds[2];
	uint32_t ids[2] = { 0, 0 };
	for (int w = 0; w < 2; ++w) {
		worlds[w].set_headless_render_disabled(true);
		worlds[w].set_global_quality_tier(ASTRA_PARTICLE_QUALITY_EPIC);
		ids[w] = worlds[w].create_emitter(d);
		REQUIRE(ids[w] > 0u);
		for (uint32_t i = 0; i < 100; ++i) {
			const Vector3 p(float(i) * 0.1f, 0.5f, 0.0f);
			REQUIRE(worlds[w].emit_burst(ids[w], 1, &p));
		}
	}

	// Every particle ages out on the same step (0.5 s lifetime at 1/60 steps), so after step 30
	// each ring holds the whole sequence of 100 death events, unread.
	for (int s = 0; s < 30; ++s) {
		worlds[0].step(1.0 / 60.0);
		worlds[1].step(1.0 / 60.0);
	}

	LocalVector<AstraParticleEvent> ref;
	ref.resize(AstraParticlesEcsWorld::MAX_EVENT_RING);
	const uint32_t ref_count = worlds[1].poll_events(ref.ptr(), AstraParticlesEcsWorld::MAX_EVENT_RING);
	REQUIRE(ref_count == 100u);
	for (uint32_t i = 0; i < ref_count; ++i) {
		CHECK(ref[i].type == ASTRA_EVENT_DEATH);
		CHECK(ref[i].emitter_id == ids[1]);
	}

	LocalVector<AstraParticleEvent> chunk;
	chunk.resize(64);
	uint32_t taken = 0;
	// 64, then 10, then the 26 that overflowed the first read: every chunk in original order.
	const uint32_t chunk_sizes[3] = { 64, 10, 26 };
	for (int c = 0; c < 3; ++c) {
		const uint32_t got = worlds[0].poll_events(chunk.ptr(), chunk_sizes[c]);
		CHECK(got == chunk_sizes[c]);
		for (uint32_t i = 0; i < got; ++i) {
			const AstraParticleEvent &a = chunk[i];
			const AstraParticleEvent &b = ref[taken + i];
			CHECK(a.type == b.type);
			CHECK(a.emitter_id == b.emitter_id);
			CHECK(a.position.is_equal_approx(b.position));
			CHECK(a.velocity.is_equal_approx(b.velocity));
			CHECK(a.color == b.color);
		}
		taken += got;
	}
	CHECK(taken == 100u);
	// Nothing is left behind in either world.
	CHECK(worlds[0].poll_events(chunk.ptr(), 64) == 0u);
	CHECK(worlds[1].poll_events(ref.ptr(), 1) == 0u);
}

TEST_CASE("[AstraParticles] drain_events_typed and the Dictionary poll_events read the same queue") {
	AstraParticlesServer *srv = AstraParticlesServer::get_singleton();
	REQUIRE(srv != nullptr);

	// Drop whatever the earlier tests left in the shared ring: this test compares two fresh
	// sequences of its own, filtered on its own emitter ids.
	LocalVector<AstraParticleEvent> discard;
	discard.resize(AstraParticlesEcsWorld::MAX_EVENT_RING);
	while (srv->drain_events_typed(discard.ptr(), AstraParticlesEcsWorld::MAX_EVENT_RING) > 0u) {
	}

	// The server's create_emitter reads the archetype from a Dictionary (dict_to_desc), so the
	// same config goes in twice: once per run.
	Dictionary cfg;
	cfg["name"] = "wrapper_main";
	cfg["max_particles"] = 64;
	cfg["shape"] = int(ASTRA_SHAPE_POINT);
	cfg["behavior_mask"] = int64_t(ASTRA_BEHAVIOR_FORCE_GRAVITY);
	cfg["emission_rate"] = 0.0f;
	cfg["lifetime_min"] = 0.5f;
	cfg["lifetime_max"] = 0.5f;
	cfg["speed_min"] = 1.0f;
	cfg["speed_max"] = 1.0f;
	cfg["initial_direction"] = Vector3(0.0f, -1.0f, 0.0f);

	// Run 1, read back through the native typed drain.
	const uint32_t id1 = srv->create_emitter(cfg);
	REQUIRE(id1 > 0u);
	REQUIRE(srv->emit_burst(id1, 20));
	for (int s = 0; s < 30; ++s) {
		srv->step_simulation(1.0 / 60.0);
	}
	LocalVector<AstraParticleEvent> typed;
	typed.resize(64);
	const uint32_t typed_count = srv->drain_events_typed(typed.ptr(), 64);
	uint32_t typed_mine = 0;
	for (uint32_t i = 0; i < typed_count; ++i) {
		if (typed[i].emitter_id == id1) {
			typed_mine++;
		}
	}
	CHECK(typed_mine == 20u);

	// Run 2, the same scene, read back through the Dictionary wrapper of scripts.
	const uint32_t id2 = srv->create_emitter(cfg);
	REQUIRE(id2 > 0u);
	CHECK(srv->emit_burst(id2, 20));
	for (int s = 0; s < 30; ++s) {
		srv->step_simulation(1.0 / 60.0);
	}
	const TypedArray<Dictionary> dicts = srv->poll_events(64);
	uint32_t dict_mine = 0;
	for (int i = 0; i < dicts.size(); ++i) {
		const Dictionary d = dicts[i];
		if (uint32_t(int64_t(d["emitter_id"])) == id2) {
			dict_mine++;
		}
	}
	CHECK(dict_mine == 20u);
	REQUIRE(typed_mine == dict_mine);

	// The two reads of the same queue agree on every field of every event of this emitter.
	uint32_t ti = 0;
	for (int i = 0; i < dicts.size() && ti < typed_mine; ++i) {
		const Dictionary d = dicts[i];
		if (uint32_t(int64_t(d["emitter_id"])) != id2) {
			continue;
		}
		const AstraParticleEvent &ev = typed[ti];
		CHECK(ev.emitter_id == id1);
		CHECK(int(d["type"]) == int(ev.type));
		CHECK(Vector3(d["position"]) == ev.position);
		CHECK(Vector3(d["velocity"]) == ev.velocity);
		CHECK(Vector3(d["normal"]) == ev.normal);
		CHECK(Color(d["color"]) == ev.color);
		ti++;
	}

	// Both wrappers leave the queue empty.
	CHECK(srv->drain_events_typed(typed.ptr(), 64) == 0u);
	CHECK(srv->poll_events(64).is_empty());

	CHECK(srv->destroy_emitter(id1));
	CHECK(srv->destroy_emitter(id2));
}

TEST_CASE("[AstraParticles] Persistent per-emitter render buffers and one upload per frame") {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !rs->get_rendering_device()) {
		print_line("[AstraParticles] Render buffer test skipped: no real RenderingServer/RenderingDevice here.");
		return;
	}

	// Render is on: no headless flag, and a valid RID as the emitter's scenario. The sync stage
	// only checks its validity and passes it to instance_set_scenario, so any allocated RID works.
	const RID scenario = rs->mesh_create();
	CHECK(scenario.is_valid());

	AstraParticlesEcsWorld world;

	AstraParticleArchetypeDesc d;
	d.name = StringName("buffer_main");
	d.max_particles = 64;
	d.shape = ASTRA_SHAPE_POINT;
	d.emission_rate = 0.0f;
	d.behavior_mask = ASTRA_BEHAVIOR_NONE;
	d.lifetime_min = 1000.0f; // Nothing dies, so the live count stays 32 for every frame.
	d.lifetime_max = 1000.0f;
	const uint32_t id = world.create_emitter(d);
	REQUIRE(id > 0u);
	CHECK(world.set_emitter_transform(id, Transform3D(), scenario));
	REQUIRE(world.emit_burst(id, 32));

	// A ribbon trail in the same world: its vertex, color and UV storage is the second set of
	// persistent buffers.
	AstraParticleArchetypeDesc rd = d;
	rd.name = StringName("buffer_ribbon");
	rd.render_mode = ASTRA_RENDER_RIBBON_TRAIL;
	const uint32_t rid = world.create_emitter(rd);
	REQUIRE(rid > 0u);
	CHECK(world.set_emitter_transform(rid, Transform3D(), scenario));
	REQUIRE(world.emit_burst(rid, 32));

	AstraParticleEmitterAudit a;
	uint64_t mm_bytes = 0;
	uint64_t ribbon_bytes = 0;
	bool server_uploads = false;
	for (int s = 0; s < 5; ++s) {
		world.step(1.0 / 60.0);
		REQUIRE(world.get_emitter_audit(id, a));

		// The ribbon is uploaded through mesh_add_surface_from_arrays, which every server
		// answers: exactly one surface upload per frame, and the bytes are constant once the
		// trail reached its size.
		CHECK(a.ribbon_uploads_last_frame == 1u);
		if (s > 0) {
			CHECK(a.ribbon_buffer_bytes == ribbon_bytes);
		}
		ribbon_bytes = a.ribbon_buffer_bytes;

		// The multimesh upload is visible to a server that tracks instance counts (any real
		// renderer): the buffer is allocated once, at the emitter's capacity, and uploaded
		// exactly once per frame.
		if (a.multimesh_set_buffer_calls_last_frame > 0u) {
			server_uploads = true;
			CHECK(a.multimesh_set_buffer_calls_last_frame == 1u);
			if (s > 0) {
				CHECK(a.multimesh_buffer_bytes == mm_bytes);
			}
			mm_bytes = a.multimesh_buffer_bytes;
		}
	}
	if (!server_uploads) {
		print_line("[AstraParticles] The render server here does not track multimesh instance counts: the multimesh buffer bytes and its one upload per frame are asserted on a real render server.");
	} else {
		CHECK(mm_bytes == uint64_t(d.max_particles) * 16u * sizeof(float));
	}
	// A ribbon with 32 particles holds 32 segments x 2 vertices per array.
	CHECK(ribbon_bytes == uint64_t(32) * 2u * (sizeof(Vector3) + sizeof(Color) + sizeof(Vector2)));

	// The emitter's own storage holds the multimesh buffer at the allocation's full size: the
	// live 32 particles write their 16 floats each, and the rest of the buffer stays zero.
	if (server_uploads) {
		const PackedFloat32Array &buf = world.get_emitter(id)->multimesh_buffer;
		CHECK(buf.size() == int64_t(d.max_particles) * 16);
		bool tail_zero = true;
		for (int64_t f = int64_t(32) * 16; f < buf.size(); ++f) {
			if (buf[f] != 0.0f) {
				tail_zero = false;
				break;
			}
		}
		CHECK(tail_zero);
	}

	rs->free_rid(scenario);
}

} // namespace TestAstraParticles
