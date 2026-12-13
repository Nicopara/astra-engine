#include "register_types.h"
#include "astra_net_abi.h"

#include "core/error/error_macros.h"

void initialize_astra_net_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	// Link anchor: reference the ABI version so the linker pulls
	// astra_net_abi.obj out of libmodule_astra_net and its dllexport
	// symbols survive into the final executable.
	ERR_FAIL_COND(astra_net_abi_version() != 1);
}

void uninitialize_astra_net_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
}
