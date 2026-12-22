#pragma once

#include "tests/test_macros.h"

#include "../astra_physx_abi.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_manager.h"

#include <cmath>

// A streamed terrain chunk's concave shape used to be cooked inside shape_set_data, on the calling (main) thread:
// ~17% of main-thread samples in combat. astra_physx_cook_triangle_mesh cooks it on any thread; shape_set_data then
// only loads the bytes. The collision must be the same as cooking in place.
namespace TestAstraPhysXPrecookedMesh {

// A bumpy 33 x 33 grid, 2048 triangles, close to a streamed chunk (~2,200).
static Vector<Vector3> chunk_faces() {
	const int n = 32;
	const float cell = 1.0f;
	auto h = [](float x, float z) { return 0.6f * std::sin(x * 0.7f) * std::cos(z * 0.5f) + 0.2f * std::sin(x * z * 0.05f); };
	Vector<Vector3> faces;
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const float x0 = (x - n / 2) * cell, x1 = x0 + cell, z0 = (z - n / 2) * cell, z1 = z0 + cell;
			const Vector3 a(x0, h(x0, z0), z0), b(x1, h(x1, z0), z0), c(x1, h(x1, z1), z1), d(x0, h(x0, z1), z1);
			// Godot winding (clockwise seen from above).
			faces.push_back(a);
			faces.push_back(b);
			faces.push_back(c);
			faces.push_back(a);
			faces.push_back(c);
			faces.push_back(d);
		}
	}
	return faces;
}

struct CookJob {
	Vector<float> xyz;
	Vector<uint8_t> bytes;
	int32_t size = 0;
};

static void cook_thread(void *p_userdata) {
	CookJob *job = static_cast<CookJob *>(p_userdata);
	job->bytes.resize(1 << 20);
	job->size = astra_physx_cook_triangle_mesh(job->xyz.ptr(), job->xyz.size() / 3, 1, job->bytes.ptrw(), job->bytes.size());
}

TEST_CASE("[AstraPhysXAbi] A triangle mesh cooked on another thread loads with the same collision") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const StringName setting = "physics/3d/run_on_separate_thread";
	const Variant old_value = settings->has_setting(setting) ? settings->get_setting(setting) : Variant(false);
	settings->set_setting(setting, false);
	PhysicsServer3D *server = PhysicsServer3DManager::get_singleton()->new_server("PhysX");
	settings->set_setting(setting, old_value);
	REQUIRE(server != nullptr);
	server->init();
	server->set_active(true);

	const Vector<Vector3> faces = chunk_faces();
	CookJob job;
	job.xyz.resize(faces.size() * 3);
	for (int i = 0; i < faces.size(); i++) {
		job.xyz.write[i * 3 + 0] = faces[i].x;
		job.xyz.write[i * 3 + 1] = faces[i].y;
		job.xyz.write[i * 3 + 2] = faces[i].z;
	}
	Thread thread;
	thread.start(cook_thread, &job);
	thread.wait_to_finish();
	REQUIRE(job.size > 0);
	REQUIRE(job.size <= job.bytes.size());
	PackedByteArray cooked;
	cooked.resize(job.size);
	memcpy(cooked.ptrw(), job.bytes.ptr(), job.size);
	// Too small a buffer: nothing written, the size returned.
	uint8_t tiny[4] = { 7, 7, 7, 7 };
	CHECK(astra_physx_cook_triangle_mesh(job.xyz.ptr(), job.xyz.size() / 3, 1, tiny, 4) == job.size);
	CHECK(tiny[0] == 7);

	Dictionary plain;
	plain["faces"] = faces;
	plain["backface_collision"] = true;
	Dictionary precooked = plain.duplicate();
	precooked["cooked"] = cooked;

	RID spaces[2];
	RID shapes[2];
	RID bodies[2];
	uint64_t set_usec[2] = {};
	for (int k = 0; k < 2; k++) {
		spaces[k] = server->space_create();
		server->space_set_active(spaces[k], true);
		shapes[k] = server->concave_polygon_shape_create();
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		server->shape_set_data(shapes[k], k == 0 ? plain : precooked);
		set_usec[k] = OS::get_singleton()->get_ticks_usec() - t0;
		bodies[k] = server->body_create();
		server->body_set_mode(bodies[k], PS3DE::BODY_MODE_STATIC);
		server->body_add_shape(bodies[k], shapes[k]);
		server->body_set_space(bodies[k], spaces[k]);
	}
	MESSAGE(vformat("shape_set_data, 2048 tris + back faces: cooked in place %.3f ms, precooked load %.3f ms", set_usec[0] / 1000.0, set_usec[1] / 1000.0));
	// The data reads back as the faces, without the bytes.
	const Dictionary back = server->shape_get_data(shapes[1]);
	CHECK_FALSE(back.has("cooked"));
	CHECK(back.get("faces", Variant()) == Variant(faces));

	// The same rays, from above and from below (back faces), hit the same points with the same normals.
	const int rays = 400;
	LocalVector<AstraRayQuery> queries;
	queries.resize(rays);
	for (int i = 0; i < rays; i++) {
		AstraRayQuery q = {};
		const float x = -15.0f + 30.0f * float(i % 20) / 19.0f + 0.137f;
		const float z = -15.0f + 30.0f * float(i / 20 % 20) / 19.0f - 0.071f;
		const bool up = (i % 3) == 0;
		q.origin = { x, up ? -5.0f : 5.0f, z };
		q.direction = { 0.0f, up ? 1.0f : -1.0f, 0.0f };
		q.max_distance = 20.0f;
		q.collision_mask = 0xFFFFFFFFu;
		q.flags = ASTRA_RAY_INCLUDE_HEIGHTFIELDS | ASTRA_RAY_INCLUDE_DYNAMIC_BODIES;
		queries[i] = q;
	}
	LocalVector<AstraRayHitResult> hits[2];
	int32_t counts[2] = {};
	for (int k = 0; k < 2; k++) {
		hits[k].resize(rays);
		counts[k] = astra_physx_raycast_batch(spaces[k].get_id(), queries.ptr(), hits[k].ptr(), rays);
	}
	CHECK(counts[0] == rays);
	CHECK(counts[1] == counts[0]);
	int same = 0;
	for (int i = 0; i < rays; i++) {
		const AstraRayHitResult &a = hits[0][i];
		const AstraRayHitResult &b = hits[1][i];
		same += (a.flags == b.flags && a.distance == b.distance && a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z && a.normal.x == b.normal.x && a.normal.y == b.normal.y && a.normal.z == b.normal.z) ? 1 : 0;
	}
	CHECK(same == rays);

	for (int k = 0; k < 2; k++) {
		server->free_rid(bodies[k]);
		server->free_rid(shapes[k]);
		server->free_rid(spaces[k]);
	}
	server->finish();
	memdelete(server);
}

} // namespace TestAstraPhysXPrecookedMesh
