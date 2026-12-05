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
