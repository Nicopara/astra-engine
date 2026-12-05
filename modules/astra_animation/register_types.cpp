#include "register_types.h"
#include "astra_animation_abi.h"
#include "astra_pose_warping_3d.h"

#include "core/error/error_macros.h"
#include "core/object/class_db.h"

void initialize_astra_animation_module(ModuleInitializationLevel p_level) {
    if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
        ERR_FAIL_COND(astra_animation_abi_version() != 2);
        GDREGISTER_CLASS(AstraPoseWarping3D);
    }
}

void uninitialize_astra_animation_module(ModuleInitializationLevel p_level) {
}
