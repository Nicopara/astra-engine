#pragma once

#include "tests/test_macros.h"

#include "../astra_ballistics_server.h"
#include "../astra_camera_stack.h"
#include "../astra_gpu_uniform_bus.h"

#include "servers/rendering/rendering_server.h"

// Per-frame cost fixes from the Dec 10 perf audit (docs/astra_engine_perf_audit.md): the behaviour must stay the
// same while the allocations and scans go away.
namespace TestAstraCorePerf {

TEST_CASE("[AstraCore] Uniform bus: a name queued again keeps its slot and takes the last value") {
	AstraGpuUniformBus bus;
	bus.begin_frame(1);
	CHECK(bus.queue(StringName("a"), 1));
	CHECK(bus.queue(StringName("b"), 2));
	CHECK(bus.queue(StringName("a"), 3));
	CHECK(bus.get_pending_count() == 2);

	// Many names: still one entry each.
	for (int i = 0; i < 2000; i++) {
		bus.queue(StringName(vformat("p%d", i % 500)), i);
	}
	CHECK(bus.get_pending_count() == 502);

	// A new frame starts empty, and the index starts empty with it.
	bus.begin_frame(2);
	CHECK(bus.get_pending_count() == 0);
	CHECK(bus.queue(StringName("a"), 4));
	CHECK(bus.get_pending_count() == 1);
}

TEST_CASE("[AstraCore] Ballistics: the transform buffer is reused between steps") {
	RenderingServer *rs = RenderingServer::get_singleton();
	REQUIRE(rs != nullptr);
	const RID mm = rs->multimesh_create();
	rs->multimesh_allocate_data(mm, 4, RSE::MULTIMESH_TRANSFORM_3D);

	AstraBallisticsServer server;
	server.configure(16, 128.0);
	for (int i = 0; i < 4; i++) {
		server.add_projectile(Vector3i(), Vector3(i, 10, 0), Vector3(0, 0, -100), 0.00762f, 0.0f, 0.0f);
	}
	server.step_with_raycasts(RID(), 1.0 / 60.0, Vector3i(), UINT32_MAX, mm, 1.0f, false);
	CHECK(server.get_render_buffer_resize_count() == 1);
	for (int i = 0; i < 10; i++) {
		server.step_with_raycasts(RID(), 1.0 / 60.0, Vector3i(), UINT32_MAX, mm, 1.0f, false);
	}
	CHECK(server.get_render_buffer_resize_count() == 1);
	CHECK(server.get_alive_count() == 4);

	// The pool grows: one resize, then reuse again.
	server.add_projectile(Vector3i(), Vector3(), Vector3(0, 0, -100));
	server.step_with_raycasts(RID(), 1.0 / 60.0, Vector3i(), UINT32_MAX, mm, 1.0f, false);
	server.step_with_raycasts(RID(), 1.0 / 60.0, Vector3i(), UINT32_MAX, mm, 1.0f, false);
	CHECK(server.get_render_buffer_resize_count() == 2);

	rs->free_rid(mm);
}

TEST_CASE("[AstraCore] Camera stack: advance and the getters give what step's Dictionary gives") {
	Ref<AstraCameraStack> a;
	a.instantiate();
	Ref<AstraCameraStack> b;
	b.instantiate();
	for (Ref<AstraCameraStack> s : { a, b }) {
		s->set_origin(100.0, 0.0, 100.0);
		s->reset_pose(100.0, 50.0, 100.0, Quaternion(), 70.0f);
		s->set_mode_target(AstraCameraStack::MODE_ORBIT, 110.0, 2000.0, 90.0, Quaternion(Vector3(0, 1, 0), 0.5f), 60.0f, 1.0f);
	}
	Dictionary d;
	for (int i = 0; i < 30; i++) {
		d = a->step(1.0 / 60.0);
		b->advance(1.0 / 60.0);
	}
	CHECK(Vector3(d["local_position"]) == b->get_local_position());
	CHECK(Quaternion(d["rotation"]) == b->get_rotation());
	CHECK(float(d["fov"]) == b->get_fov());
	CHECK(Vector2(d["clip"]) == b->get_clip());
	CHECK(b->get_local_position().y > 0.0f);
}

} // namespace TestAstraCorePerf
