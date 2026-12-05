#include "register_types.h"

#include "astra_euphoria_abi.h"

void initialize_astra_euphoria_module(ModuleInitializationLevel p_level) {
    if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
        return;
    }
    (void)astra_euphoria_abi_version();
}

void uninitialize_astra_euphoria_module(ModuleInitializationLevel p_level) {
    if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
        return;
    }
}
