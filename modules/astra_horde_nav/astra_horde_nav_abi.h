#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define ASTRA_HORDE_EXTERN extern "C"
#else
#define ASTRA_HORDE_EXTERN extern
#endif

#if defined(_WIN32)
#define ASTRA_HORDE_API ASTRA_HORDE_EXTERN __declspec(dllexport)
#define ASTRA_HORDE_CALL __cdecl
#else
#define ASTRA_HORDE_API ASTRA_HORDE_EXTERN __attribute__((visibility("default")))
#define ASTRA_HORDE_CALL
#endif

// Exact size: 32 bytes
typedef struct AstraHordeFlowInfo {
    int32_t width;
    int32_t height;
    float cell_size;
    float origin_x;
    float origin_z;
    int32_t channel_count;
    int32_t impassable_count;
    int32_t reserved;
} AstraHordeFlowInfo;

// Exact size: 40 bytes
typedef struct AstraHordeChannelInfo {
    int32_t channel_index;
    int32_t has_goal;
    int32_t dirty;
    int32_t reachable_cell_count;
    float goal_x;
    float goal_y;
    float goal_z;
    float reserved;
    double last_build_ms;
} AstraHordeChannelInfo;

// Exact size: 80 bytes
typedef struct AstraHordeAgentStepIn {
    int32_t entity_id;
    int32_t flow_channel;
    float dt;
    float pos_x;
    float pos_z;
    float yaw;
    float vel_x;
    float vel_z;
    float max_speed;
    float acceleration;
    float turn_speed_rad;
    float arrival_stop_radius;
    float flow_weight;
    float separation_radius;
    float separation_weight;
    float alignment_weight;
    float global_sep_mult;
    float global_align_mult;
    int32_t max_neighbors;
    uint8_t allow_spatial_query;
    uint8_t integrate_transform;
    uint8_t reserved0;
    uint8_t reserved1;
} AstraHordeAgentStepIn;

// Exact size: 48 bytes
typedef struct AstraHordeAgentStepOut {
    float new_pos_x;
    float new_pos_z;
    float new_yaw;
    float new_vel_x;
    float new_vel_z;
    float local_accel_x;
    float local_accel_z;
    float angular_vel_y;
    float last_goal_distance;
    int32_t neighbor_count;
    uint8_t arrived_at_goal;
    uint8_t valid;
    uint8_t reserved0;
    uint8_t reserved1;
    float reserved2;
} AstraHordeAgentStepOut;

ASTRA_HORDE_API uint32_t ASTRA_HORDE_CALL astra_horde_abi_version(void);

// FlowField lifecycle & configuration
ASTRA_HORDE_API void *ASTRA_HORDE_CALL astra_horde_flow_create(
        int32_t width,
        int32_t height,
        float cell_size,
        int32_t channel_count,
        float center_x,
        float center_z);
ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_flow_destroy(void *handle);
ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_flow_recenter(void *handle, float center_x, float center_z, int32_t clear_obstacles);
ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_flow_clear_obstacles(void *handle);
ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_flow_set_cell_cost(void *handle, int32_t cx, int32_t cz, uint8_t cost);
ASTRA_HORDE_API uint8_t ASTRA_HORDE_CALL astra_horde_flow_get_cell_cost(void *handle, int32_t cx, int32_t cz);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_stamp_circle(void *handle, float world_x, float world_z, float radius_meters, uint8_t cost);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_stamp_box(void *handle, float center_x, float center_z, float half_x, float half_z, uint8_t cost);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_stamp_height_samples(
        void *handle,
        const float *height_c,
        const float *height_r,
        const float *height_f,
        int32_t total_cells,
        float max_walkable_slope_deg,
        int32_t steep_extra_cost);

ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_flow_set_goal(
        void *handle,
        int32_t channel,
        float world_x,
        float world_y,
        float world_z,
        int32_t rebuild_now);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_rebuild_channel(
        void *handle,
        int32_t channel,
        const float *extra_goals_xyz,
        int32_t extra_goal_count);
// Advances a channel's rebuild by about max_cells cells of work (0: to the end), so a 512 x 512 field can be
// spread over frames. The first call reads the goals; later calls continue (extra goals are then ignored). Returns
// 1 when the build finished and is now served, 0 while it runs, -1 for a bad channel or one without a goal. The
// result equals astra_horde_flow_rebuild_channel's. Until then sampling keeps the last finished field: a dirty
// channel (new goal, obstacles, recenter) still steers. A recenter shifts the served fields with the grid and
// drops a build in progress.
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_rebuild_channel_sliced(
        void *handle,
        int32_t channel,
        const float *extra_goals_xyz,
        int32_t extra_goal_count,
        int32_t max_cells);

ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_flow_sample_direction(
        void *handle,
        int32_t channel,
        float world_x,
        float world_z,
        float *out_dir_x,
        float *out_dir_z,
        int32_t *out_inside_grid);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_sample_integration(void *handle, int32_t channel, float world_x, float world_z);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_can_traverse(void *handle, float x0, float z0, float x1, float z1);

ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_get_info(void *handle, AstraHordeFlowInfo *out_info);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_flow_get_channel_info(void *handle, int32_t channel, AstraHordeChannelInfo *out_info);
ASTRA_HORDE_API const uint8_t *ASTRA_HORDE_CALL astra_horde_flow_cost_ptr(void *handle, int32_t *out_cell_count);
ASTRA_HORDE_API const int32_t *ASTRA_HORDE_CALL astra_horde_flow_integration_ptr(void *handle, int32_t channel, int32_t *out_cell_count);
ASTRA_HORDE_API const float *ASTRA_HORDE_CALL astra_horde_flow_vectors_ptr(void *handle, int32_t channel, int32_t *out_vec_count);

// SpatialHash2D lifecycle & lock-free separation/alignment
ASTRA_HORDE_API void *ASTRA_HORDE_CALL astra_horde_spatial_create(float cell_size, int32_t capacity);
ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_spatial_destroy(void *handle);
ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_spatial_configure(void *handle, float cell_size, int32_t capacity);
ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_spatial_clear(void *handle);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_spatial_insert(
        void *handle,
        int32_t entity_id,
        float pos_x,
        float pos_z,
        float vel_x,
        float vel_z,
        float radius,
        int32_t is_static_obstacle);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_spatial_get_count(void *handle);
ASTRA_HORDE_API void ASTRA_HORDE_CALL astra_horde_spatial_query_separation(
        void *handle,
        int32_t self_entity_id,
        float self_x,
        float self_z,
        float sep_radius,
        int32_t max_neighbors,
        float *out_sep_x,
        float *out_sep_z,
        float *out_align_vx,
        float *out_align_vz,
        int32_t *out_neighbor_count);

// Fused parallel-safe steering step (lock-free after flow rebuild + spatial clear/insert)
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_eval_agent_steer(
        void *flow_handle,
        void *spatial_handle,
        const AstraHordeAgentStepIn *in_agent,
        AstraHordeAgentStepOut *out_agent);
ASTRA_HORDE_API int32_t ASTRA_HORDE_CALL astra_horde_eval_agents_batch(
        void *flow_handle,
        void *spatial_handle,
        const AstraHordeAgentStepIn *in_agents,
        AstraHordeAgentStepOut *out_agents,
        int32_t count);
