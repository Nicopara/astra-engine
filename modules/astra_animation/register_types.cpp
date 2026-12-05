#include "register_types.h"
#include "astra_animation_abi.h"

#include "core/error/error_macros.h"

void initialize_astra_animation_module(ModuleInitializationLevel p_level) {
    if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
        ERR_FAIL_COND(astra_animation_abi_version() != 2);
    }
}

void uninitialize_astra_animation_module(ModuleInitializationLevel p_level) {
}
