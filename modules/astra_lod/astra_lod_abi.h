#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define ASTRA_LOD_EXTERN extern "C"
#else
#define ASTRA_LOD_EXTERN extern
#endif

#if defined(_WIN32)
#define ASTRA_LOD_API ASTRA_LOD_EXTERN __declspec(dllexport)
#define ASTRA_LOD_CALL __cdecl
#else
#define ASTRA_LOD_API ASTRA_LOD_EXTERN __attribute__((visibility("default")))
#define ASTRA_LOD_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AstraLodEvalInput {
	float pos_x;
	float pos_y;
	float pos_z;
	float radius;
	int32_t current_tier;
	uint8_t enabled;
	uint8_t pad[3];
} AstraLodEvalInput;

typedef struct AstraLodEvalOutput {
	int32_t new_tier;
	float distance_sq;
	float screen_size_px;
	uint8_t changed;
	uint8_t pad[3];
} AstraLodEvalOutput;

typedef struct AstraLodEvalParams {
	float cam_x;
	float cam_y;
	float cam_z;
	float viewport_height_px;
	float tan_half_fov;
	float lod_bias_scale;
	float hysteresis_ratio;
	float tier0_px; // Near / Full
	float tier1_px; // Medium
	float tier2_px; // Low / Far
	float tier3_px; // Impostor cutoff
	float pad;
} AstraLodEvalParams;

typedef struct AstraLodBudgetParams {
	float dt;
	float measured_ms;
	float target_fps;
	float min_bias;
	float max_bias;
	float scale_down_rate;
	float scale_up_rate;
	float min_render_scale;
	float max_render_scale;
	uint8_t enable_scaler;
	uint8_t pad[3];
} AstraLodBudgetParams;

typedef struct AstraLodBudgetState {
	float lod_bias_scale;
	float smoothed_ms;
	float target_ms;
	float dynamic_render_scale;
	int32_t shadow_cascade_interval;
} AstraLodBudgetState;

typedef struct AstraImpostorPackInput {
	float pos_x;
	float pos_y;
	float pos_z;
	float yaw;
	float distance_sq;
	float clip_duration;
	float anim_time;
	int32_t row_index;
	uint8_t eligible;
	uint8_t pad[3];
} AstraImpostorPackInput;

typedef struct AstraImpostorPackParams {
	float cam_x;
	float cam_y;
	float cam_z;
	float pitch_threshold;
	float pivot_offset_y;
	float near_distance;
	float far_distance;
	float fade_width;
	int32_t angles;
	int32_t elevations;
	uint8_t crowd_mode;
	uint8_t pad[3];
	float to_local_m44[16]; // row-major 4x4 (System.Numerics.Matrix4x4)
} AstraImpostorPackParams;

typedef struct AstraGroundSnapInput {
	float pos_x;
	float pos_y;
	float pos_z;
	float height_offset;
	float smooth_speed;
	float dt;
	uint8_t enabled;
	uint8_t pad[3];
} AstraGroundSnapInput;

typedef struct AstraGroundSnapOutput {
	float out_y;
	float ground_y;
	float normal_x;
	float normal_y;
	float normal_z;
	float slope_degrees;
	uint8_t hit;
	uint8_t pad[3];
} AstraGroundSnapOutput;

ASTRA_LOD_API int32_t ASTRA_LOD_CALL astra_lod_abi_version(void);

// Screen-size LOD evaluation with hysteresis
ASTRA_LOD_API int32_t ASTRA_LOD_CALL astra_lod_evaluate_batch(
		const AstraLodEvalInput *inputs,
		AstraLodEvalOutput *outputs,
		int32_t count,
		const AstraLodEvalParams *params);

// Frame-time EMA budget scaler
ASTRA_LOD_API void ASTRA_LOD_CALL astra_lod_budget_step(
		AstraLodBudgetState *state,
		const AstraLodBudgetParams *params);

// 8-band / prop MultiMesh impostor packing (16 floats per instance)
ASTRA_LOD_API int32_t ASTRA_LOD_CALL astra_lod_pack_impostors(
		const AstraImpostorPackInput *inputs,
		int32_t count,
		const AstraImpostorPackParams *params,
		float *out_buffer,
		int32_t max_instances);

// Parallel variants of the two functions above. Same outputs in the same order; small
// requests are computed on the calling thread. Inputs and params are only read, so a
// call may run while other threads use other buffers.
ASTRA_LOD_API int32_t ASTRA_LOD_CALL astra_lod_evaluate_batch_parallel(
		const AstraLodEvalInput *inputs,
		AstraLodEvalOutput *outputs,
		int32_t count,
		const AstraLodEvalParams *params);

ASTRA_LOD_API int32_t ASTRA_LOD_CALL astra_lod_pack_impostors_parallel(
		const AstraImpostorPackInput *inputs,
		int32_t count,
		const AstraImpostorPackParams *params,
		float *out_buffer,
		int32_t max_instances);

// Terrain heightfield tile cache (128m tiles) & batched ground-snap
ASTRA_LOD_API int64_t ASTRA_LOD_CALL astra_lod_terrain_create_cache(float tile_size_meters);
ASTRA_LOD_API void ASTRA_LOD_CALL astra_lod_terrain_destroy_cache(int64_t cache_id);
ASTRA_LOD_API void ASTRA_LOD_CALL astra_lod_terrain_set_tile(
		int64_t cache_id,
		int32_t tile_x,
		int32_t tile_z,
		int32_t resolution,
		const float *heights);
ASTRA_LOD_API void ASTRA_LOD_CALL astra_lod_terrain_remove_tile(int64_t cache_id, int32_t tile_x, int32_t tile_z);
ASTRA_LOD_API void ASTRA_LOD_CALL astra_lod_terrain_clear_cache(int64_t cache_id);
ASTRA_LOD_API int32_t ASTRA_LOD_CALL astra_lod_terrain_sample(
		int64_t cache_id,
		float world_x,
		float world_z,
		float *out_y,
		float *out_nx,
		float *out_ny,
		float *out_nz);
ASTRA_LOD_API int32_t ASTRA_LOD_CALL astra_lod_ground_snap_batch(
		int64_t cache_id,
		const AstraGroundSnapInput *inputs,
		AstraGroundSnapOutput *outputs,
		int32_t count);

// Octahedral foliage spatial concealment grid
ASTRA_LOD_API int64_t ASTRA_LOD_CALL astra_lod_foliage_create_grid(float cell_size_meters);
ASTRA_LOD_API void ASTRA_LOD_CALL astra_lod_foliage_destroy_grid(int64_t grid_id);
ASTRA_LOD_API void ASTRA_LOD_CALL astra_lod_foliage_clear_grid(int64_t grid_id);
ASTRA_LOD_API void ASTRA_LOD_CALL astra_lod_foliage_insert(int64_t grid_id, float world_x, float world_z, float radius, float concealment);
ASTRA_LOD_API float ASTRA_LOD_CALL astra_lod_foliage_sample_concealment(int64_t grid_id, float world_x, float world_z, float max_concealment);

#ifdef __cplusplus
}
#endif
