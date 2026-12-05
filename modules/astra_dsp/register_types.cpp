#include "register_types.h"
#include "astra_dsp_abi.h"

#include "core/error/error_macros.h"

void initialize_astra_dsp_module(ModuleInitializationLevel p_level) {
    if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
        ERR_FAIL_COND(astra_dsp_abi_version() != 1);
    }
}

void uninitialize_astra_dsp_module(ModuleInitializationLevel p_level) {
}
