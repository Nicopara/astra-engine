#include "register_types.h"
#include "astra_lod_abi.h"

#include "core/error/error_macros.h"

void initialize_astra_lod_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		ERR_FAIL_COND(astra_lod_abi_version() != 1);
	}
}

void uninitialize_astra_lod_module(ModuleInitializationLevel p_level) {
}
