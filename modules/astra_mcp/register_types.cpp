#include "register_types.h"
#include "astra_mcp_abi.h"

#include "core/error/error_macros.h"

void initialize_astra_mcp_module(ModuleInitializationLevel p_level) {
    if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
        ERR_FAIL_COND(astra_mcp_abi_version() != 1);
    }
}

void uninitialize_astra_mcp_module(ModuleInitializationLevel p_level) {
}
