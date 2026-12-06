#ifndef ASTRA_WORLD_ABI_H
#define ASTRA_WORLD_ABI_H

#include <stdint.h>

#ifdef _WIN32
#define ASTRA_WORLD_API __declspec(dllexport)
#define ASTRA_WORLD_CALL __cdecl
#else
#define ASTRA_WORLD_API __attribute__((visibility("default")))
#define ASTRA_WORLD_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AstraWorldSectorCoord {
	int64_t sx;
	int64_t sy;
	int64_t sz;
} AstraWorldSectorCoord;

typedef struct AstraWorldRebaseResult {
	int32_t rebased;
	AstraWorldSectorCoord new_origin;
	float shift_x;
	float shift_y;
	float shift_z;
} AstraWorldRebaseResult;

typedef struct AstraWorldPcgPoint {
	double abs_x;
	double abs_y;
	double abs_z;
	float yaw_rad;
	float scale;
	uint32_t variant;
	uint32_t seed;
} AstraWorldPcgPoint;

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_abi_version(void);

// Discrete sector floating-origin rebasing (exact integer multiples of sector_size_m)
ASTRA_WORLD_API AstraWorldRebaseResult ASTRA_WORLD_CALL astra_world_check_rebase(
		AstraWorldSectorCoord current_origin,
		float anchor_local_x,
		float anchor_local_y,
		float anchor_local_z,
		double sector_size_m,
		int32_t threshold_sectors);

ASTRA_WORLD_API void ASTRA_WORLD_CALL astra_world_abs_to_local(
		AstraWorldSectorCoord origin,
		double sector_size_m,
		double abs_x, double abs_y, double abs_z,
		float *out_x, float *out_y, float *out_z);

// Deterministic PCG sector scatter (jittered grid per sector)
ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_scatter_sector(
		int64_t sector_x,
		int64_t sector_z,
		double sector_size_m,
		int32_t grid_dim,
		float jitter_01,
		uint32_t world_seed,
		AstraWorldPcgPoint *out_points,
		int32_t max_points);

// Deterministic Anti-Xray underground buried point generator
ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_generate_underground_points(
		int64_t sector_x,
		int64_t sector_z,
		double sector_size_m,
		float min_depth_m,
		float max_depth_m,
		int32_t count,
		uint32_t world_seed,
		AstraWorldPcgPoint *out_points,
		int32_t max_points);

#ifdef __cplusplus
}
#endif

#endif // ASTRA_WORLD_ABI_H
