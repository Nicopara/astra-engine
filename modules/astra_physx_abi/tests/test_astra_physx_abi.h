#pragma once

#include "tests/test_macros.h"

#include "../astra_physx_abi.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_manager.h"

#include <atomic>

// The ABI queries run on the physics server thread (run_on_physics_thread with p_wait = true). These tests call them
// from threads that are not that thread, the case the Dec 22 review said returned empty results, and check that the
// results are there when the call returns.
namespace TestAstraPhysXAbi {

// A static 10 x 1 x 10 box whose top is at y = 0.
struct AbiTestWorld {
	PhysicsServer3D *server = nullptr;
	RID space;
	RID shape;
	RID body;

	explicit AbiTestWorld(bool p_threaded) {
		ProjectSettings *settings = ProjectSettings::get_singleton();
		const StringName setting = "physics/3d/run_on_separate_thread";
		const Variant old_value = settings->has_setting(setting) ? settings->get_setting(setting) : Variant(false);
		settings->set_setting(setting, p_threaded);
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
		server->shape_set_data(shape, Vector3(5.0, 0.5, 5.0));
		body = server->body_create();
		server->body_set_mode(body, PS3DE::BODY_MODE_STATIC);
		server->body_add_shape(body, shape);
		server->body_set_state(body, PS3DE::BODY_STATE_TRANSFORM, Transform3D(Basis(), Vector3(0.0, -0.5, 0.0)));
		server->body_set_space(body, space);
	}

	// What a frame does for the physics server's command queue: without a physics thread, sync() runs what other
	// threads queued.
	void pump() {
		server->sync();
		server->flush_queries();
		server->end_sync();
	}

	~AbiTestWorld() {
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

static AstraRayQuery down_ray(float p_x, float p_z) {
	AstraRayQuery q = {};
	q.origin = { p_x, 5.0f, p_z };
	q.direction = { 0.0f, -1.0f, 0.0f };
	q.max_distance = 10.0f;
	q.collision_mask = 0xFFFFFFFFu;
	q.flags = ASTRA_RAY_INCLUDE_HEIGHTFIELDS | ASTRA_RAY_INCLUDE_DYNAMIC_BODIES;
	return q;
}

static constexpr int RAY_COUNT = 4;

struct RayThreadData {
	uint64_t space = 0;
	AstraRayQuery queries[RAY_COUNT] = {};
	AstraRayHitResult results[RAY_COUNT] = {};
	int32_t hit_count = -100;
	std::atomic<bool> done{ false };
};

static void ray_thread_func(void *p_userdata) {
	RayThreadData *data = static_cast<RayThreadData *>(p_userdata);
	data->hit_count = astra_physx_raycast_batch(data->space, data->queries, data->results, RAY_COUNT);
	data->done.store(true);
}

static void check_hits(const RayThreadData &p_data) {
	// The last ray starts past the edge of the box.
	CHECK(p_data.hit_count == RAY_COUNT - 1);
	for (int i = 0; i < RAY_COUNT - 1; i++) {
		CHECK(p_data.results[i].flags != 0u);
		CHECK(p_data.results[i].position.y == doctest::Approx(0.0f).epsilon(0.001));
		CHECK(p_data.results[i].distance == doctest::Approx(5.0f).epsilon(0.001));
		CHECK(p_data.results[i].normal.y == doctest::Approx(1.0f).epsilon(0.001));
	}
	CHECK(p_data.results[RAY_COUNT - 1].flags == 0u);
}

// Runs the batch on a thread of its own while this thread keeps pumping the physics server, as the main thread does
// every frame, and checks the results the call returned.
static void run_batch_off_thread(AbiTestWorld &p_world) {
	RayThreadData data;
	data.space = p_world.space.get_id();
	data.queries[0] = down_ray(0.0f, 0.0f);
	data.queries[1] = down_ray(2.0f, -3.0f);
	data.queries[2] = down_ray(-4.0f, 4.0f);
	data.queries[3] = down_ray(20.0f, 0.0f);

	Thread thread;
	thread.start(ray_thread_func, &data);
	const uint64_t start_ms = OS::get_singleton()->get_ticks_msec();
	bool timed_out = false;
	while (!data.done.load()) {
		p_world.pump();
		OS::get_singleton()->delay_usec(200);
		if (!timed_out && OS::get_singleton()->get_ticks_msec() - start_ms > 10000) {
			timed_out = true;
		}
	}
	thread.wait_to_finish();
	CHECK_FALSE(timed_out);
	check_hits(data);
}

TEST_CASE("[AstraPhysXAbi] Raycast batch from a non-physics thread returns its hits, physics on the main thread") {
	AbiTestWorld world(false);
	REQUIRE(world.server != nullptr);
	REQUIRE(astra_physx_abi_version() != 0u);

	run_batch_off_thread(world);

	// The main thread may touch the scene here, so the call runs at once.
	RayThreadData main_data;
	main_data.queries[0] = down_ray(0.0f, 0.0f);
	main_data.queries[1] = down_ray(2.0f, -3.0f);
	main_data.queries[2] = down_ray(-4.0f, 4.0f);
	main_data.queries[3] = down_ray(20.0f, 0.0f);
	main_data.hit_count = astra_physx_raycast_batch(world.space.get_id(), main_data.queries, main_data.results, RAY_COUNT);
	check_hits(main_data);
}

TEST_CASE("[AstraPhysXAbi] Raycast batch from non-physics threads returns its hits, physics on its own thread") {
	AbiTestWorld world(true);
	REQUIRE(world.server != nullptr);
	REQUIRE(astra_physx_abi_version() != 0u);

	run_batch_off_thread(world);

	// The main thread outside physics process: queued behind the physics thread's commands, then waited for.
	RayThreadData main_data;
	main_data.queries[0] = down_ray(0.0f, 0.0f);
	main_data.queries[1] = down_ray(2.0f, -3.0f);
	main_data.queries[2] = down_ray(-4.0f, 4.0f);
	main_data.queries[3] = down_ray(20.0f, 0.0f);
	main_data.hit_count = astra_physx_raycast_batch(world.space.get_id(), main_data.queries, main_data.results, RAY_COUNT);
	check_hits(main_data);
}

TEST_CASE("[AstraPhysXAbi] A ray with no static or dynamic flag hits nothing") {
	AbiTestWorld world(false);
	REQUIRE(world.server != nullptr);

	AstraRayQuery q = down_ray(0.0f, 0.0f);
	q.flags = 0u;
	AstraRayHitResult hit = {};
	CHECK(astra_physx_raycast_batch(world.space.get_id(), &q, &hit, 1) == 0);
	CHECK(hit.flags == 0u);
}

} // namespace TestAstraPhysXAbi
