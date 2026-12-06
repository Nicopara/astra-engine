#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define ASTRA_ANIMATION_EXTERN extern "C"
#else
#define ASTRA_ANIMATION_EXTERN extern
#endif

#if defined(_WIN32)
#define ASTRA_ANIMATION_API ASTRA_ANIMATION_EXTERN __declspec(dllexport)
#define ASTRA_ANIMATION_CALL __cdecl
#else
#define ASTRA_ANIMATION_API ASTRA_ANIMATION_EXTERN __attribute__((visibility("default")))
#define ASTRA_ANIMATION_CALL
#endif

// All fields are float32. Pointers remain owned by the caller and are read only
// for the duration of a call. Every entry point except the version query must run
// on Godot's main thread. A successful batch updates the complete live skeleton.
typedef struct AstraAnimationVector3 {
    float x, y, z;
} AstraAnimationVector3;

typedef struct AstraAnimationQuaternion {
    float x, y, z, w;
} AstraAnimationQuaternion;

typedef struct AstraAnimationTransform {
    AstraAnimationVector3 x_axis;
    AstraAnimationVector3 y_axis;
    AstraAnimationVector3 z_axis;
    AstraAnimationVector3 origin;
} AstraAnimationTransform;

typedef enum AstraAnimationResult {
    ASTRA_ANIMATION_OK = 0,
    ASTRA_ANIMATION_WRONG_THREAD = 1,
    ASTRA_ANIMATION_INVALID_ARGUMENT = 2,
    ASTRA_ANIMATION_INVALID_SKELETON = 3,
    ASTRA_ANIMATION_BONE_COUNT_MISMATCH = 4,
    ASTRA_ANIMATION_NON_FINITE_POSE = 5,
    ASTRA_ANIMATION_DEGENERATE_BASIS = 6
} AstraAnimationResult;

// Version 1 remains available for binaries built against the original API.
ASTRA_ANIMATION_API uint32_t ASTRA_ANIMATION_CALL astra_animation_abi_version(void);
ASTRA_ANIMATION_API int32_t ASTRA_ANIMATION_CALL astra_animation_apply_skeleton_pose(
        uint64_t skeleton_instance_id, const AstraAnimationVector3 *positions,
        const AstraAnimationQuaternion *rotations, int32_t bone_count);

// Version 2 preserves per-bone scale for position/rotation batches. Transform
// batches replace complete local poses, including scale and fully collapsed bones.
// Other degenerate bases are rejected before applying the batch.
ASTRA_ANIMATION_API int32_t ASTRA_ANIMATION_CALL astra_animation_apply_skeleton_pose_v2(
        uint64_t skeleton_instance_id, const AstraAnimationVector3 *positions,
        const AstraAnimationQuaternion *rotations, int32_t bone_count);
ASTRA_ANIMATION_API int32_t ASTRA_ANIMATION_CALL astra_animation_apply_skeleton_transforms_v2(
        uint64_t skeleton_instance_id, const AstraAnimationTransform *transforms,
        int32_t bone_count);

// Thread-safe batch SLERP + origin LERP for data-based bone rig interpolation.
ASTRA_ANIMATION_API int32_t ASTRA_ANIMATION_CALL astra_animation_slerp_poses(
        const AstraAnimationTransform *prev_poses, const AstraAnimationTransform *curr_poses,
        float alpha, int32_t count, AstraAnimationTransform *out_poses);

// ============================================================================
// Version 3: Shared Animation <-> Euphoria Pose Buffer, Spring/Twist/Retarget/IK,
// and Traversal Kinematics Solvers
// ============================================================================

typedef struct AstraSpringNodeState {
    AstraAnimationVector3 pos;
    AstraAnimationVector3 prev_pos;
    AstraAnimationVector3 rest_local_dir;
    float length;
    float stiffness;
    float damping;
    float gravity_scale;
} AstraSpringNodeState;

typedef struct AstraTraversalKinematicsInput {
    int32_t mode; // 0=Locomotion, 1=LedgeMantle, 2=WallKick, 3=SlideRoll, 4=Shootdodge, 5=AnthemFlight
    float vel_x, vel_y, vel_z;
    float fwd_x, fwd_y, fwd_z;
    float ground_nx, ground_ny, ground_nz;
    float ledge_height_m;
    float dt;
} AstraTraversalKinematicsInput;

typedef struct AstraTraversalKinematicsOutput {
    float pelvis_offset_y;
    float spine_pitch_rad;
    float spine_roll_rad;
    float euphoria_stiffness_scale;
    float euphoria_damping_scale;
    float hit_impulse_gain;
} AstraTraversalKinematicsOutput;

ASTRA_ANIMATION_API int32_t ASTRA_ANIMATION_CALL astra_animation_publish_pose_buffer(
        uint64_t actor_id,
        const AstraAnimationVector3 *positions,
        const AstraAnimationQuaternion *rotations,
        int32_t bone_count);

ASTRA_ANIMATION_API int32_t ASTRA_ANIMATION_CALL astra_animation_read_pose_buffer(
        uint64_t actor_id,
        AstraAnimationVector3 *out_positions,
        AstraAnimationQuaternion *out_rotations,
        int32_t max_bones);

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_clear_pose_buffers(void);

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_solve_spring_chain(
        AstraSpringNodeState *nodes,
        int32_t count,
        const AstraAnimationVector3 *root_pos,
        const AstraAnimationQuaternion *root_rot,
        float dt,
        const AstraAnimationVector3 *wind_accel);

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_solve_twist_bones(
        const AstraAnimationQuaternion *source_rots,
        const float *weights,
        int32_t count,
        AstraAnimationQuaternion *out_twist_rots);

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_retarget_fk(
        const AstraAnimationQuaternion *src_local_rots,
        const AstraAnimationQuaternion *src_rest_rots,
        const AstraAnimationQuaternion *dst_rest_rots,
        const int32_t *dst_to_src_map,
        int32_t dst_count,
        int32_t src_count,
        AstraAnimationQuaternion *out_dst_rots);

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_solve_two_bone_ik(
        const AstraAnimationVector3 *root_pos,
        const AstraAnimationVector3 *mid_pos,
        const AstraAnimationVector3 *end_pos,
        const AstraAnimationVector3 *target_pos,
        const AstraAnimationVector3 *pole_pos,
        AstraAnimationVector3 *out_mid_pos,
        AstraAnimationVector3 *out_end_pos);

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_solve_traversal_kinematics(
        const AstraTraversalKinematicsInput *input,
        AstraTraversalKinematicsOutput *output);

// ============================================================================
// Version 4: Animation Blueprint (ABP) Pose Blending & BlendSpace Evaluators
// ============================================================================

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_blend_poses(
        const AstraAnimationVector3 *pos_a,
        const AstraAnimationQuaternion *rot_a,
        const AstraAnimationVector3 *pos_b,
        const AstraAnimationQuaternion *rot_b,
        float alpha,
        int32_t bone_count,
        AstraAnimationVector3 *out_pos,
        AstraAnimationQuaternion *out_rot);

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_layered_blend_per_bone(
        const AstraAnimationVector3 *base_pos,
        const AstraAnimationQuaternion *base_rot,
        const AstraAnimationVector3 *overlay_pos,
        const AstraAnimationQuaternion *overlay_rot,
        const float *bone_weights,
        int32_t bone_count,
        AstraAnimationVector3 *out_pos,
        AstraAnimationQuaternion *out_rot);

ASTRA_ANIMATION_API void ASTRA_ANIMATION_CALL astra_animation_eval_blendspace_2d(
        const float *sample_x,
        const float *sample_y,
        int32_t sample_count,
        float target_x,
        float target_y,
        float *out_weights);
