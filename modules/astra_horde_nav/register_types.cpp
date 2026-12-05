#include "register_types.h"
#include "astra_horde_nav_abi.h"

#include "core/error/error_macros.h"

void initialize_astra_horde_nav_module(ModuleInitializationLevel p_level) {
    if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
        ERR_FAIL_COND(astra_horde_abi_version() != 1);
    }
}

void uninitialize_astra_horde_nav_module(ModuleInitializationLevel p_level) {
}
