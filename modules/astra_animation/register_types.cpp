#include "register_types.h"
#include "astra_active_ragdoll_abi.h"
#include "astra_animation_abi.h"
#include "astra_pose_warping_3d.h"

#include "core/error/error_macros.h"
#include "core/object/class_db.h"

void initialize_astra_animation_module(ModuleInitializationLevel p_level) {
    if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
        // Link anchors: the module objects live in libmodule_astra_animation and
        // the linker only pulls in members that are referenced. Call the ABI
        // version plus one entry point from each extra translation unit so all
        // dllexport symbols survive the final link.
        ERR_FAIL_COND(astra_animation_abi_version() != 4); // astra_animation_abi.cpp
        astra_animation_clear_pose_buffers(); // astra_animation_kinematics.cpp

        AstraAnimationVector3 abp_pos_a{ 0.0f, 0.0f, 0.0f };
        AstraAnimationVector3 abp_pos_b{ 0.0f, 0.0f, 0.0f };
        AstraAnimationQuaternion abp_rot_a{ 0.0f, 0.0f, 0.0f, 1.0f };
        AstraAnimationQuaternion abp_rot_b{ 0.0f, 0.0f, 0.0f, 1.0f };
        AstraAnimationVector3 abp_out_pos{};
        AstraAnimationQuaternion abp_out_rot{};
        astra_animation_blend_poses(&abp_pos_a, &abp_rot_a, &abp_pos_b, &abp_rot_b, 0.5f, 1, &abp_out_pos, &abp_out_rot); // astra_animation_abp.cpp

        // Referencing the active ragdoll ABI here keeps it in the editor binary, so
        // scripts can load it by name.
        ERR_FAIL_COND(astra_active_ragdoll_abi_version() != 1);
        GDREGISTER_CLASS(AstraPoseWarping3D);
    }
}

void uninitialize_astra_animation_module(ModuleInitializationLevel p_level) {
}
