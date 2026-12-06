#ifndef ASTRA_PCG_ABI_H
#define ASTRA_PCG_ABI_H

#include <stdint.h>

#ifdef _WIN32
#define ASTRA_PCG_API __declspec(dllexport)
#define ASTRA_PCG_CALL __cdecl
#else
#define ASTRA_PCG_API __attribute__((visibility("default")))
#define ASTRA_PCG_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum AstraPcgLayerKind {
	ASTRA_PCG_LAYER_GROUND_COVER = 0,
	ASTRA_PCG_LAYER_PROP = 1,
	ASTRA_PCG_LAYER_HERO = 2,
	ASTRA_PCG_LAYER_SUB_SCATTER = 3,
};

typedef struct AstraPcgSurfaceSample {
	float px, py, pz;
	float nx, ny, nz;
	float altitude_m;
	int32_t material_id;
	int32_t biome_id;
	float temp_01;
	float humidity_01;
	float continentalness_01;
} AstraPcgSurfaceSample;

typedef struct AstraPcgLayerRule {
	int32_t layer_id;
	int32_t kind;
	uint32_t seed_salt;
	float density_01;
	float min_up_dot;
	float min_alt_m;
	float max_alt_m;
	int32_t material_mask; // bitmask (1 << material_id), 0 = allow all
	float noise_freq;
	float noise_thresh;
	float self_prune_radius_m;
	float min_scale;
	float max_scale;
	float max_tilt_rad;
	int32_t align_to_normal;
} AstraPcgLayerRule;

typedef struct AstraPcgOutputPoint {
	float px, py, pz;
	float nx, ny, nz;
	float yaw_rad;
	float tilt_x_rad;
	float tilt_z_rad;
	float scale;
	float tint_01;
	uint32_t variant;
	uint32_t seed;
	int32_t layer_id;
} AstraPcgOutputPoint;

ASTRA_PCG_API int32_t ASTRA_PCG_CALL astra_pcg_abi_version(void);

ASTRA_PCG_API int32_t ASTRA_PCG_CALL astra_pcg_execute_layer(
		const AstraPcgSurfaceSample *samples,
		int32_t sample_count,
		const AstraPcgLayerRule *rule,
		uint64_t planet_seed,
		const AstraPcgOutputPoint *exclusion_points,
		int32_t exclusion_count,
		float exclusion_radius_m,
		AstraPcgOutputPoint *out_points,
		int32_t max_out);

ASTRA_PCG_API int32_t ASTRA_PCG_CALL astra_pcg_subscatter(
		const AstraPcgOutputPoint *parent_points,
		int32_t parent_count,
		float min_radius_m,
		float max_radius_m,
		int32_t children_per_parent,
		const AstraPcgLayerRule *child_rule,
		uint64_t planet_seed,
		AstraPcgOutputPoint *out_children,
		int32_t max_children);

#ifdef __cplusplus
}
#endif

#endif // ASTRA_PCG_ABI_H
