#include "astra_animation_abi.h"

#include "core/math/math_funcs.h"
#include "core/object/object.h"
#include "core/os/thread.h"
#include "scene/3d/skeleton_3d.h"

static_assert(sizeof(AstraAnimationVector3) == 12);
static_assert(sizeof(AstraAnimationQuaternion) == 16);
static_assert(sizeof(AstraAnimationTransform) == 48);

static AstraAnimationResult resolve_skeleton(uint64_t id, const void *data, int32_t count, Skeleton3D *&skeleton) {
    if (!Thread::is_main_thread()) {
        return ASTRA_ANIMATION_WRONG_THREAD;
    }
    if (!data || count <= 0) {
        return ASTRA_ANIMATION_INVALID_ARGUMENT;
    }
    skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(ObjectID(id)));
    if (!skeleton) {
        return ASTRA_ANIMATION_INVALID_SKELETON;
    }
    if (skeleton->get_bone_count() != count) {
        return ASTRA_ANIMATION_BONE_COUNT_MISMATCH;
    }
    return ASTRA_ANIMATION_OK;
}

static bool finite_vector(const AstraAnimationVector3 &v) {
    return Math::is_finite(v.x) && Math::is_finite(v.y) && Math::is_finite(v.z);
}

uint32_t astra_animation_abi_version() {
    return 2;
}

int32_t astra_animation_apply_skeleton_pose_v2(uint64_t id,
        const AstraAnimationVector3 *positions, const AstraAnimationQuaternion *rotations, int32_t count) {
    Skeleton3D *skeleton = nullptr;
    AstraAnimationResult result = resolve_skeleton(id, positions, count, skeleton);
    if (result != ASTRA_ANIMATION_OK) {
        return result;
    }
    if (!rotations) {
        return ASTRA_ANIMATION_INVALID_ARGUMENT;
    }

    for (int32_t i = 0; i < count; ++i) {
        const AstraAnimationQuaternion &r = rotations[i];
        if (!finite_vector(positions[i]) || !Math::is_finite(r.x) || !Math::is_finite(r.y) ||
                !Math::is_finite(r.z) || !Math::is_finite(r.w)) {
            return ASTRA_ANIMATION_NON_FINITE_POSE;
        }
    }
    for (int32_t i = 0; i < count; ++i) {
        const AstraAnimationVector3 &p = positions[i];
        const AstraAnimationQuaternion &r = rotations[i];
        skeleton->set_bone_pose_position(i, Vector3(p.x, p.y, p.z));
        skeleton->set_bone_pose_rotation(i, Quaternion(r.x, r.y, r.z, r.w));
    }
    return ASTRA_ANIMATION_OK;
}

int32_t astra_animation_apply_skeleton_transforms_v2(uint64_t id,
        const AstraAnimationTransform *transforms, int32_t count) {
    Skeleton3D *skeleton = nullptr;
    AstraAnimationResult result = resolve_skeleton(id, transforms, count, skeleton);
    if (result != ASTRA_ANIMATION_OK) {
        return result;
    }
    for (int32_t i = 0; i < count; ++i) {
        const AstraAnimationTransform &t = transforms[i];
        if (!finite_vector(t.x_axis) || !finite_vector(t.y_axis) ||
                !finite_vector(t.z_axis) || !finite_vector(t.origin)) {
            return ASTRA_ANIMATION_NON_FINITE_POSE;
        }
        Basis basis(Vector3(t.x_axis.x, t.x_axis.y, t.x_axis.z),
                Vector3(t.y_axis.x, t.y_axis.y, t.y_axis.z),
                Vector3(t.z_axis.x, t.z_axis.y, t.z_axis.z));
        bool collapsed = basis.get_column(0) == Vector3()
                && basis.get_column(1) == Vector3() && basis.get_column(2) == Vector3();
        if (!collapsed && basis.determinant() == 0) {
            return ASTRA_ANIMATION_DEGENERATE_BASIS;
        }
    }
    for (int32_t i = 0; i < count; ++i) {
        const AstraAnimationTransform &t = transforms[i];
        Basis basis(Vector3(t.x_axis.x, t.x_axis.y, t.x_axis.z),
                Vector3(t.y_axis.x, t.y_axis.y, t.y_axis.z),
                Vector3(t.z_axis.x, t.z_axis.y, t.z_axis.z));
        if (basis.get_column(0) == Vector3() && basis.get_column(1) == Vector3()
                && basis.get_column(2) == Vector3()) {
            skeleton->set_bone_pose_position(i, Vector3(t.origin.x, t.origin.y, t.origin.z));
            skeleton->set_bone_pose_rotation(i, Quaternion());
            skeleton->set_bone_pose_scale(i, Vector3());
        } else {
            skeleton->set_bone_pose(i, Transform3D(basis, Vector3(t.origin.x, t.origin.y, t.origin.z)));
        }
    }
    return ASTRA_ANIMATION_OK;
}

int32_t astra_animation_apply_skeleton_pose(uint64_t id, const AstraAnimationVector3 *positions,
        const AstraAnimationQuaternion *rotations, int32_t count) {
    return astra_animation_apply_skeleton_pose_v2(id, positions, rotations, count) == ASTRA_ANIMATION_OK ? 1 : 0;
}
