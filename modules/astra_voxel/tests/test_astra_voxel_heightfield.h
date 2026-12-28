#pragma once

#include "tests/test_macros.h"

#include "../astra_voxel_abi.h"
#include "../astra_voxel_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

// Differential test comparing the 2D column fast path of astra_voxel_mesh_heightfield_chunk
// against the legacy 3D surface nets path bit for bit.
namespace TestAstraVoxelHeightfield {

struct HfOutput {
	int32_t ok = 0;
	int32_t vc = 0;
	int32_t ic = 0;
	int32_t cc = 0;
	std::vector<AstraVoxelVertex> verts;
	std::vector<int32_t> indices;
	std::vector<float> collider;
	std::vector<float> heightmap;
};

static HfOutput run_mesher(
		const AstraVoxelHeightfieldChunkDesc &p_desc,
		int32_t p_max_verts,
		int32_t p_max_indices,
		int32_t p_max_collider_floats,
		int32_t p_max_hm_samples,
		bool p_use_fast) {
	const int32_t prev = astra_voxel_internal::get_heightfield_fast_path_override();
	astra_voxel_internal::set_heightfield_fast_path_override(p_use_fast ? 1 : 0);

	HfOutput out;
	out.verts.resize((size_t)std::max(1, p_max_verts));
	out.indices.resize((size_t)std::max(1, p_max_indices));
	out.collider.resize((size_t)std::max(1, p_max_collider_floats));
	out.heightmap.resize((size_t)std::max(1, p_max_hm_samples));

	// Fill sentinels so buffer overruns or unintended writes on rejected calls are caught.
	memset(out.verts.data(), 0xA5, out.verts.size() * sizeof(AstraVoxelVertex));
	memset(out.indices.data(), 0x5A, out.indices.size() * sizeof(int32_t));
	memset(out.collider.data(), 0x3C, out.collider.size() * sizeof(float));
	memset(out.heightmap.data(), 0xC3, out.heightmap.size() * sizeof(float));

	out.ok = astra_voxel_mesh_heightfield_chunk(
			&p_desc,
			p_max_verts > 0 ? out.verts.data() : nullptr,
			p_max_verts,
			&out.vc,
			p_max_indices > 0 ? out.indices.data() : nullptr,
			p_max_indices,
			&out.ic,
			p_max_collider_floats > 0 ? out.collider.data() : nullptr,
			p_max_collider_floats,
			&out.cc,
			p_max_hm_samples > 0 ? out.heightmap.data() : nullptr,
			p_max_hm_samples);

	astra_voxel_internal::set_heightfield_fast_path_override(prev);
	return out;
}

static bool outputs_identical(const HfOutput &a, const HfOutput &b, int32_t p_hm_count, const char *p_label) {
	if (a.ok != b.ok || a.vc != b.vc || a.ic != b.ic || a.cc != b.cc) {
		MESSAGE(p_label, ": meta mismatch fast=(", a.ok, ",", a.vc, ",", a.ic, ",", a.cc, ") old=(", b.ok, ",", b.vc, ",", b.ic, ",", b.cc, ")");
		return false;
	}
	if (a.vc > 0 && memcmp(a.verts.data(), b.verts.data(), (size_t)a.vc * sizeof(AstraVoxelVertex)) != 0) {
		for (int32_t i = 0; i < a.vc; ++i) {
			if (memcmp(&a.verts[i], &b.verts[i], sizeof(AstraVoxelVertex)) != 0) {
				MESSAGE(p_label, ": vertex ", i, " differs");
				break;
			}
		}
		return false;
	}
	if (a.ic > 0 && memcmp(a.indices.data(), b.indices.data(), (size_t)a.ic * sizeof(int32_t)) != 0) {
		MESSAGE(p_label, ": index buffer differs");
		return false;
	}
	if (a.cc > 0 && memcmp(a.collider.data(), b.collider.data(), (size_t)a.cc * sizeof(float)) != 0) {
		MESSAGE(p_label, ": collider buffer differs");
		return false;
	}
	if (p_hm_count > 0 && memcmp(a.heightmap.data(), b.heightmap.data(), (size_t)p_hm_count * sizeof(float)) != 0) {
		MESSAGE(p_label, ": heightmap buffer differs");
		return false;
	}
	// Verify unused sentinel tails also match (neither path wrote past reported counts).
	if (a.verts.size() != b.verts.size() || memcmp(a.verts.data(), b.verts.data(), a.verts.size() * sizeof(AstraVoxelVertex)) != 0) {
		MESSAGE(p_label, ": vertex tail differs");
		return false;
	}
	if (a.indices.size() != b.indices.size() || memcmp(a.indices.data(), b.indices.data(), a.indices.size() * sizeof(int32_t)) != 0) {
		MESSAGE(p_label, ": index tail differs");
		return false;
	}
	if (a.collider.size() != b.collider.size() || memcmp(a.collider.data(), b.collider.data(), a.collider.size() * sizeof(float)) != 0) {
		MESSAGE(p_label, ": collider tail differs");
		return false;
	}
	return true;
}

static void fill_synthetic(
		int32_t p_side,
		int32_t p_pattern,
		float p_step,
		uint32_t p_seed,
		std::vector<float> &r_heights,
		std::vector<uint8_t> &r_mats,
		std::vector<uint32_t> &r_cols) {
	r_heights.resize((size_t)(p_side * p_side));
	r_mats.resize((size_t)(p_side * p_side));
	r_cols.resize((size_t)(p_side * p_side));
	uint32_t rng = p_seed * 1664525u + 1013904223u;
	auto next_u = [&]() -> uint32_t {
		rng = rng * 1664525u + 1013904223u;
		return rng;
	};
	for (int32_t z = 0; z < p_side; ++z) {
		for (int32_t x = 0; x < p_side; ++x) {
			const size_t idx = (size_t)(z * p_side + x);
			float h = 0.0f;
			switch (p_pattern) {
				case 0: // flat plane
					h = 12.25f;
					break;
				case 1: // gentle rolling hills (slope < 0.35)
					h = std::sin((float)x * 0.18f + (float)(p_seed & 7)) * std::cos((float)z * 0.16f) * (0.3f * p_step) + 4.0f;
					break;
				case 2: // slope just below overhang threshold (~0.30)
					h = 0.30f * p_step * (float)x;
					break;
				case 3: // slope right around overhang threshold (~0.3505)
					h = 0.3505f * p_step * (float)x;
					break;
				case 4: // steep ramp triggering overhang at LOD 0..2, multi-layer at LOD 3+
					h = 1.6f * p_step * (float)x + 0.5f * p_step * (float)z;
					break;
				case 5: // vertical cliff forcing 96-layer clamp
					h = (x < p_side / 2) ? -200.0f : 400.0f;
					break;
				case 6: // checkerboard spikes forcing multiple vertices per column & 96-layer clamp
					h = (((x + z) & 1) == 0) ? -120.0f : 120.0f;
					break;
				case 7: // negative / zero-crossing gentle slope
					h = -50.0f + 0.15f * p_step * (float)(x + z);
					break;
				case 8: // huge offset heights
					h = 50000.0f + 0.1f * p_step * (float)x;
					break;
			}
			r_heights[idx] = h;
			// Mix material 0 (tests fallback & skirt skip) with 1..9
			r_mats[idx] = (uint8_t)(((x + z + (int32_t)(p_seed % 5)) % 7 == 0) ? 0 : (1 + (next_u() % 9)));
			r_cols[idx] = next_u() & 0x00FFFFFFu;
		}
	}
}

TEST_CASE("[AstraVoxel] Heightfield 2D fast path matches legacy 3D path bit for bit") {
	const uint32_t seeds[] = { 0u, 1337u, 133742u, 0xDEADBEEFu };
	const int32_t sides[] = { 18, 19, 33, 34, 50, 66 };
	const int32_t patterns[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };

	int32_t checked = 0;
	int32_t matched = 0;

	for (int32_t side : sides) {
		const int32_t hm_side = side - 1;
		const int32_t area_scale = std::max(1, ((side - 2) / 16) * ((side - 2) / 16));
		const int32_t max_v = 16384 * area_scale;
		const int32_t max_i = 65536 * area_scale;
		const int32_t max_c = 65536 * 3 * area_scale;
		const int32_t max_hm = hm_side * hm_side;

		for (int32_t lod = 0; lod <= 6; ++lod) {
			const float step = (float)(1 << lod);
			for (int32_t pattern : patterns) {
				// Skip the slowest huge-grid pathological combinations only at side 66 for runtime speed;
				// still test side 66 across patterns 0, 1, 4, 5, 6!
				if (side == 66 && (pattern == 2 || pattern == 3 || pattern == 7 || pattern == 8) && (lod == 1 || lod == 2 || lod == 5)) {
					continue;
				}
				const uint32_t seed = seeds[(side + lod + pattern) % 4];
				std::vector<float> heights;
				std::vector<uint8_t> mats;
				std::vector<uint32_t> cols;
				fill_synthetic(side, pattern, step, seed, heights, mats, cols);

				AstraVoxelHeightfieldChunkDesc desc{};
				desc.planet_id = 0;
				desc.lod = lod;
				desc.cx = (int64_t)(pattern - 3);
				desc.cz = (int64_t)(lod - 2);
				desc.voxel_size_m = step;
				desc.seed = seed;
				desc.padded_side = side;
				desc.heights = heights.data();
				desc.material_ids = mats.data();
				desc.packed_rgb8 = cols.data();
				desc.extract_collider_faces = (lod == 0 || pattern == 5) ? 1 : 0;
				desc.extract_heightmap = (lod == 1 || pattern == 0 || pattern == 5) ? 1 : 0;

				const int32_t c_cap = desc.extract_collider_faces ? max_c : 0;
				const int32_t hm_cap = desc.extract_heightmap ? max_hm : 0;
				const HfOutput fast = run_mesher(desc, max_v, max_i, c_cap, hm_cap, true);
				const HfOutput old = run_mesher(desc, max_v, max_i, c_cap, hm_cap, false);
				checked++;
				if (outputs_identical(fast, old, desc.extract_heightmap ? max_hm : 0, "synthetic")) {
					matched++;
				}
			}
		}
	}
	CHECK(checked > 200);
	CHECK(matched == checked);
}

TEST_CASE("[AstraVoxel] Heightfield 2D fast path handles edits, small buffers, and mixed-path borders") {
	const int32_t side = 34;
	const int32_t hm_side = side - 1;
	const int32_t max_v = 16384 * 4;
	const int32_t max_i = 65536 * 4;
	const int32_t max_c = 65536 * 3 * 4;
	const int32_t max_hm = hm_side * hm_side;

	std::vector<float> heights;
	std::vector<uint8_t> mats;
	std::vector<uint32_t> cols;
	fill_synthetic(side, 1, 1.0f, 133742u, heights, mats, cols);

	AstraVoxelPlanetDesc pdesc{};
	pdesc.center_x = 0.0;
	pdesc.center_y = -6371000.0;
	pdesc.center_z = 0.0;
	pdesc.radius_m = 6371000.0;
	pdesc.terrain_amplitude_m = 36.0f;
	pdesc.macro_frequency = 0.001f;
	pdesc.cave_strength = 0.0f;
	pdesc.base_voxel_size_m = 1.0f;
	pdesc.chunk_span = 32;
	pdesc.seed = 133742u;
	const int64_t planet = astra_voxel_create_planet(&pdesc);
	REQUIRE(planet > 0);

	AstraVoxelHeightfieldChunkDesc desc{};
	desc.planet_id = planet;
	desc.lod = 0;
	desc.cx = 0;
	desc.cz = 0;
	desc.voxel_size_m = 1.0f;
	desc.seed = 133742u;
	desc.padded_side = side;
	desc.heights = heights.data();
	desc.material_ids = mats.data();
	desc.packed_rgb8 = cols.data();
	desc.extract_collider_faces = 1;
	desc.extract_heightmap = 1;

	// Planet with no edits
	CHECK(outputs_identical(
			run_mesher(desc, max_v, max_i, max_c, max_hm, true),
			run_mesher(desc, max_v, max_i, max_c, max_hm, false),
			max_hm,
			"planet_no_edits"));

	// Far sphere edit (out of reach)
	AstraVoxelEditOp far_edit{};
	far_edit.center_x = 500.0;
	far_edit.center_y = 4.0;
	far_edit.center_z = 500.0;
	far_edit.radius_m = 5.0f;
	far_edit.smoothness_m = 1.0f;
	far_edit.kind = ASTRA_VOXEL_CARVE_SPHERE;
	astra_voxel_apply_edit(planet, &far_edit, nullptr, 0);
	CHECK(outputs_identical(
			run_mesher(desc, max_v, max_i, max_c, max_hm, true),
			run_mesher(desc, max_v, max_i, max_c, max_hm, false),
			max_hm,
			"planet_far_sphere"));

	// Neighbour edit in reach of chunk (1,0) and just touching (0,0)
	AstraVoxelEditOp near_edit{};
	near_edit.center_x = 40.0;
	near_edit.center_y = 4.0;
	near_edit.center_z = 16.0;
	near_edit.radius_m = 8.0f;
	near_edit.smoothness_m = 1.0f;
	near_edit.kind = ASTRA_VOXEL_CARVE_SPHERE;
	near_edit.material_id = 5;
	astra_voxel_apply_edit(planet, &near_edit, nullptr, 0);
	CHECK(outputs_identical(
			run_mesher(desc, max_v, max_i, max_c, max_hm, true),
			run_mesher(desc, max_v, max_i, max_c, max_hm, false),
			max_hm,
			"planet_near_sphere"));

	// Capsule edit on a clean chunk far from the sphere
	desc.cx = -10;
	desc.cz = -10;
	AstraVoxelCapsuleEditOp cap{};
	cap.x1 = -310.0; cap.y1 = 5.0; cap.z1 = -310.0;
	cap.x2 = -300.0; cap.y2 = 2.0; cap.z2 = -300.0;
	cap.radius_m = 3.0f;
	cap.smoothness_m = 0.5f;
	astra_voxel_apply_capsule_edit(planet, &cap, nullptr, 0);
	CHECK(outputs_identical(
			run_mesher(desc, max_v, max_i, max_c, max_hm, true),
			run_mesher(desc, max_v, max_i, max_c, max_hm, false),
			max_hm,
			"planet_near_capsule"));

	// Small buffers & truncation on a clean LOD 1 chunk (covers surface verts, skirts, indices, collider)
	desc.planet_id = 0;
	desc.lod = 1;
	desc.cx = 0;
	desc.cz = 0;
	desc.voxel_size_m = 2.0f;
	const HfOutput full = run_mesher(desc, max_v, max_i, max_c, max_hm, false);
	REQUIRE(full.vc > 100);
	const int32_t v_limits[] = { 1, 5, 50, full.vc - 10, full.vc - 1, full.vc };
	for (int32_t vl : v_limits) {
		CHECK(outputs_identical(
				run_mesher(desc, vl, max_i, max_c, max_hm, true),
				run_mesher(desc, vl, max_i, max_c, max_hm, false),
				max_hm,
				"trunc_verts"));
	}
	const int32_t i_limits[] = { 1, 5, 6, 7, full.ic - 6, full.ic - 1, full.ic };
	for (int32_t il : i_limits) {
		CHECK(outputs_identical(
				run_mesher(desc, max_v, il, max_c, max_hm, true),
				run_mesher(desc, max_v, il, max_c, max_hm, false),
				max_hm,
				"trunc_indices"));
	}
	const int32_t c_limits[] = { 0, 8, 9, 17, full.cc - 9, full.cc };
	for (int32_t cl : c_limits) {
		CHECK(outputs_identical(
				run_mesher(desc, max_v, max_i, cl, max_hm, true),
				run_mesher(desc, max_v, max_i, cl, max_hm, false),
				max_hm,
				"trunc_collider"));
	}

	// Rejected small heightmap buffer leaves outputs untouched.
	CHECK(outputs_identical(
			run_mesher(desc, max_v, max_i, max_c, max_hm - 1, true),
			run_mesher(desc, max_v, max_i, max_c, max_hm - 1, false),
			0,
			"reject_hm"));

	// NaN safety fallback.
	std::vector<float> nan_heights = heights;
	nan_heights[(size_t)(10 * side + 10)] = std::numeric_limits<float>::quiet_NaN();
	desc.heights = nan_heights.data();
	desc.lod = 3;
	desc.voxel_size_m = 8.0f;
	desc.extract_heightmap = 0;
	desc.extract_collider_faces = 0;
	CHECK(outputs_identical(
			run_mesher(desc, max_v, max_i, 0, 0, true),
			run_mesher(desc, max_v, max_i, 0, 0, false),
			0,
			"nan_fallback"));

	// Real SimdProceduralTerrain chunks across LOD 0..4 (mixed flat/steep neighbours).
	AstraVoxelTerrainColumnsDesc tdesc{};
	tdesc.seed = 149580;
	tdesc.archetype = 2;
	tdesc.mountain_amplitude = 830.0f;
	tdesc.macro_frequency = 0.00043f;
	tdesc.terrain_sea_level = -3.0f;
	tdesc.sampler_sea_level = 12.5f;
	tdesc.primary_rgb[0] = 0.43f; tdesc.primary_rgb[1] = 0.70f; tdesc.primary_rgb[2] = 0.25f;
	tdesc.secondary_rgb[0] = 0.49f; tdesc.secondary_rgb[1] = 0.55f; tdesc.secondary_rgb[2] = 0.54f;
	tdesc.deep_rgb[0] = 0.28f; tdesc.deep_rgb[1] = 0.30f; tdesc.deep_rgb[2] = 0.30f;
	tdesc.water_rgb[0] = 0.14f; tdesc.water_rgb[1] = 0.74f; tdesc.water_rgb[2] = 0.84f;
	tdesc.offset = 0.5;
	tdesc.first_x = -1;
	tdesc.first_z = -1;
	tdesc.count_x = side;
	tdesc.count_z = side;

	for (int32_t lod = 0; lod <= 4; ++lod) {
		const float step = (float)(1 << lod);
		tdesc.step = (double)step;
		for (int64_t cz = -2; cz <= 2; ++cz) {
			for (int64_t cx = -2; cx <= 2; ++cx) {
				tdesc.origin_x = (double)cx * 32.0 * (double)step;
				tdesc.origin_z = (double)cz * 32.0 * (double)step;
				astra_voxel_generate_terrain_columns(&tdesc, heights.data(), mats.data(), cols.data(), side * side);

				desc.planet_id = 0;
				desc.lod = lod;
				desc.cx = cx;
				desc.cz = cz;
				desc.voxel_size_m = step;
				desc.seed = (uint32_t)tdesc.seed;
				desc.heights = heights.data();
				desc.material_ids = mats.data();
				desc.packed_rgb8 = cols.data();
				desc.extract_collider_faces = (lod == 0) ? 1 : 0;
				desc.extract_heightmap = (lod == 1) ? 1 : 0;
				CHECK(outputs_identical(
						run_mesher(desc, max_v, max_i, desc.extract_collider_faces ? max_c : 0, desc.extract_heightmap ? max_hm : 0, true),
						run_mesher(desc, max_v, max_i, desc.extract_collider_faces ? max_c : 0, desc.extract_heightmap ? max_hm : 0, false),
						desc.extract_heightmap ? max_hm : 0,
						"real_terrain"));
			}
		}
	}

	astra_voxel_destroy_planet(planet);
}

} // namespace TestAstraVoxelHeightfield
