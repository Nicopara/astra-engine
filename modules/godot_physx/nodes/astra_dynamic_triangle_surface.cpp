#include "astra_dynamic_triangle_surface.h"

#include "core/math/math_funcs_binary.h"
#include "core/variant/array.h"
#include "servers/rendering/rendering_server.h"

#include <cstring>

static inline void write_oct16(uint8_t *r_dst, const Vector2 &p_oct, bool p_sanitize) {
	uint16_t v[2] = {
		(uint16_t)CLAMP(p_oct.x * 65535, 0, 65535),
		(uint16_t)CLAMP(p_oct.y * 65535, 0, 65535),
	};
	if (p_sanitize && v[0] == 0 && v[1] == 65535) {
		v[0] = 65535; // As _surface_set_data: (0, 1) and (1, 1) decode alike, (0, 1) breaks compression detection.
	}
	memcpy(r_dst, v, 4);
}

void AstraDynamicTriangleSurface::pack(uint8_t *r_bytes, int p_capacity, const uint32_t *p_offsets, uint32_t p_vertex_size, uint32_t p_normal_size, const Vector3 *p_vertices, const Vector3 *p_normals, int p_from, int p_to) {
	(void)p_capacity;
	for (int i = p_from; i < p_to; i++) {
		const float pos[3] = { (float)p_vertices[i].x, (float)p_vertices[i].y, (float)p_vertices[i].z };
		memcpy(r_bytes + p_offsets[RSE::ARRAY_VERTEX] + (size_t)i * p_vertex_size, pos, sizeof(pos));
		const Vector3 &n = p_normals[i];
		write_oct16(r_bytes + p_offsets[RSE::ARRAY_NORMAL] + (size_t)i * p_normal_size, n.octahedron_encode(), false);
		// The tangent _surface_set_data generates when a normal comes without one.
		const Vector3 tan = Vector3(n.z, -n.x, n.y).cross(n.normalized()).normalized();
		write_oct16(r_bytes + p_offsets[RSE::ARRAY_TANGENT] + (size_t)i * p_normal_size, tan.octahedron_tangent_encode(1.0), true);
	}
}

bool AstraDynamicTriangleSurface::update(RenderingServer *p_rs, RID p_mesh, const Vector3 *p_vertices, const Vector3 *p_normals, int p_count) {
	if (!p_rs || !p_mesh.is_valid() || p_count < 0) {
		return false;
	}
	if (capacity == 0 && p_count == 0) {
		return false; // Nothing to hide yet, and no surface 0 to write to.
	}
	bool rebuilt = false;
	if (p_count > capacity) {
		int cap = (int)Math::next_power_of_2((uint32_t)MAX(p_count, 1024));
		// A triangle list draws a multiple of 3 vertices or nothing ("Vertex amount ... must be a multiple of ... (3)"),
		// and a power of two never is one. p_count is whole triangles, so it still fits.
		cap -= cap % 3;
		PackedVector3Array verts;
		PackedVector3Array normals;
		verts.resize(cap);
		normals.resize(cap);
		verts.fill(Vector3());
		normals.fill(Vector3(0, 1, 0));
		Array arrays;
		arrays.resize(RSE::ARRAY_MAX);
		arrays[RSE::ARRAY_VERTEX] = verts;
		arrays[RSE::ARRAY_NORMAL] = normals;
		p_rs->mesh_clear(p_mesh);
		p_rs->mesh_add_surface_from_arrays(p_mesh, RSE::PRIMITIVE_TRIANGLES, arrays, Array(), Dictionary(), RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE);

		uint32_t attrib_size = 0, skin_size = 0;
		p_rs->mesh_surface_make_offsets_from_format(FORMAT, cap, 0, offsets, vertex_size, normal_size, attrib_size, skin_size);
		vertex_bytes.resize((int64_t)(vertex_size + normal_size) * cap);
		pack(vertex_bytes.ptrw(), cap, offsets, vertex_size, normal_size, verts.ptr(), normals.ptr(), 0, cap);
		capacity = cap;
		written = 0;
		rebuilds++;
		rebuilt = true;
	}

	uint8_t *w = vertex_bytes.ptrw();
	pack(w, capacity, offsets, vertex_size, normal_size, p_vertices, p_normals, 0, p_count);
	if (written > p_count) {
		// Collapse what the last update drew past the new count (a zero-area triangle draws nothing).
		for (int i = p_count; i < written; i++) {
			memset(w + offsets[RSE::ARRAY_VERTEX] + (size_t)i * vertex_size, 0, 3 * sizeof(float));
		}
	}
	written = p_count;

	AABB bounds;
	for (int i = 0; i < p_count; i++) {
		if (i == 0) {
			bounds = AABB(p_vertices[0], Vector3());
		} else {
			bounds.expand_to(p_vertices[i]);
		}
	}
	// The whole buffer goes up (copy-on-write: no copy here); positions and normals are separate regions of it.
	p_rs->mesh_surface_update_vertex_region(p_mesh, 0, 0, vertex_bytes);
	uploads++;
	p_rs->mesh_set_custom_aabb(p_mesh, bounds);
	return rebuilt;
}
