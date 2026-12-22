#pragma once

#include "tests/test_macros.h"

#include "../astra_voxel_abi.h"

#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/os/time.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <vector>

// astra_voxel used to hold one global mutex for the whole of every chunk mesh and save, and walked every capsule
// and box edit for every SDF sample. Meshing now copies what it reads under the lock and runs without it, and
// capsule and box edits are indexed by chunk like sphere edits.
namespace TestAstraVoxelLocking {

static AstraVoxelPlanetDesc test_planet_desc() {
	AstraVoxelPlanetDesc d = {};
	d.center_x = 0.0;
	d.center_y = -1000.0;
	d.center_z = 0.0;
	d.radius_m = 1000.0;
	d.terrain_amplitude_m = 4.0f;
	d.macro_frequency = 0.01f;
	d.cave_strength = 0.0f;
	d.base_voxel_size_m = 1.0f;
	d.chunk_span = 16;
	d.seed = 1234;
	return d;
}

struct MeshResult {
	int32_t ok = 0;
	std::vector<AstraVoxelVertex> verts;
	std::vector<int32_t> indices;
};

static MeshResult mesh(int64_t p_planet, int64_t p_cx, int64_t p_cy, int64_t p_cz, int32_t p_mode = ASTRA_VOXEL_SURFACE_NETS) {
	MeshResult r;
	r.verts.resize(16 * 16 * 16 * 2);
	r.indices.resize(16 * 16 * 16 * 18);
	int32_t vc = 0;
	int32_t ic = 0;
	r.ok = astra_voxel_mesh_chunk(p_planet, 0, p_cx, p_cy, p_cz, p_mode, r.verts.data(), (int32_t)r.verts.size(), r.indices.data(), (int32_t)r.indices.size(), &vc, &ic);
	r.verts.resize(vc);
	r.indices.resize(ic);
	return r;
}

static AstraVoxelCapsuleEditOp tunnel(double x1, double y1, double z1, double x2, double y2, double z2, float r) {
	AstraVoxelCapsuleEditOp c = {};
	c.x1 = x1;
	c.y1 = y1;
	c.z1 = z1;
	c.x2 = x2;
	c.y2 = y2;
	c.z2 = z2;
	c.radius_m = r;
	c.smoothness_m = 0.5f;
	return c;
}

static AstraVoxelBoxEditOp box(double x, double y, double z, double h, int32_t kind, float yaw = 0.0f) {
	AstraVoxelBoxEditOp b = {};
	b.center_x = x;
	b.center_y = y;
	b.center_z = z;
	b.half_x = h;
	b.half_y = h;
	b.half_z = h * 0.5;
	b.yaw_rad = yaw;
	b.smoothness_m = 0.5f;
	b.kind = kind;
	return b;
}

// The near edits go through chunk (0, -1, 0), the one that holds the surface; the far ones are 300 m and more away.
static void add_near_edits(int64_t p_planet) {
	AstraVoxelCapsuleEditOp near_tunnel = tunnel(2.0, -2.0, 8.0, 14.0, -3.0, 8.0, 1.5f);
	astra_voxel_apply_capsule_edit(p_planet, &near_tunnel, nullptr, 0);
	AstraVoxelBoxEditOp near_box = box(10.0, 0.0, 4.0, 2.0, ASTRA_VOXEL_ADD_BOX, 0.7f);
	astra_voxel_apply_box_edit(p_planet, &near_box, nullptr, 0);
}

static void add_far_edits(int64_t p_planet, int p_count) {
	for (int i = 0; i < p_count; i++) {
		const double x = 300.0 + (i % 50) * 7.0;
		const double z = -200.0 + (i / 50) * 7.0;
		AstraVoxelCapsuleEditOp t = tunnel(x, -6.0, z, x + 5.0, -8.0, z + 3.0, 1.2f);
		astra_voxel_apply_capsule_edit(p_planet, &t, nullptr, 0);
		if (i % 4 == 0) {
			AstraVoxelBoxEditOp b = box(-x, -3.0, z, 1.5, ASTRA_VOXEL_CARVE_BOX, 0.3f);
			astra_voxel_apply_box_edit(p_planet, &b, nullptr, 0);
		}
	}
}

static bool same_mesh(const MeshResult &a, const MeshResult &b) {
	return a.ok == b.ok && a.verts.size() == b.verts.size() && a.indices.size() == b.indices.size() &&
			(a.verts.empty() || memcmp(a.verts.data(), b.verts.data(), a.verts.size() * sizeof(AstraVoxelVertex)) == 0) &&
			(a.indices.empty() || memcmp(a.indices.data(), b.indices.data(), a.indices.size() * sizeof(int32_t)) == 0);
}

static double mesh_ms(int64_t p_planet, int p_runs) {
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	for (int i = 0; i < p_runs; i++) {
		mesh(p_planet, 0, -1, 0);
	}
	return double(Time::get_singleton()->get_ticks_usec() - t0) / 1000.0 / p_runs;
}

TEST_CASE("[AstraVoxel] Capsule and box edits: far edits don't change the mesh and don't slow it") {
	const AstraVoxelPlanetDesc d = test_planet_desc();
	const int64_t near_only = astra_voxel_create_planet(&d);
	const int64_t near_and_far = astra_voxel_create_planet(&d);
	add_near_edits(near_only);
	add_near_edits(near_and_far);
	add_far_edits(near_and_far, 2000);
	CHECK(astra_voxel_get_edit_count(near_and_far) == 2 + 2000 + 500);

	const MeshResult a = mesh(near_only, 0, -1, 0);
	const MeshResult b = mesh(near_and_far, 0, -1, 0);
	REQUIRE(a.ok == 1);
	CHECK(a.verts.size() > 100);
	CHECK(same_mesh(a, b));
	CHECK(same_mesh(mesh(near_only, 0, -1, 0, ASTRA_VOXEL_DUAL_CONTOURING_QEF), mesh(near_and_far, 0, -1, 0, ASTRA_VOXEL_DUAL_CONTOURING_QEF)));

	// The near edits did change the chunk.
	const int64_t untouched = astra_voxel_create_planet(&d);
	CHECK_FALSE(same_mesh(a, mesh(untouched, 0, -1, 0)));

	// Near the surface the SDF is the same point by point.
	int compared = 0;
	for (int i = 0; i < 4000; i++) {
		const double x = (i % 20) * 0.8;
		const double y = -6.0 + ((i / 20) % 10) * 1.0;
		const double z = (i / 200) * 0.8;
		int32_t ma = 0, mb = 0;
		const float sa = astra_voxel_evaluate_sdf(near_only, x, y, z, &ma);
		const float sb = astra_voxel_evaluate_sdf(near_and_far, x, y, z, &mb);
		CHECK((sa < 0.0f) == (sb < 0.0f));
		if (std::abs(sa) < 3.0f) {
			CHECK(sa == sb);
			CHECK(ma == mb);
			compared++;
		}
	}
	CHECK(compared > 500);

	const double ms_a = mesh_ms(near_only, 5);
	const double ms_b = mesh_ms(near_and_far, 5);
	MESSAGE(vformat("[AstraVoxel] Chunk mesh: %.2f ms with 2 edits, %.2f ms with 2502 (2500 far away).", ms_a, ms_b));
	CHECK(ms_b < ms_a * 1.5 + 0.5);

	astra_voxel_destroy_planet(near_only);
	astra_voxel_destroy_planet(near_and_far);
	astra_voxel_destroy_planet(untouched);
}

struct MeshLoop {
	int64_t planet = 0;
	std::atomic<bool> stop{ false };
	std::atomic<int> meshes{ 0 };
	static void run(void *p_self) {
		MeshLoop *self = static_cast<MeshLoop *>(p_self);
		while (!self->stop.load()) {
			mesh(self->planet, 0, -1, 0, ASTRA_VOXEL_DUAL_CONTOURING_QEF);
			self->meshes.fetch_add(1);
		}
	}
};

TEST_CASE("[AstraVoxel] Queries and edits from another thread don't wait for a chunk mesh") {
	const AstraVoxelPlanetDesc d = test_planet_desc();
	const int64_t planet = astra_voxel_create_planet(&d);
	add_near_edits(planet);

	const double one_mesh_ms = mesh_ms(planet, 3);

	MeshLoop loop;
	loop.planet = planet;
	Thread thread;
	thread.start(&MeshLoop::run, &loop);
	while (loop.meshes.load() == 0) {
		OS::get_singleton()->delay_usec(100);
	}

	std::vector<double> waits;
	for (int i = 0; i < 300; i++) {
		const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
		int32_t m = 0;
		astra_voxel_evaluate_sdf(planet, 4.0, -1.0, 4.0, &m);
		if (i % 10 == 0) {
			// Edits far from the chunk, while it is being meshed.
			AstraVoxelCapsuleEditOp t = tunnel(500.0 + i, -5.0, 0.0, 503.0 + i, -5.0, 0.0, 1.0f);
			astra_voxel_apply_capsule_edit(planet, &t, nullptr, 0);
		}
		waits.push_back(double(Time::get_singleton()->get_ticks_usec() - t0) / 1000.0);
		OS::get_singleton()->delay_usec(200);
	}
	loop.stop.store(true);
	thread.wait_to_finish();

	std::sort(waits.begin(), waits.end());
	const double p95 = waits[waits.size() * 95 / 100];
	MESSAGE(vformat("[AstraVoxel] One chunk mesh %.2f ms; query + edit while meshing: p95 %.3f ms, max %.3f ms, over %d meshes.", one_mesh_ms, p95, waits.back(), loop.meshes.load()));
	CHECK(loop.meshes.load() > 0);
	CHECK(p95 < one_mesh_ms * 0.25);

	astra_voxel_destroy_planet(planet);
}

} // namespace TestAstraVoxelLocking
