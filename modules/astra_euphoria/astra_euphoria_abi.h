#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define ASTRA_EUPHORIA_EXTERN extern "C"
#else
#define ASTRA_EUPHORIA_EXTERN extern
#endif

#if defined(_WIN32)
#define ASTRA_EUPHORIA_API ASTRA_EUPHORIA_EXTERN __declspec(dllexport)
#define ASTRA_EUPHORIA_CALL __cdecl
#else
#define ASTRA_EUPHORIA_API ASTRA_EUPHORIA_EXTERN __attribute__((visibility("default")))
#define ASTRA_EUPHORIA_CALL
#endif

typedef struct AstraEuphoriaVec3 {
    float x, y, z;
} AstraEuphoriaVec3;

typedef struct AstraEuphoriaQuat {
    float x, y, z, w;
} AstraEuphoriaQuat;

typedef struct AstraEuphoriaJointSpec {
    int32_t parent_body;
    int32_t child_body;
    uint8_t kind; // 0 = ThreeDofBall, 1 = OneDofHinge
    uint8_t pad0[3];
    float lean1_min_rad;
    float lean1_max_rad;
    float lean2_min_rad;
    float lean2_max_rad;
    float twist_min_rad;
    float twist_max_rad;
} AstraEuphoriaJointSpec;

typedef struct AstraEuphoriaJointDriveInput {
    AstraEuphoriaQuat q_parent;
    AstraEuphoriaQuat q_child;
    AstraEuphoriaQuat q_bind;
    AstraEuphoriaQuat q_parent_frame;
    AstraEuphoriaVec3 ang_vel_parent;
    AstraEuphoriaVec3 ang_vel_child;
    AstraEuphoriaVec3 desired_ang_vel;
    float desired_lean1_rad;
    float desired_lean2_rad;
    float desired_twist_rad;
    float strength;
    float damping;
    float soft_limit_threshold_01;
} AstraEuphoriaJointDriveInput;

typedef struct AstraEuphoriaJointDriveOutput {
    AstraEuphoriaQuat q_local_actual;
    AstraEuphoriaQuat q_target_local;
    AstraEuphoriaVec3 actual_rad;
    AstraEuphoriaVec3 torque_world;
    float limit_proximity_01;
    float applied_torque_nm;
} AstraEuphoriaJointDriveOutput;

typedef struct AstraEuphoriaKinestheticsOut {
    float total_mass;
    AstraEuphoriaVec3 com_world;
    AstraEuphoriaVec3 com_vel_world;
    AstraEuphoriaVec3 capture_point_world;
    float capture_error_m;
} AstraEuphoriaKinestheticsOut;

ASTRA_EUPHORIA_API uint32_t ASTRA_EUPHORIA_CALL astra_euphoria_abi_version(void);

ASTRA_EUPHORIA_API int32_t ASTRA_EUPHORIA_CALL astra_euphoria_solve_swing_twist_batch(
        const AstraEuphoriaJointSpec *specs,
        const AstraEuphoriaJointDriveInput *inputs,
        int32_t joint_count,
        float max_torque_nm,
        uint8_t enable_vel_ff,
        float vel_ff_gain,
        AstraEuphoriaJointDriveOutput *outputs);

ASTRA_EUPHORIA_API int32_t ASTRA_EUPHORIA_CALL astra_euphoria_solve_gravity_comp(
        const int32_t *parent_indices,
        const float *body_masses,
        const AstraEuphoriaVec3 *body_pos_world,
        int32_t body_count,
        const int32_t *joint_child_bodies,
        const AstraEuphoriaVec3 *joint_pivots_world,
        const float *oppose_gravity_01,
        int32_t joint_count,
        float airborne_scale,
        float gravity_mag,
        float max_torque_nm,
        float *out_subtree_mass,
        AstraEuphoriaVec3 *out_subtree_com,
        AstraEuphoriaVec3 *out_joint_comp_torque);

ASTRA_EUPHORIA_API int32_t ASTRA_EUPHORIA_CALL astra_euphoria_compute_kinesthetics(
        const float *body_masses,
        const AstraEuphoriaVec3 *body_pos_world,
        const AstraEuphoriaVec3 *body_vel_world,
        int32_t body_count,
        float com_height_m,
        float gravity_mag,
        const AstraEuphoriaVec3 *support_center_world,
        AstraEuphoriaKinestheticsOut *out);
