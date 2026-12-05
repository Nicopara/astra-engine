#include "astra_euphoria_abi.h"

#include <algorithm>
#include <cmath>

static_assert(sizeof(AstraEuphoriaVec3) == 12);
static_assert(sizeof(AstraEuphoriaQuat) == 16);
static_assert(sizeof(AstraEuphoriaJointSpec) == 36);
static_assert(sizeof(AstraEuphoriaJointDriveInput) == 124);
static_assert(sizeof(AstraEuphoriaJointDriveOutput) == 64);
static_assert(sizeof(AstraEuphoriaKinestheticsOut) == 44);

namespace {

inline AstraEuphoriaVec3 v3(float x, float y, float z) {
    return { x, y, z };
}
inline AstraEuphoriaVec3 v3_add(AstraEuphoriaVec3 a, AstraEuphoriaVec3 b) {
    return { a.x + b.x, a.y + b.y, a.z + b.z };
}
inline AstraEuphoriaVec3 v3_sub(AstraEuphoriaVec3 a, AstraEuphoriaVec3 b) {
    return { a.x - b.x, a.y - b.y, a.z - b.z };
}
inline AstraEuphoriaVec3 v3_scale(AstraEuphoriaVec3 a, float s) {
    return { a.x * s, a.y * s, a.z * s };
}
inline AstraEuphoriaVec3 v3_cross(AstraEuphoriaVec3 a, AstraEuphoriaVec3 b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}
inline float v3_len(AstraEuphoriaVec3 a) {
    return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
}

inline AstraEuphoriaQuat q_norm(AstraEuphoriaQuat q) {
    float l2 = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (l2 < 1e-12f || !std::isfinite(l2)) {
        return { 0.0f, 0.0f, 0.0f, 1.0f };
    }
    float inv = 1.0f / std::sqrt(l2);
    return { q.x * inv, q.y * inv, q.z * inv, q.w * inv };
}

inline AstraEuphoriaQuat q_inv(AstraEuphoriaQuat q) {
    return { -q.x, -q.y, -q.z, q.w };
}

inline AstraEuphoriaQuat q_mul(AstraEuphoriaQuat a, AstraEuphoriaQuat b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
    };
}

inline AstraEuphoriaQuat q_axis_angle(AstraEuphoriaVec3 axis, float angle) {
    float half = 0.5f * angle;
    float s = std::sin(half);
    return q_norm({ axis.x * s, axis.y * s, axis.z * s, std::cos(half) });
}

inline AstraEuphoriaVec3 q_rot_vec(AstraEuphoriaQuat q, AstraEuphoriaVec3 v) {
    AstraEuphoriaVec3 u{ q.x, q.y, q.z };
    float s = q.w;
    float uv = u.x * v.x + u.y * v.y + u.z * v.z;
    float uu = u.x * u.x + u.y * u.y + u.z * u.z;
    AstraEuphoriaVec3 ucv = v3_cross(u, v);
    return {
        2.0f * uv * u.x + (s * s - uu) * v.x + 2.0f * s * ucv.x,
        2.0f * uv * u.y + (s * s - uu) * v.y + 2.0f * s * ucv.y,
        2.0f * uv * u.z + (s * s - uu) * v.z + 2.0f * s * ucv.z
    };
}

inline AstraEuphoriaQuat compose_swing_twist(float l1, float l2, float tw) {
    float swing_mag = std::sqrt(l1 * l1 + l2 * l2);
    AstraEuphoriaQuat q_swing = swing_mag > 1e-5f
            ? q_axis_angle({ l1 / swing_mag, 0.0f, l2 / swing_mag }, swing_mag)
            : AstraEuphoriaQuat{ 0.0f, 0.0f, 0.0f, 1.0f };
    AstraEuphoriaQuat q_twist = q_axis_angle({ 0.0f, 1.0f, 0.0f }, tw);
    return q_norm(q_mul(q_swing, q_twist));
}

inline AstraEuphoriaVec3 decompose_swing_twist(AstraEuphoriaQuat q_local) {
    AstraEuphoriaQuat q = q_norm(q_local);
    if (q.w < 0.0f) {
        q = { -q.x, -q.y, -q.z, -q.w };
    }
    float tl = std::sqrt(q.y * q.y + q.w * q.w);
    AstraEuphoriaQuat q_twist = tl > 1e-5f
            ? AstraEuphoriaQuat{ 0.0f, q.y / tl, 0.0f, q.w / tl }
            : AstraEuphoriaQuat{ 0.0f, 0.0f, 0.0f, 1.0f };
    float twist_y = 2.0f * std::atan2(q_twist.y, q_twist.w);

    AstraEuphoriaQuat q_swing = q_norm(q_mul(q, q_inv(q_twist)));
    if (q_swing.w < 0.0f) {
        q_swing = { -q_swing.x, -q_swing.y, -q_swing.z, -q_swing.w };
    }
    float sin_half = std::sqrt(q_swing.x * q_swing.x + q_swing.z * q_swing.z);
    float l1 = 0.0f, l2 = 0.0f;
    if (sin_half > 1e-5f) {
        float ang = 2.0f * std::atan2(sin_half, q_swing.w);
        l1 = (q_swing.x / sin_half) * ang;
        l2 = (q_swing.z / sin_half) * ang;
    }
    return { l1, l2, twist_y };
}

inline float normalize_angle(float val, float mn, float mx) {
    float span = mx - mn;
    if (span < 0.0087266f) return 0.0f; // < 0.5 deg
    float mid = 0.5f * (mn + mx);
    return std::clamp((val - mid) / (0.5f * span), -1.0f, 1.0f);
}

} // namespace

uint32_t astra_euphoria_abi_version(void) {
    return 1;
}

int32_t astra_euphoria_solve_swing_twist_batch(
        const AstraEuphoriaJointSpec *specs,
        const AstraEuphoriaJointDriveInput *inputs,
        int32_t joint_count,
        float max_torque_nm,
        uint8_t enable_vel_ff,
        float vel_ff_gain,
        AstraEuphoriaJointDriveOutput *outputs) {
    if (!specs || !inputs || !outputs || joint_count <= 0) {
        return 0;
    }
    for (int32_t j = 0; j < joint_count; ++j) {
        const AstraEuphoriaJointSpec &sp = specs[j];
        const AstraEuphoriaJointDriveInput &in = inputs[j];
        AstraEuphoriaJointDriveOutput &out = outputs[j];

        float des_l1 = std::clamp(in.desired_lean1_rad, sp.lean1_min_rad, sp.lean1_max_rad);
        float des_l2 = sp.kind == 1 ? 0.0f : std::clamp(in.desired_lean2_rad, sp.lean2_min_rad, sp.lean2_max_rad);
        float des_tw = sp.kind == 1 ? 0.0f : std::clamp(in.desired_twist_rad, sp.twist_min_rad, sp.twist_max_rad);

        AstraEuphoriaQuat q_parent = q_norm(in.q_parent);
        AstraEuphoriaQuat q_child = q_norm(in.q_child);
        AstraEuphoriaQuat q_bind = q_norm(in.q_bind);
        AstraEuphoriaQuat qp_frame = q_norm(in.q_parent_frame);

        // q_local_actual = qp_frame^-1 * q_parent^-1 * q_child * q_bind^-1 * qp_frame
        AstraEuphoriaQuat q_local_actual = q_norm(
                q_mul(q_mul(q_mul(q_mul(q_inv(qp_frame), q_inv(q_parent)), q_child), q_inv(q_bind)), qp_frame));

        AstraEuphoriaVec3 act_rad = decompose_swing_twist(q_local_actual);
        float n1 = normalize_angle(act_rad.x, sp.lean1_min_rad, sp.lean1_max_rad);
        float n2 = normalize_angle(act_rad.y, sp.lean2_min_rad, sp.lean2_max_rad);
        float n3 = normalize_angle(act_rad.z, sp.twist_min_rad, sp.twist_max_rad);
        float limit_prox = std::max(std::abs(n1), std::max(std::abs(n2), std::abs(n3)));

        float corr_l1 = des_l1;
        float corr_l2 = des_l2;
        float corr_tw = des_tw;
        float thresh = std::clamp(in.soft_limit_threshold_01, 0.5f, 0.99f);
        if (limit_prox > thresh) {
            float rep_t = std::clamp((limit_prox - thresh) / std::max(1.0f - thresh, 0.01f), 0.0f, 1.0f);
            float mid1 = 0.5f * (sp.lean1_min_rad + sp.lean1_max_rad);
            float mid2 = 0.5f * (sp.lean2_min_rad + sp.lean2_max_rad);
            float mid3 = 0.5f * (sp.twist_min_rad + sp.twist_max_rad);
            corr_l1 = des_l1 + (mid1 - des_l1) * (rep_t * 0.35f);
            if (sp.kind != 1) {
                corr_l2 = des_l2 + (mid2 - des_l2) * (rep_t * 0.35f);
                corr_tw = des_tw + (mid3 - des_tw) * (rep_t * 0.35f);
            }
        }

        AstraEuphoriaQuat q_target_local = compose_swing_twist(corr_l1, corr_l2, corr_tw);
        AstraEuphoriaQuat q_desired_child = q_norm(
                q_mul(q_mul(q_mul(q_parent, qp_frame), q_target_local), q_mul(q_inv(qp_frame), q_bind)));
        AstraEuphoriaQuat q_err = q_norm(q_mul(q_desired_child, q_inv(q_child)));
        if (q_err.w < 0.0f) {
            q_err = { -q_err.x, -q_err.y, -q_err.z, -q_err.w };
        }
        float sin_h = std::sqrt(q_err.x * q_err.x + q_err.y * q_err.y + q_err.z * q_err.z);
        AstraEuphoriaVec3 err_axis_angle{ 0.0f, 0.0f, 0.0f };
        if (sin_h > 1e-5f) {
            float ang = 2.0f * std::atan2(sin_h, q_err.w);
            err_axis_angle = { (q_err.x / sin_h) * ang, (q_err.y / sin_h) * ang, (q_err.z / sin_h) * ang };
        }

        AstraEuphoriaVec3 rel_ang_vel = v3_sub(in.ang_vel_child, in.ang_vel_parent);
        if (enable_vel_ff) {
            AstraEuphoriaVec3 des_w = q_rot_vec(q_parent, in.desired_ang_vel);
            rel_ang_vel = v3_sub(rel_ang_vel, v3_scale(des_w, vel_ff_gain));
        }

        AstraEuphoriaVec3 torque = v3_sub(v3_scale(err_axis_angle, in.strength), v3_scale(rel_ang_vel, in.damping));
        float tlen = v3_len(torque);
        if (tlen > max_torque_nm && tlen > 1e-6f) {
            torque = v3_scale(torque, max_torque_nm / tlen);
            tlen = max_torque_nm;
        }

        out.q_local_actual = q_local_actual;
        out.q_target_local = q_target_local;
        out.actual_rad = act_rad;
        out.torque_world = torque;
        out.limit_proximity_01 = limit_prox;
        out.applied_torque_nm = tlen;
    }
    return 1;
}

int32_t astra_euphoria_solve_gravity_comp(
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
        AstraEuphoriaVec3 *out_joint_comp_torque) {
    if (!parent_indices || !body_masses || !body_pos_world || body_count <= 0 ||
        !out_subtree_mass || !out_subtree_com) {
        return 0;
    }

    for (int32_t i = 0; i < body_count; ++i) {
        out_subtree_mass[i] = std::max(0.0f, body_masses[i]);
        out_subtree_com[i] = body_pos_world[i];
    }

    for (int32_t i = body_count - 1; i >= 1; --i) {
        int32_t p = parent_indices[i];
        if (p < 0 || p >= body_count) continue;
        float mc = out_subtree_mass[i];
        if (mc <= 0.0001f) continue;
        float mp = out_subtree_mass[p];
        float m_comb = mp + mc;
        if (m_comb > 0.0001f) {
            out_subtree_com[p] = v3_scale(v3_add(v3_scale(out_subtree_com[p], mp), v3_scale(out_subtree_com[i], mc)), 1.0f / m_comb);
            out_subtree_mass[p] = m_comb;
        }
    }

    if (joint_count > 0 && joint_child_bodies && joint_pivots_world && oppose_gravity_01 && out_joint_comp_torque) {
        float air = std::clamp(airborne_scale, 0.0f, 1.0f);
        for (int32_t j = 0; j < joint_count; ++j) {
            float eff = std::clamp(oppose_gravity_01[j], 0.0f, 1.0f) * air;
            int32_t child = joint_child_bodies[j];
            if (eff <= 0.001f || child < 0 || child >= body_count || out_subtree_mass[child] <= 0.001f) {
                out_joint_comp_torque[j] = { 0.0f, 0.0f, 0.0f };
                continue;
            }
            float m_sub = out_subtree_mass[child];
            AstraEuphoriaVec3 lever = v3_sub(out_subtree_com[child], joint_pivots_world[j]);
            AstraEuphoriaVec3 weight{ 0.0f, -m_sub * gravity_mag, 0.0f };
            AstraEuphoriaVec3 grav_t = v3_cross(lever, weight);
            AstraEuphoriaVec3 comp = v3_scale(grav_t, -eff);
            float len = v3_len(comp);
            if (len > max_torque_nm && len > 1e-6f) {
                comp = v3_scale(comp, max_torque_nm / len);
            }
            out_joint_comp_torque[j] = comp;
        }
    }
    return 1;
}

int32_t astra_euphoria_compute_kinesthetics(
        const float *body_masses,
        const AstraEuphoriaVec3 *body_pos_world,
        const AstraEuphoriaVec3 *body_vel_world,
        int32_t body_count,
        float com_height_m,
        float gravity_mag,
        const AstraEuphoriaVec3 *support_center_world,
        AstraEuphoriaKinestheticsOut *out) {
    if (!body_masses || !body_pos_world || !body_vel_world || body_count <= 0 || !out) {
        return 0;
    }
    float total_m = 0.0f;
    AstraEuphoriaVec3 pos_sum{ 0.0f, 0.0f, 0.0f };
    AstraEuphoriaVec3 vel_sum{ 0.0f, 0.0f, 0.0f };
    for (int32_t i = 0; i < body_count; ++i) {
        float m = std::max(0.0f, body_masses[i]);
        if (m <= 0.0f) continue;
        total_m += m;
        pos_sum = v3_add(pos_sum, v3_scale(body_pos_world[i], m));
        vel_sum = v3_add(vel_sum, v3_scale(body_vel_world[i], m));
    }
    if (total_m <= 0.0001f) {
        *out = {};
        return 0;
    }
    AstraEuphoriaVec3 com = v3_scale(pos_sum, 1.0f / total_m);
    AstraEuphoriaVec3 com_vel = v3_scale(vel_sum, 1.0f / total_m);
    float h = std::max(com_height_m, 0.25f);
    float g = std::max(gravity_mag, 1.0f);
    float omega0 = std::sqrt(g / h);
    AstraEuphoriaVec3 cp{
        com.x + com_vel.x / omega0,
        com.y,
        com.z + com_vel.z / omega0
    };
    float err = 0.0f;
    if (support_center_world) {
        float dx = cp.x - support_center_world->x;
        float dz = cp.z - support_center_world->z;
        err = std::sqrt(dx * dx + dz * dz);
    }
    out->total_mass = total_m;
    out->com_world = com;
    out->com_vel_world = com_vel;
    out->capture_point_world = cp;
    out->capture_error_m = err;
    return 1;
}
