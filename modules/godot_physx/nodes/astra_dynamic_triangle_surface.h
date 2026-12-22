#pragma once

// Astra (not in the vendored upstream module): a triangle-soup surface that is rebuilt only when it outgrows its
// capacity and otherwise written in place, for meshes that change every few frames (the MPM fluid isosurface).

#include "core/math/aabb.h"
#include "core/templates/rid.h"
#include "core/templates/vector.h"
#include "servers/rendering/rendering_server_enums.h"

class RenderingServer;

class AstraDynamicTriangleSurface {
public:
	// Positions plus normals (and the tangent the RenderingServer derives from each normal), uncompressed: the
	// format mesh_add_surface_from_arrays builds for a VERTEX + NORMAL array.
	static constexpr uint64_t FORMAT = RSE::ARRAY_FORMAT_VERTEX | RSE::ARRAY_FORMAT_NORMAL | RSE::ARRAY_FORMAT_TANGENT | RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE;

	// Writes p_count vertices (whole triangles) into the mesh's surface 0. When they don't fit, the surface is rebuilt
	// for the next power of two (at least 1024 vertices), rounded down to a multiple of 3 so the triangle list draws,
	// and the caller must set the surface's material again (returns true). Vertices past p_count that the last update
	// drew collapse to zero-area triangles. p_count == 0 hides everything without freeing the surface, and does
	// nothing before the first surface exists. Returns true when the surface was rebuilt.
	bool update(RenderingServer *p_rs, RID p_mesh, const Vector3 *p_vertices, const Vector3 *p_normals, int p_count);
	void reset() {
		capacity = 0;
		written = 0;
		vertex_bytes = Vector<uint8_t>();
	}

	// Packs vertices [p_from, p_to) as _surface_set_data does for FORMAT with p_capacity vertices (tests compare it
	// with RenderingServer::mesh_create_surface_data_from_arrays).
	static void pack(uint8_t *r_bytes, int p_capacity, const uint32_t *p_offsets, uint32_t p_vertex_size, uint32_t p_normal_size, const Vector3 *p_vertices, const Vector3 *p_normals, int p_from, int p_to);

	int get_capacity() const { return capacity; }
	uint64_t get_rebuild_count() const { return rebuilds; }
	uint64_t get_upload_count() const { return uploads; }
	const Vector<uint8_t> &get_vertex_bytes() const { return vertex_bytes; }

private:
	int capacity = 0;
	int written = 0;
	uint64_t rebuilds = 0;
	uint64_t uploads = 0;
	uint32_t offsets[RSE::ARRAY_MAX] = {};
	uint32_t vertex_size = 0;
	uint32_t normal_size = 0;
	Vector<uint8_t> vertex_bytes;
};
