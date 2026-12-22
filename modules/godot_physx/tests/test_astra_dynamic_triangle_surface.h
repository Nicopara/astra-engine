#pragma once

// Astra tests for the vendored godot_physx module (this folder is not in the upstream module).

#include "tests/test_macros.h"

#include "../nodes/astra_dynamic_triangle_surface.h"

#include "core/math/random_pcg.h"
#include "servers/rendering/rendering_server.h"

#include <cstring>

// The MPM fluid isosurface used to be rebuilt with mesh_clear + mesh_add_surface_from_arrays on every re-mesh (every
// 3rd step). AstraDynamicTriangleSurface writes it in place instead; its packing must be byte for byte what the
// RenderingServer builds from the same arrays, or the GPU would read garbage.
namespace TestAstraDynamicTriangleSurface {

static void random_soup(int p_count, PackedVector3Array &r_verts, PackedVector3Array &r_normals) {
	RandomPCG rng(42);
	r_verts.resize(p_count);
	r_normals.resize(p_count);
	for (int i = 0; i < p_count; i++) {
		r_verts.write[i] = Vector3(rng.randf() * 20 - 10, rng.randf() * 5, rng.randf() * 20 - 10);
		Vector3 n(rng.randf() * 2 - 1, rng.randf() * 2 - 1, rng.randf() * 2 - 1);
		if (n.length_squared() < 1e-4f) {
			n = Vector3(0, 1, 0);
		}
		r_normals.write[i] = n.normalized();
	}
	// Axis-aligned normals hit the encoders' edge cases.
	r_normals.write[0] = Vector3(0, 1, 0);
	r_normals.write[1] = Vector3(0, -1, 0);
	r_normals.write[2] = Vector3(1, 0, 0);
	r_normals.write[3] = Vector3(0, 0, -1);
}

TEST_CASE("[AstraPhysX] Dynamic triangle surface: packing matches mesh_create_surface_data_from_arrays") {
	RenderingServer *rs = RenderingServer::get_singleton();
	REQUIRE(rs != nullptr);
	const int n = 3000;
	PackedVector3Array verts;
	PackedVector3Array normals;
	random_soup(n, verts, normals);

	Array arrays;
	arrays.resize(RSE::ARRAY_MAX);
	arrays[RSE::ARRAY_VERTEX] = verts;
	arrays[RSE::ARRAY_NORMAL] = normals;
	RenderingServerTypes::SurfaceData sd;
	REQUIRE(rs->mesh_create_surface_data_from_arrays(&sd, RSE::PRIMITIVE_TRIANGLES, arrays, Array(), Dictionary(), RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE) == OK);
	CHECK((sd.format & AstraDynamicTriangleSurface::FORMAT) == AstraDynamicTriangleSurface::FORMAT);
	CHECK(sd.attribute_data.is_empty());

	uint32_t offsets[RSE::ARRAY_MAX];
	uint32_t vsize = 0, nsize = 0, asize = 0, ssize = 0;
	rs->mesh_surface_make_offsets_from_format(AstraDynamicTriangleSurface::FORMAT, n, 0, offsets, vsize, nsize, asize, ssize);
	Vector<uint8_t> mine;
	mine.resize((int64_t)(vsize + nsize) * n);
	memset(mine.ptrw(), 0xAB, mine.size());
	AstraDynamicTriangleSurface::pack(mine.ptrw(), n, offsets, vsize, nsize, verts.ptr(), normals.ptr(), 0, n);
	REQUIRE(mine.size() == sd.vertex_data.size());
	CHECK(memcmp(mine.ptr(), sd.vertex_data.ptr(), mine.size()) == 0);
}

TEST_CASE("[AstraPhysX] Dynamic triangle surface: rebuilt only when outgrown, the tail collapses") {
	RenderingServer *rs = RenderingServer::get_singleton();
	REQUIRE(rs != nullptr);
	const RID mesh = rs->mesh_create();
	PackedVector3Array verts;
	PackedVector3Array normals;
	random_soup(6000, verts, normals);

	AstraDynamicTriangleSurface surface;
	CHECK(surface.update(rs, mesh, verts.ptr(), normals.ptr(), 900));
	CHECK(surface.get_capacity() == 1024);
	CHECK_FALSE(surface.update(rs, mesh, verts.ptr(), normals.ptr(), 600));
	CHECK_FALSE(surface.update(rs, mesh, verts.ptr(), normals.ptr(), 1023));
	CHECK(surface.get_rebuild_count() == 1);
	CHECK(surface.update(rs, mesh, verts.ptr(), normals.ptr(), 3000));
	CHECK(surface.get_capacity() == 4096);
	CHECK(surface.get_rebuild_count() == 2);

	// Down to 300: vertices 300..2999 collapse to the origin, the first 300 are the soup's.
	CHECK_FALSE(surface.update(rs, mesh, verts.ptr(), normals.ptr(), 300));
	const float *pos = reinterpret_cast<const float *>(surface.get_vertex_bytes().ptr());
	CHECK(Vector3(pos[299 * 3], pos[299 * 3 + 1], pos[299 * 3 + 2]) == verts[299]);
	bool tail_zero = true;
	for (int i = 300; i < 3000; i++) {
		tail_zero = tail_zero && pos[i * 3] == 0.0f && pos[i * 3 + 1] == 0.0f && pos[i * 3 + 2] == 0.0f;
	}
	CHECK(tail_zero);
	CHECK_FALSE(surface.update(rs, mesh, verts.ptr(), normals.ptr(), 0));
	CHECK(surface.get_rebuild_count() == 2);

	rs->free_rid(mesh);
}

} // namespace TestAstraDynamicTriangleSurface
