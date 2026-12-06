#include "astra_pcg_abi.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace {

constexpr float TWO_PI = 6.28318530717958647692f;

static inline uint64_t splitmix64(uint64_t x) {
	x += 0x9e3779b97f4a7c15ULL;
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
	x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
	return x ^ (x >> 31);
}

static inline uint32_t hash_point(float x, float y, float z, uint64_t seed) {
	int64_t qx = (int64_t)std::llround((double)x * 100.0);
	int64_t qy = (int64_t)std::llround((double)y * 100.0);
	int64_t qz = (int64_t)std::llround((double)z * 100.0);
	uint64_t h = splitmix64(seed ^ ((uint64_t)qx * 73856093ULL) ^ ((uint64_t)qy * 19349663ULL) ^ ((uint64_t)qz * 83492791ULL));
	return (uint32_t)(h & 0xFFFFFFFFU);
}

static inline float u32_to_01(uint32_t h) {
	return (float)(h & 0x00FFFFFFU) / (float)0x01000000U;
}

static inline float value_noise_3d(float x, float y, float z, uint64_t seed) {
	int64_t ix = (int64_t)std::floor(x);
	int64_t iy = (int64_t)std::floor(y);
	int64_t iz = (int64_t)std::floor(z);
	float fx = x - (float)ix;
	float fy = y - (float)iy;
	float fz = z - (float)iz;
	float ux = fx * fx * (3.0f - 2.0f * fx);
	float uy = fy * fy * (3.0f - 2.0f * fy);
	float uz = fz * fz * (3.0f - 2.0f * fz);

	auto corner = [seed](int64_t cx, int64_t cy, int64_t cz) -> float {
		uint64_t h = splitmix64(seed ^ ((uint64_t)cx * 374761393ULL) ^ ((uint64_t)cy * 668265263ULL) ^ ((uint64_t)cz * 2147483647ULL));
		return (float)(h & 0x00FFFFFFU) / (float)0x01000000U;
	};

	float c000 = corner(ix, iy, iz), c100 = corner(ix + 1, iy, iz);
	float c010 = corner(ix, iy + 1, iz), c110 = corner(ix + 1, iy + 1, iz);
	float c001 = corner(ix, iy, iz + 1), c101 = corner(ix + 1, iy, iz + 1);
	float c011 = corner(ix, iy + 1, iz + 1), c111 = corner(ix + 1, iy + 1, iz + 1);

	float x00 = c000 + (c100 - c000) * ux;
	float x10 = c010 + (c110 - c010) * ux;
	float x01 = c001 + (c101 - c001) * ux;
	float x11 = c011 + (c111 - c011) * ux;
	float y0 = x00 + (x10 - x00) * uy;
	float y1 = x01 + (x11 - x01) * uy;
	return y0 + (y1 - y0) * uz;
}

struct CellKey {
	int64_t x, y, z;
	bool operator==(const CellKey &o) const { return x == o.x && y == o.y && z == o.z; }
};

struct CellHash {
	size_t operator()(const CellKey &k) const {
		uint64_t h = splitmix64((uint64_t)k.x * 0x9e3779b97f4a7c15ULL ^ (uint64_t)k.y * 0xbf58476d1ce4e5b9ULL ^ (uint64_t)k.z);
		return (size_t)h;
	}
};

struct SpatialGrid {
	float cell_size;
	std::unordered_map<CellKey, std::vector<size_t>, CellHash> cells;
	std::vector<float> px, py, pz;

	explicit SpatialGrid(float r) : cell_size(std::max(0.25f, r)) {}

	void insert(float x, float y, float z) {
		size_t idx = px.size();
		px.push_back(x);
		py.push_back(y);
		pz.push_back(z);
		CellKey ck{
			(int64_t)std::floor(x / cell_size),
			(int64_t)std::floor(y / cell_size),
			(int64_t)std::floor(z / cell_size),
		};
		cells[ck].push_back(idx);
	}

	bool has_within(float x, float y, float z, float radius) const {
		float r2 = radius * radius;
		int64_t cx = (int64_t)std::floor(x / cell_size);
		int64_t cy = (int64_t)std::floor(y / cell_size);
		int64_t cz = (int64_t)std::floor(z / cell_size);
		int rad_cells = (int)std::ceil(radius / cell_size);
		for (int64_t dz = -rad_cells; dz <= rad_cells; ++dz) {
			for (int64_t dy = -rad_cells; dy <= rad_cells; ++dy) {
				for (int64_t dx = -rad_cells; dx <= rad_cells; ++dx) {
					auto it = cells.find(CellKey{ cx + dx, cy + dy, cz + dz });
					if (it == cells.end()) continue;
					for (size_t idx : it->second) {
						float ddx = px[idx] - x;
						float ddy = py[idx] - y;
						float ddz = pz[idx] - z;
						if (ddx * ddx + ddy * ddy + ddz * ddz <= r2) {
							return true;
						}
					}
				}
			}
		}
		return false;
	}
};

} // namespace

extern "C" {

ASTRA_PCG_API int32_t ASTRA_PCG_CALL astra_pcg_abi_version(void) {
	return 1;
}

ASTRA_PCG_API int32_t ASTRA_PCG_CALL astra_pcg_execute_layer(
		const AstraPcgSurfaceSample *samples,
		int32_t sample_count,
		const AstraPcgLayerRule *rule,
		uint64_t planet_seed,
		const AstraPcgOutputPoint *exclusion_points,
		int32_t exclusion_count,
		float exclusion_radius_m,
		AstraPcgOutputPoint *out_points,
		int32_t max_out) {
	if (!samples || sample_count <= 0 || !rule || !out_points || max_out <= 0) return 0;

	uint64_t layer_seed = splitmix64(planet_seed ^ ((uint64_t)rule->seed_salt * 0x517cc1b727220a95ULL) ^ (uint64_t)rule->layer_id);
	bool use_excl = (exclusion_points && exclusion_count > 0 && exclusion_radius_m > 0.01f);
	SpatialGrid excl_grid(use_excl ? exclusion_radius_m : 1.0f);
	if (use_excl) {
		for (int32_t i = 0; i < exclusion_count; ++i) {
			excl_grid.insert(exclusion_points[i].px, exclusion_points[i].py, exclusion_points[i].pz);
		}
	}

	bool use_self_prune = (rule->self_prune_radius_m > 0.01f);
	SpatialGrid self_grid(use_self_prune ? rule->self_prune_radius_m : 1.0f);

	int32_t out_count = 0;
	for (int32_t i = 0; i < sample_count && out_count < max_out; ++i) {
		const AstraPcgSurfaceSample &s = samples[i];

		if (rule->material_mask != 0 && ((rule->material_mask & (1 << std::clamp(s.material_id, 0, 30))) == 0)) {
			continue;
		}
		if (s.altitude_m < rule->min_alt_m || s.altitude_m > rule->max_alt_m) {
			continue;
		}
		float nlen = std::sqrt(s.nx * s.nx + s.ny * s.ny + s.nz * s.nz);
		float ny = nlen > 1e-5f ? (s.ny / nlen) : 1.0f;
		// Note: for spherical planets, samples already supply radial up_dot in ny or normal aligned;
		// if normal is world-space, caller can also pre-filter or pass radial up_dot.
		if (nlen <= 1e-5f) continue;

		if (rule->noise_freq > 0.0f && rule->noise_thresh > 0.0f) {
			float n = value_noise_3d(s.px * rule->noise_freq, s.py * rule->noise_freq, s.pz * rule->noise_freq, layer_seed ^ 0x13579BDFULL);
			if (n < rule->noise_thresh) continue;
		}

		uint32_t h0 = hash_point(s.px, s.py, s.pz, layer_seed);
		if (u32_to_01(h0) > std::clamp(rule->density_01, 0.0f, 1.0f)) {
			continue;
		}

		if (use_excl && excl_grid.has_within(s.px, s.py, s.pz, exclusion_radius_m)) {
			continue;
		}
		if (use_self_prune && self_grid.has_within(s.px, s.py, s.pz, rule->self_prune_radius_m)) {
			continue;
		}

		uint32_t h1 = (uint32_t)(splitmix64(h0 ^ layer_seed) & 0xFFFFFFFFU);
		uint32_t h2 = (uint32_t)(splitmix64(h1 ^ 0xA5A5A5A5ULL) & 0xFFFFFFFFU);

		AstraPcgOutputPoint &op = out_points[out_count++];
		op.px = s.px;
		op.py = s.py;
		op.pz = s.pz;
		op.nx = rule->align_to_normal ? (s.nx / nlen) : 0.0f;
		op.ny = rule->align_to_normal ? (s.ny / nlen) : 1.0f;
		op.nz = rule->align_to_normal ? (s.nz / nlen) : 0.0f;
		op.yaw_rad = u32_to_01(h0) * TWO_PI;
		op.tilt_x_rad = (u32_to_01(h1) * 2.0f - 1.0f) * rule->max_tilt_rad;
		op.tilt_z_rad = (u32_to_01(h2) * 2.0f - 1.0f) * rule->max_tilt_rad;
		float lo = std::max(0.05f, rule->min_scale);
		float hi = std::max(lo, rule->max_scale);
		op.scale = lo + u32_to_01(h1 >> 4) * (hi - lo);
		op.tint_01 = u32_to_01(h2 >> 3);
		op.variant = h1 & 7U;
		op.seed = h0;
		op.layer_id = rule->layer_id;

		if (use_self_prune) {
			self_grid.insert(s.px, s.py, s.pz);
		}
	}
	return out_count;
}

ASTRA_PCG_API int32_t ASTRA_PCG_CALL astra_pcg_subscatter(
		const AstraPcgOutputPoint *parent_points,
		int32_t parent_count,
		float min_radius_m,
		float max_radius_m,
		int32_t children_per_parent,
		const AstraPcgLayerRule *child_rule,
		uint64_t planet_seed,
		AstraPcgOutputPoint *out_children,
		int32_t max_children) {
	if (!parent_points || parent_count <= 0 || !child_rule || !out_children || max_children <= 0 || children_per_parent <= 0)
		return 0;

	uint64_t sub_seed = splitmix64(planet_seed ^ ((uint64_t)child_rule->seed_salt * 0x9e3779b97f4a7c15ULL) ^ (uint64_t)child_rule->layer_id);
	float r_min = std::max(0.05f, min_radius_m);
	float r_max = std::max(r_min + 0.05f, max_radius_m);
	int32_t out_count = 0;

	for (int32_t p = 0; p < parent_count && out_count < max_children; ++p) {
		const AstraPcgOutputPoint &par = parent_points[p];
		// Build tangent frame around parent normal
		float nx = par.nx, ny = par.ny, nz = par.nz;
		float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
		if (nlen < 1e-5f) { nx = 0; ny = 1; nz = 0; }
		else { nx /= nlen; ny /= nlen; nz /= nlen; }

		float rx = std::abs(ny) > 0.9f ? 1.0f : 0.0f;
		float ry = 0.0f;
		float rz = std::abs(ny) > 0.9f ? 0.0f : 1.0f;
		// tangent = normalize(cross(ref, n))
		float tx = ry * nz - rz * ny;
		float ty = rz * nx - rx * nz;
		float tz = rx * ny - ry * nx;
		float tlen = std::max(1e-5f, std::sqrt(tx * tx + ty * ty + tz * tz));
		tx /= tlen; ty /= tlen; tz /= tlen;
		// bitangent = cross(n, t)
		float bx = ny * tz - nz * ty;
		float by = nz * tx - nx * tz;
		float bz = nx * ty - ny * tx;

		for (int32_t c = 0; c < children_per_parent && out_count < max_children; ++c) {
			uint64_t h = splitmix64(sub_seed ^ ((uint64_t)par.seed * 0xbf58476d1ce4e5b9ULL) ^ (uint64_t)c);
			uint32_t h0 = (uint32_t)(h & 0xFFFFFFFFU);
			uint32_t h1 = (uint32_t)((h >> 32) & 0xFFFFFFFFU);
			if (u32_to_01(h0) > std::clamp(child_rule->density_01, 0.0f, 1.0f)) continue;

			float ang = u32_to_01(h0 >> 2) * TWO_PI;
			float dist = r_min + u32_to_01(h1) * (r_max - r_min);
			float ca = std::cos(ang) * dist;
			float sa = std::sin(ang) * dist;

			AstraPcgOutputPoint &ch = out_children[out_count++];
			ch.px = par.px + tx * ca + bx * sa;
			ch.py = par.py + ty * ca + by * sa;
			ch.pz = par.pz + tz * ca + bz * sa;
			ch.nx = nx;
			ch.ny = ny;
			ch.nz = nz;
			ch.yaw_rad = u32_to_01(h1 >> 3) * TWO_PI;
			ch.tilt_x_rad = (u32_to_01(h0 >> 5) * 2.0f - 1.0f) * child_rule->max_tilt_rad;
			ch.tilt_z_rad = (u32_to_01(h1 >> 7) * 2.0f - 1.0f) * child_rule->max_tilt_rad;
			float lo = std::max(0.05f, child_rule->min_scale);
			float hi = std::max(lo, child_rule->max_scale);
			ch.scale = lo + u32_to_01(h0 >> 8) * (hi - lo);
			ch.tint_01 = u32_to_01(h1 >> 8);
			ch.variant = h1 & 7U;
			ch.seed = h0;
			ch.layer_id = child_rule->layer_id;
		}
	}
	return out_count;
}

} // extern "C"
