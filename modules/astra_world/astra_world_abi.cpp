#include "astra_world_abi.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

constexpr float TWO_PI = 6.28318530717958647692f;

static inline uint32_t hash_u32(uint64_t a, uint64_t b, uint64_t c, uint32_t seed) {
	uint64_t h = a * 0x9e3779b97f4a7c15ULL ^ b * 0xbf58476d1ce4e5b9ULL ^ c * 0x94d049bb133111ebULL ^ (uint64_t)seed * 0x517cc1b727220a95ULL;
	h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ULL;
	h = (h ^ (h >> 27)) * 0x94d049bb133111ebULL;
	h ^= (h >> 31);
	return (uint32_t)(h & 0xFFFFFFFFU);
}

static inline float hash_f01(uint32_t h) {
	return (float)(h & 0x00FFFFFFU) / (float)0x01000000U;
}

} // namespace

extern "C" {

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_abi_version(void) {
	return 1;
}

ASTRA_WORLD_API AstraWorldRebaseResult ASTRA_WORLD_CALL astra_world_check_rebase(
		AstraWorldSectorCoord current_origin,
		float anchor_local_x,
		float anchor_local_y,
		float anchor_local_z,
		double sector_size_m,
		int32_t threshold_sectors) {
	AstraWorldRebaseResult res{};
	res.new_origin = current_origin;
	double sec = std::clamp(sector_size_m, 16.0, 4096.0);
	double thresh = (double)std::max(1, threshold_sectors) * sec;

	int64_t dx = std::abs((double)anchor_local_x) >= thresh ? (int64_t)std::floor((double)anchor_local_x / sec) : 0;
	int64_t dy = std::abs((double)anchor_local_y) >= thresh ? (int64_t)std::floor((double)anchor_local_y / sec) : 0;
	int64_t dz = std::abs((double)anchor_local_z) >= thresh ? (int64_t)std::floor((double)anchor_local_z / sec) : 0;

	if (dx == 0 && dy == 0 && dz == 0) {
		return res;
	}

	res.rebased = 1;
	res.new_origin.sx += dx;
	res.new_origin.sy += dy;
	res.new_origin.sz += dz;
	res.shift_x = (float)(-(double)dx * sec);
	res.shift_y = (float)(-(double)dy * sec);
	res.shift_z = (float)(-(double)dz * sec);
	return res;
}

ASTRA_WORLD_API void ASTRA_WORLD_CALL astra_world_abs_to_local(
		AstraWorldSectorCoord origin,
		double sector_size_m,
		double abs_x, double abs_y, double abs_z,
		float *out_x, float *out_y, float *out_z) {
	double sec = std::clamp(sector_size_m, 16.0, 4096.0);
	if (out_x) *out_x = (float)(abs_x - (double)origin.sx * sec);
	if (out_y) *out_y = (float)(abs_y - (double)origin.sy * sec);
	if (out_z) *out_z = (float)(abs_z - (double)origin.sz * sec);
}

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_scatter_sector(
		int64_t sector_x,
		int64_t sector_z,
		double sector_size_m,
		int32_t grid_dim,
		float jitter_01,
		uint32_t world_seed,
		AstraWorldPcgPoint *out_points,
		int32_t max_points) {
	if (!out_points || max_points <= 0 || grid_dim <= 0) return 0;

	int dim = std::clamp(grid_dim, 1, 64);
	double sec = std::clamp(sector_size_m, 16.0, 4096.0);
	double cell = sec / (double)dim;
	float jit = std::clamp(jitter_01, 0.0f, 0.95f);

	double base_x = (double)sector_x * sec;
	double base_z = (double)sector_z * sec;

	int32_t written = 0;
	for (int z = 0; z < dim && written < max_points; ++z) {
		for (int x = 0; x < dim && written < max_points; ++x) {
			uint32_t h0 = hash_u32((uint64_t)sector_x, (uint64_t)sector_z, (uint64_t)(z * dim + x), world_seed);
			uint32_t h1 = hash_u32(h0, (uint64_t)x, (uint64_t)z, world_seed ^ 0xA5A5A5A5U);

			float ox = 0.5f + (hash_f01(h0) - 0.5f) * jit;
			float oz = 0.5f + (hash_f01(h1) - 0.5f) * jit;

			AstraWorldPcgPoint &pt = out_points[written++];
			pt.abs_x = base_x + ((double)x + (double)ox) * cell;
			pt.abs_y = 0.0;
			pt.abs_z = base_z + ((double)z + (double)oz) * cell;
			pt.yaw_rad = hash_f01(h0 ^ h1) * TWO_PI;
			pt.scale = 0.75f + hash_f01(h1 >> 4) * 0.55f;
			pt.variant = h0 & 7U;
			pt.seed = h0;
		}
	}
	return written;
}

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_generate_underground_points(
		int64_t sector_x,
		int64_t sector_z,
		double sector_size_m,
		float min_depth_m,
		float max_depth_m,
		int32_t count,
		uint32_t world_seed,
		AstraWorldPcgPoint *out_points,
		int32_t max_points) {
	if (!out_points || max_points <= 0 || count <= 0) return 0;

	int n = std::min(count, max_points);
	double sec = std::clamp(sector_size_m, 16.0, 4096.0);
	float d_min = std::max(0.5f, min_depth_m);
	float d_max = std::max(d_min + 0.5f, max_depth_m);
	double base_x = (double)sector_x * sec;
	double base_z = (double)sector_z * sec;

	for (int i = 0; i < n; ++i) {
		uint32_t h0 = hash_u32((uint64_t)sector_x, (uint64_t)sector_z, (uint64_t)i, world_seed ^ 0x55AA55AAU);
		uint32_t h1 = hash_u32(h0, (uint64_t)i, 0x1337ULL, world_seed);

		AstraWorldPcgPoint &pt = out_points[i];
		pt.abs_x = base_x + (double)hash_f01(h0) * sec;
		pt.abs_y = -(double)(d_min + hash_f01(h0 ^ h1) * (d_max - d_min));
		pt.abs_z = base_z + (double)hash_f01(h1) * sec;
		pt.yaw_rad = hash_f01(h0 >> 3) * TWO_PI;
		pt.scale = 0.8f + hash_f01(h1 >> 3) * 0.5f;
		pt.variant = h1 & 3U;
		pt.seed = h0;
	}
	return n;
}

} // extern "C"
